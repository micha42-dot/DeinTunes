"""Compare complete native MP3 addition drafts with retained Python writers and indices."""

import argparse
import io
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

from database_rebuild_parity import reference_rebuild
from database_rewrite_parity import datasets
from record_codec_parity import parts, rebuild

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def text(raw, kind):
    _, metadata, _, _ = parts(raw)
    found = [item for item in metadata if struct.unpack_from("<I", item, 12)[0] == kind]
    assert len(found) <= 1
    if not found:
        return ""
    item = found[0]
    length = struct.unpack_from("<I", item, 28)[0]
    return item[40:40 + length].decode("utf-16-le")


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhip_writer import write_mhip
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo, write_mhit
    from iopenpod.itunesdb_writer.mhla_writer import write_mhia
    from iopenpod.itunesdb_writer.mhli_writer import write_mhii_artist
    from iopenpod.itunesdb_writer.mhod52_writer import (
        write_mhod_type52,
        write_mhod_type53,
    )
    from iopenpod.itunesdb_writer.mhod_spl_writer import (
        SmartPlaylistPrefs,
        SmartPlaylistRules,
    )
    from iopenpod.itunesdb_writer.mhyp_writer import (
        PlaylistInfo,
        PlaylistItemMeta,
        write_mhyp,
    )

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []
    now = 1700000000

    def reference(source, requests, playlist_title, seed):
        groups = datasets(source)
        rows = {kind: records for _, _, kind, records in groups}
        reserved = {struct.unpack_from("<Q", source, offset)[0] for offset in (24, 36)}
        maximum = 0
        ids_to_persistent = {}
        index_tracks = []
        for _, row in rows[1]:
            size = struct.unpack_from("<I", row, 4)[0]
            track_id, persistent = struct.unpack_from("<I", row, 16)[0], struct.unpack_from("<Q", row, 112)[0]
            maximum = max(maximum, track_id, struct.unpack_from("<I", row, 500)[0] if size >= 504 else 0)
            reserved.add(persistent)
            if size >= 176:
                reserved.add(struct.unpack_from("<Q", row, 168)[0])
            ids_to_persistent[track_id] = persistent
            index_tracks.append(TrackInfo(title=text(row, 1), location=text(row, 2), artist=text(row, 4), album=text(row, 3), genre=text(row, 5), album_artist=text(row, 22),
                                          track_number=struct.unpack_from("<I", row, 44)[0], disc_number=struct.unpack_from("<I", row, 92)[0]))
        for kind in (4, 8):
            for _, row in rows[kind]:
                maximum = max(maximum, struct.unpack_from("<I", row, 16)[0]); reserved.add(struct.unpack_from("<Q", row, 20)[0])
        for kind in (2, 3, 5):
            for _, row in rows.get(kind, []):
                reserved.update(struct.unpack_from("<Q", row, offset)[0] for offset in (28, 68))
                for entry in parts(row)[2]:
                    reserved.update(struct.unpack_from("<Q", entry, offset)[0] for offset in (36, 44, 60))

        def persistent_id():
            nonlocal seed
            for _ in range(128):
                candidate, seed = seed, seed + 1
                if candidate and candidate not in reserved:
                    reserved.add(candidate)
                    return candidate
            raise AssertionError("Reference ID candidates exhausted")

        version = struct.unpack_from("<I", source, 16)[0]
        db_id_2 = struct.unpack_from("<Q", source, 36)[0]
        appended = {1: [], 4: [], 8: []}
        identities = []
        for request in requests:
            album_artist = request.album_artist or request.artist or ""
            albums = [row for row in [*(row for _, row in rows[4]), *appended[4]] if text(row, 200) == (request.album or "") and text(row, 201) == album_artist and not text(row, 203) and not text(row, 204) and not struct.unpack_from("<H", row, 30)[0]]
            artists = [row for row in [*(row for _, row in rows[8]), *appended[8]] if request.artist and text(row, 300) == request.artist]
            assert len(albums) <= 1 and len(artists) <= 1
            album_id = struct.unpack_from("<I", albums[0], 16)[0] if albums else maximum + 1
            if not albums:
                maximum += 1
            artist_id = struct.unpack_from("<I", artists[0], 16)[0] if artists else 0
            if not artists and request.artist:
                maximum += 1; artist_id = maximum
            maximum += 1; track_id = maximum
            request.album_id = album_id; request.artist_id = artist_id; request.db_track_id = persistent_id()
            request.date_added = now
            appended[1].append(write_mhit(request, track_id, db_id_2, db_version=version))
            if not albums:
                album = bytearray(write_mhia(album_id, request.album or "", album_artist, album_track_db_id=request.db_track_id))
                struct.pack_into("<Q", album, 20, persistent_id()); appended[4].append(bytes(album))
            if not artists and request.artist:
                artist = bytearray(write_mhii_artist(artist_id, request.artist)); struct.pack_into("<Q", artist, 20, persistent_id()); appended[8].append(bytes(artist))
            identities.append({"track_id": track_id, "album_id": album_id, "artist_id": artist_id, "persistent_id": str(request.db_track_id)})
            index_tracks.append(request)
            ids_to_persistent[track_id] = request.db_track_id
        new_ids = [item["track_id"] for item in identities]
        playlist_id = None
        if playlist_title:
            playlist_id = persistent_id()
            appended[2] = [write_mhyp(playlist_title, new_ids, playlist_id=playlist_id, db_id_2=db_id_2, timestamp=now,
                                     item_metadata=[PlaylistItemMeta(track_persistent_id=request.db_track_id) for request in requests])]
        all_ids = list(ids_to_persistent)
        edits = []
        for at, _, kind, records in groups:
            changed = kind in appended
            output = []
            for offset, row in records:
                if kind in (2, 3) and row[20] == 1:
                    _, metadata, entries, _ = parts(row)
                    new_metadata = []
                    has_indices = False
                    for item in metadata:
                        item_kind = struct.unpack_from("<I", item, 12)[0]
                        if item_kind not in (52, 53):
                            new_metadata.append(item); continue
                        has_indices = True
                        header = struct.unpack_from("<I", item, 4)[0]
                        sort, count = struct.unpack_from("<II", item, header)
                        index52, jumps = write_mhod_type52(index_tracks, sort)
                        canonical = index52 if item_kind == 52 else write_mhod_type53(sort, jumps)
                        prefix_size, width = (48, 4) if item_kind == 52 else (16, 12)
                        prefix = bytearray(item[:header + prefix_size]); struct.pack_into("<I", prefix, header + 4, struct.unpack_from("<I", canonical, 28)[0])
                        encoded = prefix + canonical[24 + prefix_size:] + item[header + prefix_size + count * width:]
                        struct.pack_into("<I", encoded, 8, len(encoded)); new_metadata.append(bytes(encoded))
                    if not has_indices:
                        for sort in (3, 4, 5, 7, 18):
                            index52, jumps = write_mhod_type52(index_tracks, sort); new_metadata += [index52, write_mhod_type53(sort, jumps)]
                    output.append(rebuild(row, new_metadata, [*entries, *(write_mhip(identity, len(entries) + i, track_persistent_id=ids_to_persistent[identity]) for i, identity in enumerate(new_ids))])); changed = True
                elif kind == 2 and struct.unpack_from("<Q", row, 28)[0] == 600:
                    # This real reference fixture is a live, unlimited match-all list.
                    _, metadata, entries, _ = parts(row)
                    kept = {struct.unpack_from("<I", entry, 24)[0]: entry for entry in entries}
                    output.append(rebuild(row, metadata, [kept[identity] if identity in kept else write_mhip(identity, i, track_persistent_id=ids_to_persistent[identity]) for i, identity in enumerate(all_ids)])); changed = True
                else:
                    output.append(offset)
            output += appended.get(kind, [])
            if changed:
                edits.append((at, output))
        result, _ = reference_rebuild(source, edits)
        parse_itunesdb(io.BytesIO(result))
        return result, {"tracks": identities, "playlist_id": str(playlist_id) if playlist_id else None}

    def add(source, request, playlist="Playlist 日本語", seed=10000, valid=True):
        strings = (request.title, request.location, request.artist or "", request.album or "", request.album_artist or "", request.genre or "", playlist or "")
        arguments = " ".join(value.encode().hex() or "-" for value in strings)
        facts = (request.size, request.length, request.bitrate, request.sample_rate, request.year, request.track_number, request.total_tracks, request.disc_number, request.total_discs, int(request.vbr))
        commands.append(f"music-add {source.hex()} {now} {seed} {arguments} " + " ".join(map(str, facts)))
        if valid:
            result, identities = reference(source, [request], playlist, seed)
            expected.append({"ok": True, "encoded": result.hex(), "consistent": True, "pending_categories": ["500"], **identities["tracks"][0], "playlist_id": identities["playlist_id"]})
            return result
        expected.append({"ok": False})
        return None

    def song(**overrides):
        values = {"title": "Neuer Titel 🎧", "location": ":iPod_Control:Music:F01:NEW.mp3", "artist": "New Artist", "album": "New Album", "album_artist": "", "genre": "Rock", "size": 2345678, "length": 180123, "bitrate": 192, "sample_rate": 44100, "year": 2026, "track_number": 2, "total_tracks": 12}
        values.update(overrides)
        return TrackInfo(**values)

    def add_batch(source, requests, playlist="Album 日本語", seed=10000, valid=True):
        arguments = []
        for request in requests:
            strings = (request.title, request.location, request.artist or "", request.album or "", request.album_artist or "", request.genre or "")
            arguments += [value.encode().hex() or "-" for value in strings]
            facts = (request.size, request.length, request.bitrate, request.sample_rate, request.year, request.track_number, request.total_tracks, request.disc_number, request.total_discs, int(request.vbr))
            arguments += list(map(str, facts))
        commands.append(f"music-batch {source.hex()} {now} {seed} {(playlist or '').encode().hex() or '-'} {len(requests)} " + " ".join(arguments))
        if valid:
            result, identities = reference(source, requests, playlist, seed)
            expected.append({"ok": True, "encoded": result.hex(), "consistent": True, "pending_categories": ["500"], **identities})
            return result
        expected.append({"ok": False})
        return None

    def album():
        return [song(title=f"Batch {i} 🎵", location=f":iPod_Control:Music:F02:BATCH{i}.mp3", artist=artist, album=title, album_artist=group)
                for i, (artist, title, group) in enumerate([
                    ("Artist", "Album", ""), ("New", "Shared", "Group"), ("New", "Shared", "Group"),
                    ("Guest", "Shared", "Group"), ("", "", ""), ("", "", ""), ("artist", "Album", "")])]

    for platform in (1, 2):
        for version in (0x19, 0x2D, 0x4F):
            for count in (0, 1, 7):
                source = write_mhbd([TrackInfo(title=f"Old {i}", location=f":iPod_Control:Music:F00:OLD{i}.mp3", artist="Artist", album="Album", db_track_id=10000 + i, date_added=1600000000) for i in range(count)],
                    db_id=2000, platform=platform, reference_info={"version": version, "db_id_2": 3000}, master_playlist_id=100, podcast_master_playlist_id=101,
                    playlists_type2=[PlaylistInfo("Live all", [], playlist_id=600, smart_prefs=SmartPlaylistPrefs(check_rules=False, check_limits=False), smart_rules=SmartPlaylistRules()),
                                     PlaylistInfo("Frozen", [], playlist_id=601, smart_prefs=SmartPlaylistPrefs(live_update=False), smart_rules=SmartPlaylistRules())],
                    playlists_type3=[], playlists_type5=[PlaylistInfo("Music", [], playlist_id=500, master=True, mhsd5_type=4)])
                first = add(source, song())
                add(first, song(title="Second", location=":iPod_Control:Music:F02:NEXT.mp3", vbr=True, sample_rate=48000))
                add(source, song(artist="Artist", album="Album"), playlist=None)
                add(source, song(artist="", album="", genre="", sample_rate=22050), playlist=None)
                add(source, song(location=":iPod_Control:Music:F00:CON.mp3"), valid=False)
                add(source, song(size=0), valid=False)
                add(first, song(), valid=False)  # duplicate actual device path
                # A version outside the three recorded profiles is still authored:
                # the retained writer derives the MHIT header from the version
                # class, so 0x50 must render exactly like 0x4F.
                unknown = bytearray(source); struct.pack_into("<I", unknown, 16, 80)
                add(bytes(unknown), song())
                batch = add_batch(source, album())
                add_batch(batch, [song(title=f"More {i}", location=f":iPod_Control:Music:F03:MORE{i}.mp3", artist="New", album="Shared", album_artist="Group") for i in range(3)], playlist=None)
                add_batch(source, list(reversed(album())), playlist=None)
                invalid = album(); invalid[-1].location = ":iPod_Control:Music:F02:batch0.MP3"
                add_batch(source, invalid, valid=False)
                invalid = album(); invalid[-1].size = 0
                add_batch(source, invalid, valid=False)
                add_batch(source, [], valid=False)
    add_batch(source, [song(title=f"Large {i}", location=f":iPod_Control:Music:F05:LARGE{i}.mp3", artist=f"Artist {i % 5}", album=f"Album {i % 11}", album_artist="Shared") for i in range(256)])

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
    process = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True,
                             text=True, encoding="utf-8", env=env, timeout=180, check=False)
    assert process.returncode == 0, process.stderr
    lines = process.stdout.splitlines()
    assert len(lines) == len(expected), (len(lines), len(expected), process.stderr)
    for i, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            if key == "encoded" and actual.get(key) is not None and actual[key] != value:
                left, right = bytes.fromhex(actual[key]), bytes.fromhex(value)
                offset = next((n for n, (a, b) in enumerate(zip(left, right, strict=False)) if a != b), min(len(left), len(right)))
                raise AssertionError((i, "first differing byte", offset, left[max(0, offset - 12):offset + 20].hex(), right[max(0, offset - 12):offset + 20].hex(), [(at, kind) for at, _, kind, _ in datasets(right) if at <= offset]))
            assert actual.get(key) == value, (i, key, str(actual.get(key))[:180], str(value)[:180], actual.get("error"))
    print(json.dumps({"ok": True, "music_addition_cases": len(expected), "complete_draft_comparison": True, "profiles": [25, 45, 79], "device_writes": False}))


if __name__ == "__main__":
    main()
