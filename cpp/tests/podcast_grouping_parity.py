"""Compare real podcast group bytes, preservation and dataset drafts with Python."""

import argparse
import io
import itertools
import json
import os
import random
import struct
import subprocess
import sys
from collections import OrderedDict
from pathlib import Path

from database_rewrite_parity import datasets, reference_rewrite
from record_codec_parity import parts, rebuild
from smart_materialization_parity import reference_materialize

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def word(raw, offset):
    return struct.unpack_from("<I", raw, offset)[0]


def group_reference(source, tracks, selected, first, reserved=(), allocated_out=None):
    from iopenpod.itunesdb_writer.mhip_writer import write_mhip, write_mhip_podcast_group, write_mhod_position

    _, _, old_entries, _ = parts(source)
    old_tracks, groups_by_album, old_groups, used = {}, {}, [], set(reserved)
    previous = []
    current = None
    for raw in old_entries:
        own = word(raw, 20)
        if own:
            used.add(own)
        if struct.unpack_from("<H", raw, 16)[0]:
            current = (own, raw)
            old_groups.append(own)
        else:
            track = word(raw, 24)
            old_tracks[track] = raw
            previous.append(track)
            if current:
                album = tracks[track][0]
                if album in groups_by_album:
                    assert groups_by_album[album][0] == current[0]
                groups_by_album[album] = current
    cursor = first

    def allocate():
        nonlocal cursor
        while cursor in used:
            cursor += 1
        assert 0 < cursor <= 0xFFFFFFFF
        result = cursor
        used.add(result)
        cursor += 1
        if allocated_out is not None:
            allocated_out.append(result)
        return result

    desired = OrderedDict()
    for track in selected:
        desired.setdefault(tracks[track][0], []).append(track)
    entries, ordered, kept_groups, added_groups, added_tracks = [], [], set(), [], []
    for album, ids in desired.items():
        if album in groups_by_album:
            parent, raw = groups_by_album[album]
            entries.append(raw)
            kept_groups.add(parent)
        else:
            parent = allocate()
            entries.append(write_mhip_podcast_group(album or "Unknown", parent))
            added_groups.append(parent)
        for track in ids:
            if track in old_tracks:
                raw = old_tracks[track]
                header, metadata, _, _ = parts(raw)
                own = word(header, 20) or allocate()
                struct.pack_into("<I", header, 20, own)
                struct.pack_into("<I", header, 32, parent)
                found = False
                for n, item in enumerate(metadata):
                    if word(item, 12) == 100:
                        assert not found
                        found = True
                        item = bytearray(item)
                        struct.pack_into("<I", item, word(item, 4), own)
                        metadata[n] = bytes(item)
                if not found:
                    metadata.append(write_mhod_position(own))
                adjusted = bytes(header) + raw[len(header) :]
                entries.append(rebuild(adjusted, metadata))
            else:
                own = allocate()
                entries.append(write_mhip(track, own, own, podcast_group_ref=parent, track_persistent_id=tracks[track][1]))
                added_tracks.append(track)
            ordered.append(track)
    encoded = rebuild(source, entries=entries)
    return {"ok": True, "encoded": encoded.hex(), "changed": encoded != source, "selection_changed": previous != ordered, "added": added_tracks, "removed": [track for track in previous if track not in selected], "added_groups": added_groups, "removed_groups": [group for group in old_groups if group not in kept_groups]}


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_parser.ipod_library import _inline_track_strings
    from iopenpod.itunesdb_parser.mhod_parser import _parse_mhod50, _parse_mhod51
    from iopenpod.itunesdb_shared.device_time import DeviceTimeContext
    from iopenpod.itunesdb_shared.extraction import extract_datasets
    from iopenpod.itunesdb_shared.mhod_defs import write_mhod_header
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhod_spl_writer import SmartPlaylistPrefs, SmartPlaylistRule, SmartPlaylistRules, prefs_from_parsed, rules_from_parsed
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo, _build_podcast_grouped_mhips, write_mhyp
    from iopenpod.sync._playlist_builder import _reevaluate_live_update
    from iopenpod.sync._track_conversion import track_dict_to_info, trackinfo_to_eval_dict
    from iopenpod.sync.spl_evaluator import spl_update

    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--executable", type=Path)
    mode.add_argument("--reference-only", action="store_true", help="Validate reference vectors; does not execute/check C++")
    args = parser.parse_args()
    commands, expected = [], []
    counts = {"fresh": 0, "trim": 0, "materialization": 0, "database": 0, "smart_batches": 0, "rejections": 0}

    def add(command, wanted, category):
        commands.append(command)
        expected.append(wanted)
        counts[category] += 1

    def packed(tracks):
        return str(len(tracks)) + "".join(f" {track} {pid} {album.encode().hex() or '-'}" for track, (album, pid) in tracks.items())

    def fresh(albums, first=100):
        ids = list(range(1, len(albums) + 1))
        raw, count = _build_podcast_grouped_mhips(ids, dict(zip(ids, albums, strict=True)), first)
        group_count = len(set(albums))
        tracks = {track: (album, 0) for track, album in zip(ids, albums, strict=True)}
        following = first + count
        add(f"podcast-entries {first} {packed(tracks)}", {"ok": True, "encoded": raw.hex(), "count": count, "groups": group_count, "next": following if following <= 0xFFFFFFFF else None}, "fresh")

    names = ["A", "B", "", " ", "\t", "\u00a0Show\u3000", "Straße 🎧", "e\u0301", "é", "A\x00B", "\u200b", "長い名前" * 2000]
    fresh([])
    for name in names:
        fresh([name])
        fresh([name, "Other", name])
    fresh(["A"], 0xFFFFFFFE)
    rng = random.Random(11032026)
    for _ in range(90):
        fresh([rng.choice(names[:11]) for _ in range(rng.randrange(20))], rng.randrange(1, 100000))
    for cp in range(0x110000):
        if chr(cp).isspace():
            for value in (chr(cp), chr(cp) + "A" + chr(cp), "A" + chr(cp) + "B"):
                add(f"trim-text {value.encode().hex()}", {"ok": True, "text": value.strip()}, "trim")
    for value in ("\u200bA\u200b", "\ufeffA\ufeff", "é", "e\u0301", "Straße", "", " A\x00 "):
        add(f"trim-text {value.encode().hex() or '-'}", {"ok": True, "text": value.strip()}, "trim")
    for raw in (b"\xff A \xfe", b" \xe2\x82 ", b"\x80"):
        add(f"trim-text {raw.hex()}", {"ok": True, "text": raw.decode("utf-8", "replace").strip()}, "trim")

    tracks = {1: ("A", 101), 2: ("B", 102), 3: ("A", 103), 4: (" ", 104), 5: ("", 105), 6: ("New", 106)}
    source = write_mhyp("Podcasts 🎧", [1, 2, 3, 4, 5], playlist_id=555, timestamp=1700000000, podcast_flag=1, podcast_grouping=True, track_album_map={track: album for track, (album, _) in tracks.items()}, next_mhip_id_start=100)
    header, objects, entries, tail = parts(source)
    opaque = write_mhod_header(999, 31) + b"unknown"
    enriched = []
    for entry in entries:
        eh, em, _, et = parts(entry)
        eh += b"extended"
        struct.pack_into("<I", eh, 4, len(eh))
        struct.pack_into("<I", eh, 12, len(em) + 1)
        raw = eh + b"".join(em) + opaque + et + b"entry tail"
        struct.pack_into("<I", raw, 8, len(raw))
        enriched.append(bytes(raw))
    header += b"playlist extension"
    struct.pack_into("<I", header, 4, len(header))
    struct.pack_into("<I", header, 12, len(objects) + 1)
    struct.pack_into("<H", header, 40, struct.unpack_from("<H", header, 40)[0] + 2)
    raw = header + b"".join(objects) + opaque + b"".join(enriched) + b"playlist tail"
    struct.pack_into("<I", raw, 8, len(raw))
    source = bytes(raw)

    def materialize(raw, selection, tracks=tracks, first=100):
        wanted = group_reference(raw, tracks, selection, first)
        parsed = parse_itunesdb(io.BytesIO(bytes.fromhex(wanted["encoded"])), time_context=DeviceTimeContext.utc())
        assert {row["data"]["track_id"] for row in parsed["mhip_children"] if row["data"]["track_id"]} == set(selection)
        add(f"podcast-materialize {raw.hex()} {first} {len(selection)}" + "".join(f" {track}" for track in selection) + f" {packed(tracks)}", wanted, "materialization")

    for length in range(4):
        for selection in itertools.permutations((1, 2, 3, 6), length):
            materialize(source, list(selection))
    materialize(source, [1, 3, 2, 4, 5])
    flat = write_mhyp("Podcasts", [1, 2, 3], playlist_id=555, timestamp=1700000000, podcast_flag=1)
    for selection in ([1, 3, 6], [2, 1], [], [6]):
        materialize(flat, selection)

    def reject(raw, selection=(), tracks=tracks, first=100):
        add(f"podcast-materialize {raw.hex()} {first} {len(selection)}" + "".join(f" {track}" for track in selection) + f" {packed(tracks)}", {"ok": False}, "rejections")

    for ids in ((0,), (999,), (1, 1), (2**32,)):
        reject(source, ids)
    for offset, fmt, value in ((20, "B", 1), (42, "H", 0), (42, "H", 0x101), (80, "H", 4)):
        raw = bytearray(source)
        struct.pack_into("<" + fmt, raw, offset, value)
        reject(bytes(raw))
    for offset, fmt, value in ((20, "I", 100), (32, "I", 999), (44, "Q", 999), (36, "Q", 1)):
        _, _, entries, _ = parts(source)
        raw = bytearray(entries[1])
        struct.pack_into("<" + fmt, raw, offset, value)
        entries[1] = bytes(raw)
        reject(rebuild(source, entries=entries))
    _, _, entries, _ = parts(source)
    entries[0], entries[1] = entries[1], entries[0]
    reject(rebuild(source, entries=entries))
    _, _, entries, _ = parts(source)
    _, title_objects, _, _ = parts(entries[0])
    title = bytearray(title_objects[0][:24])
    struct.pack_into("<I", title, 8, 24)
    title_objects[0] = bytes(title)
    entries[0] = rebuild(entries[0], title_objects)
    reject(rebuild(source, entries=entries))
    changed = dict(tracks)
    changed[3] = ("B", 103)
    reject(source, tracks=changed)
    changed[1] = ("B", 101)
    reject(source, tracks=changed)
    add("podcast-entries 4294967295 1 1 0 41", {"ok": False}, "rejections")
    add("podcast-entries 0 0", {"ok": False}, "rejections")
    add("podcast-entries 1 1 1 0 ff", {"ok": False}, "rejections")

    for count in (0, 1, 31, 2048):
        media = [TrackInfo(title=f"Episode {n}", artist="Artist", album=f"Show {n % 3}", db_track_id=100 + n, podcast_flag=1, location=f":iPod_Control:Music:F00:T{n}.mp3") for n in range(count)]
        old = [100 + n for n in range(min(count, 8))]
        info = PlaylistInfo("Podcasts", old, playlist_id=555, podcast_flag=1)
        database = write_mhbd(media, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789, playlists_type2=[info])
        parsed_source = extract_datasets(parse_itunesdb(io.BytesIO(database), time_context=DeviceTimeContext.utc()))
        _inline_track_strings(parsed_source)
        source_tracks = {row["track_id"]: (row.get("Album", ""), row["db_track_id"]) for row in parsed_source["mhlt"]}
        actual_ids = list(source_tracks)
        references = [word(row, 20) for _, _, kind, rows in datasets(database) if kind in (2, 3, 5) for _, raw in rows for row in parts(raw)[2] if word(row, 20)] + list(source_tracks)
        first = max(references, default=0) + 1
        for selection in (actual_ids[:8], actual_ids[:12][::-1], [], actual_ids[-1:]):
            changes, primary_result, group_result = {}, None, None
            for _, _, kind, records in datasets(database):
                if kind not in (2, 3):
                    continue
                for offset, row in records:
                    if struct.unpack_from("<Q", row, 28)[0] != 555:
                        continue
                    if kind == 3:
                        result = group_reference(row, source_tracks, selection, first, references)
                        group_result = result
                    else:
                        result = reference_materialize(row, selection, {track: pid for track, (_, pid) in source_tracks.items()})
                        primary_result = result
                    if result["changed"]:
                        changes[offset] = bytes.fromhex(result["encoded"])
            assert primary_result is not None and group_result is not None
            encoded = reference_rewrite(database, changes)
            parse_itunesdb(io.BytesIO(encoded), time_context=DeviceTimeContext.utc())
            wanted = {key: primary_result[key] for key in ("ok", "selection_changed", "added", "removed")}
            wanted.update(encoded=encoded.hex(), changed=encoded != database, changed_records=len(changes), added_groups=group_result["added_groups"], removed_groups=group_result["removed_groups"])
            add(f"podcast-rebuild {database.hex()} 555 {len(selection)}" + "".join(f" {track}" for track in selection), wanted, "database")

    for live, force in ((True, False), (False, False), (False, True)):
        media = [TrackInfo(title=f"Episode {n}", artist="Artist", album=f"Show {n % 3}", db_track_id=100 + n, podcast_flag=1, play_count=n % 9, location=f":iPod_Control:Music:F00:T{n}.mp3") for n in range(31)]
        a = PlaylistInfo("A", [100, 101, 102], playlist_id=555, podcast_flag=1, smart_prefs=SmartPlaylistPrefs(live_update=live), smart_rules=SmartPlaylistRules(rules=[SmartPlaylistRule(22, 0x10, from_value=1)]))
        b = PlaylistInfo("B", [100], playlist_id=556, podcast_flag=1, smart_prefs=SmartPlaylistPrefs(), smart_rules=SmartPlaylistRules(rules=[SmartPlaylistRule(40, 1, from_value=555), SmartPlaylistRule(3, 0x01000002, string_value="1")]))
        database = write_mhbd(media, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789, playlists_type2=[b, a])
        parsed = extract_datasets(parse_itunesdb(io.BytesIO(database), time_context=DeviceTimeContext.utc()))
        _inline_track_strings(parsed)
        tracks = {row["track_id"]: (row.get("Album", ""), row["db_track_id"]) for row in parsed["mhlt"]}
        eval_rows = [{**trackinfo_to_eval_dict(track_dict_to_info(row)), "track_id": row["track_id"]} for row in parsed["mhlt"]]
        copies, infos, originally_live = {}, [], {}
        for _, _, kind, records in datasets(database):
            if kind not in (2, 3):
                continue
            for offset, row in records:
                identity = struct.unpack_from("<Q", row, 28)[0]
                if identity not in (555, 556):
                    continue
                copies[(kind, identity)] = (offset, row)
                if kind != 2:
                    continue
                _, objects, entries, _ = parts(row)
                documents = {word(item, 12): item for item in objects}
                info = PlaylistInfo(str(identity), [word(entry, 24) for entry in entries], playlist_id=identity, podcast_flag=1)
                p, r = documents[50], documents[51]
                info.smart_prefs = prefs_from_parsed(_parse_mhod50(p, 24, len(p) - 24))
                info.smart_rules = rules_from_parsed(_parse_mhod51(r, 24, len(r) - 24))
                originally_live[identity] = bool(info.smart_prefs.live_update)
                if force:
                    info.smart_prefs.live_update = True
                infos.append(info)
        _reevaluate_live_update(infos, [], set(tracks), eval_rows, spl_update, DeviceTimeContext.utc())
        lookup = {info.playlist_id: info for info in infos}
        reserved = list(tracks) + [word(entry, 20) for _, row in copies.values() for entry in parts(row)[2] if word(entry, 20)]
        first = max(reserved, default=0) + 1
        changes, reports = {}, {}
        for identity in (555, 556):
            active = force or originally_live[identity]
            report = {"id": str(identity), "evaluated": active, "selection_changed": False, "changed_records": 0, "added": [], "removed": [], "added_groups": [], "removed_groups": []}
            if active:
                selection = lookup[identity].track_ids
                for kind in (2, 3):
                    offset, row = copies[(kind, identity)]
                    if kind == 2:
                        result = reference_materialize(row, selection, {track: pid for track, (_, pid) in tracks.items()})
                        report.update({key: result[key] for key in ("selection_changed", "added", "removed")})
                    else:
                        allocated = []
                        result = group_reference(row, tracks, selection, first, reserved, allocated)
                        reserved.extend(allocated)
                        first = max(allocated, default=first - 1) + 1
                        report["added_groups"], report["removed_groups"] = result["added_groups"], result["removed_groups"]
                    if result["changed"]:
                        changes[offset] = bytes.fromhex(result["encoded"])
                        report["changed_records"] += 1
            reports[identity] = report
        encoded = reference_rewrite(database, changes)
        parse_itunesdb(io.BytesIO(encoded), time_context=DeviceTimeContext.utc())
        wanted = {"ok": True, "encoded": encoded.hex(), "changed": encoded != database, "reports": [reports[info.playlist_id] for info in infos]}
        add(f"smart-batch {database.hex()} {int(force)} 1700000000 UTC 42 0", wanted, "smart_batches")

    if args.reference_only:
        print(json.dumps({"reference_cases_prepared": len(commands), "counts": counts, "cpp_checked": False}, indent=2))
        return
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    result = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert result.returncode == 0, result.stderr
    # JSON Lines uses LF boundaries, not Unicode NEL/line/paragraph separators
    # that can legitimately occur inside decoded podcast titles.
    answers = result.stdout.removesuffix("\n").split("\n")
    assert len(answers) == len(expected), (len(answers), len(expected))
    for index, (answer, wanted) in enumerate(zip(answers, expected, strict=True)):
        actual = json.loads(answer)
        for key, value in wanted.items():
            assert actual.get(key) == value, (index, commands[index][:25], key, str(actual.get(key))[:200], str(value)[:200], actual.get("error"))
    print(json.dumps({"ok": True, "podcast_cases": len(commands), "counts": counts, "device_writes": False, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
