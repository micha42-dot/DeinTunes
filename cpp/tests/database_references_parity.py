"""Check native reference diagnostics against valid Python databases and targeted corruptions."""

import argparse
import io
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

from database_rebuild_parity import reference_rebuild
from database_rewrite_parity import datasets, reference_rewrite
from record_codec_parity import parts, rebuild

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    args = parser.parse_args()
    commands, expected = [], []

    def add(source, code=None, identity=None, limit=1024, complete=True):
        # Structural validation belongs to the existing, independent parser.
        parse_itunesdb(io.BytesIO(source))
        commands.append(f"database-references {source.hex()} {limit}")
        expected.append((code, identity, complete))

    def patch(source, offset, raw, field_offset, value, fmt="I"):
        changed = bytearray(raw)
        struct.pack_into("<" + fmt, changed, field_offset, value)
        return reference_rewrite(source, {offset: changed})

    for platform in (1, 2):
        for version in (0x19, 0x4F):
            for count in (0, 1, 3, 33):
                persistent = [0xFEDCBA9800000000 + i for i in range(count)]
                tracks = [TrackInfo(title=f"Titel 日本語 {i}", artist=f"Artist {i % 2}", album=f"Show {i % 3}",
                                    location=f":iPod_Control:Music:F00:T{i}.mp3", db_track_id=persistent[i], media_type=4) for i in range(count)]
                source = write_mhbd(tracks, db_id=0xFEDCBA9889ABCDEF, platform=platform, reference_info={"version": version},
                    master_playlist_id=100, podcast_master_playlist_id=101,
                    playlists_type2=[PlaylistInfo("Normal", persistent[:1] * 2 + persistent[1:], playlist_id=400),
                                     PlaylistInfo("Folder A", [], playlist_id=500, playlist_kind_flags=0x100),
                                     PlaylistInfo("Folder B", [], playlist_id=501, playlist_kind_flags=0x100)],
                    playlists_type3=[PlaylistInfo("Podcasts", persistent, playlist_id=400, podcast_flag=1)],
                    playlists_type5=[PlaylistInfo("Category", persistent[-1:], playlist_id=400, master=True, mhsd5_type=4)])
                add(source)
                groups = datasets(source)
                track_at, _, _, track_rows = next(group for group in groups if group[2] == 1)
                _, _, _, primary = next(group for group in groups if group[2] == 2)
                master_at, master = primary[0]
                user_at, user = next((offset, raw) for offset, raw in primary if struct.unpack_from("<Q", raw, 28)[0] == 400)
                add(patch(source, master_at, master, 20, 0, "B"), "missing_master", 0)
                add(patch(source, user_at, user, 20, 1, "B"), "duplicate_master", 400)
                add(patch(source, user_at, user, 28, 0, "Q"), "missing_playlist_id", 0)
                add(patch(source, user_at, user, 28, 100, "Q"), "duplicate_playlist_id", 100)
                add(patch(source, user_at, user, 68, 99999, "Q"), "conflicting_playlist_alias", 99999)
                add(patch(source, user_at, user, 48, 99999, "Q"), "dangling_parent", 99999)
                add(patch(source, user_at, user, 48, 100, "Q"), "parent_not_folder", 100)
                folder_at, folder = next((offset, raw) for offset, raw in primary if struct.unpack_from("<Q", raw, 28)[0] == 500)
                add(patch(source, folder_at, folder, 48, 500, "Q"), "folder_cycle", 500)
                # Exercise container-level diagnostics without relying on the new C++ composer.
                for missing in (1, 2):
                    kept = [source[at:at + size] for at, size, kind, _ in groups if kind != missing]
                    changed = bytearray(source[:struct.unpack_from("<I", source, 4)[0]] + b"".join(kept))
                    struct.pack_into("<I", changed, 8, len(changed)); struct.pack_into("<I", changed, 20, len(kept))
                    add(bytes(changed), "missing_dataset", missing)
                at, size, _, _ = groups[0]
                duplicate = bytearray(source + source[at:at + size])
                struct.pack_into("<I", duplicate, 8, len(duplicate)); struct.pack_into("<I", duplicate, 20, len(groups) + 1)
                add(bytes(duplicate), "duplicate_dataset", groups[0][2])
                if not track_rows:
                    continue
                first_at, first = track_rows[0]
                first_id = struct.unpack_from("<I", first, 16)[0]
                add(patch(source, first_at, first, 16, 0), "missing_track_id", 0)
                add(patch(source, first_at, first, 112, 0, "Q"), "missing_track_persistent_id", 0)
                add(patch(source, first_at, first, 168, 99999, "Q"), "conflicting_track_alias", 99999)
                if struct.unpack_from("<I", first, 4)[0] >= 292:
                    add(patch(source, first_at, first, 288, 99999), "dangling_album", 99999)
                if struct.unpack_from("<I", first, 4)[0] >= 484:
                    add(patch(source, first_at, first, 480, 99999), "dangling_artist", 99999)
                if len(track_rows) > 1:
                    second_at, second = track_rows[1]
                    add(patch(source, second_at, second, 16, first_id), "duplicate_track_id", first_id)
                    add(patch(source, second_at, second, 112, persistent[0], "Q"), "duplicate_track_persistent_id", persistent[0])
                for _, _, kind, rows in groups:
                    if kind in (4, 8) and rows:
                        offset, raw = rows[0]
                        add(patch(source, offset, raw, 16, 0), "missing_album_id" if kind == 4 else "missing_artist_id", 0)
                        if kind == 4:
                            add(patch(source, offset, raw, 32, 99999, "Q"), "dangling_album_track", 99999)
                        if len(rows) > 1:
                            offset, raw = rows[1]
                            repeated = struct.unpack_from("<I", rows[0][1], 16)[0]
                            add(patch(source, offset, raw, 16, repeated), "duplicate_album_id" if kind == 4 else "duplicate_artist_id", repeated)
                _, metadata, entries, _ = parts(user)
                altered = bytearray(entries[0]); struct.pack_into("<I", altered, 24, 99999)
                add(reference_rewrite(source, {user_at: rebuild(user, metadata, [bytes(altered), *entries[1:]])}), "dangling_track", 99999)
                altered = bytearray(entries[0]); struct.pack_into("<Q", altered, 44, 99999)
                add(reference_rewrite(source, {user_at: rebuild(user, metadata, [bytes(altered), *entries[1:]])}), "conflicting_entry_persistent_id", 99999)
                altered = bytearray(entries[0]); struct.pack_into("<I", altered, 24, 0)
                add(reference_rewrite(source, {user_at: rebuild(user, metadata, [bytes(altered), *entries[1:]])}), "missing_entry_track", 0)
                _, metadata, entries, _ = parts(master)
                add(reference_rewrite(source, {master_at: rebuild(master, metadata, entries[1:])}), "master_missing_track", first_id)
                add(reference_rewrite(source, {master_at: rebuild(master, metadata, [*entries, entries[0]])}), "master_duplicate_track", first_id)
                for _, _, kind, rows in groups:
                    if kind == 3:
                        for offset, row in rows:
                            if struct.unpack_from("<Q", row, 28)[0] != 400:
                                continue
                            _, metadata, entries, _ = parts(row)
                            group = next(i for i, entry in enumerate(entries) if struct.unpack_from("<H", entry, 16)[0] == 256)
                            episode = next(i for i, entry in enumerate(entries) if struct.unpack_from("<H", entry, 16)[0] == 0)
                            for field, value, code in ((16, 2, "unsupported_group_flag"), (24, 1, "invalid_group_header")):
                                changed = list(entries); item = bytearray(changed[group]); struct.pack_into("<I" if field == 24 else "<H", item, field, value); changed[group] = bytes(item)
                                identity = value if field == 16 else struct.unpack_from("<I", item, 20)[0]
                                add(reference_rewrite(source, {offset: rebuild(row, metadata, changed)}), code, identity)
                            for parent in (0, 99999):
                                changed = list(entries); item = bytearray(changed[episode]); struct.pack_into("<I", item, 32, parent); changed[episode] = bytes(item)
                                add(reference_rewrite(source, {offset: rebuild(row, metadata, changed)}), "dangling_group", parent)
                # Removing a track from the new composer must be caught as a stale reference.
                removed, _ = reference_rebuild(source, [(track_at, [offset for offset, _ in track_rows[1:]])])
                add(removed, "dangling_track", first_id)
                broken = patch(source, first_at, first, 16, 0)
                add(broken, "missing_track_id", 0, limit=1, complete=False)

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
    process = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n",
        capture_output=True, text=True, encoding="utf-8", env=env, timeout=120, check=False)
    assert process.returncode == 0, process.stderr
    lines = process.stdout.splitlines()
    assert len(lines) == len(expected), (len(lines), len(expected), process.stderr)
    for i, (line, (code, identity, complete)) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        assert actual.get("ok") is True, (i, actual)
        assert actual["complete"] == complete and actual["consistent"] == (code is None), (i, actual)
        if code is None:
            assert actual["issues"] == [], (i, actual)
        else:
            assert any(issue["code"] == code and int(issue["id"]) == identity for issue in actual["issues"]), (i, code, identity, actual)
    print(json.dumps({"ok": True, "reference_cases": len(expected), "source_platforms": [1, 2], "versions": [0x19, 0x4F], "device_writes": False}))


if __name__ == "__main__":
    main()
