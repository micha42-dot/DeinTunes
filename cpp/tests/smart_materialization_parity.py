"""Compare smart MHIP materialization with real Python writers and independent parsing."""

import argparse
import io
import itertools
import json
import os
import struct
import subprocess
import sys
import time
from pathlib import Path

from database_rewrite_parity import datasets, reference_rewrite
from record_codec_parity import parts, rebuild

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def identity(entry):
    return struct.unpack_from("<I", entry, 24)[0]


def reference_materialize(source, selected, persistent):
    from iopenpod.itunesdb_writer.mhip_writer import write_mhip, write_mhod_position

    _, _, entries, _ = parts(source)
    old = {identity(entry): entry for entry in entries}
    previous = [identity(entry) for entry in entries]
    assert len(old) == len(previous)
    result = []
    for position, track in enumerate(selected):
        if track not in old:
            result.append(write_mhip(track, position, track_persistent_id=persistent[track]))
            continue
        entry = old[track]
        _, metadata, _, _ = parts(entry)
        indices = [n for n, item in enumerate(metadata) if struct.unpack_from("<I", item, 12)[0] == 100]
        assert len(indices) <= 1
        if indices:
            at = indices[0]
            value = bytearray(metadata[at])
            struct.pack_into("<I", value, struct.unpack_from("<I", value, 4)[0], position)
            metadata[at] = bytes(value)
        else:
            metadata.append(write_mhod_position(position))
        result.append(rebuild(entry, metadata))
    encoded = rebuild(source, entries=result)
    return {"ok": True, "encoded": encoded.hex(), "changed": encoded != source, "selection_changed": previous != selected, "added": [track for track in selected if track not in old], "removed": [track for track in previous if track not in selected]}


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_parser.ipod_library import _inline_track_strings
    from iopenpod.itunesdb_parser.mhod_parser import _parse_mhod50, _parse_mhod51
    from iopenpod.itunesdb_shared.device_time import DeviceTimeContext, use_device_time_context
    from iopenpod.itunesdb_shared.extraction import extract_datasets
    from iopenpod.itunesdb_shared.mhod_defs import write_mhod_header
    from iopenpod.itunesdb_writer.hash58 import write_hash58
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhod_spl_writer import SmartPlaylistPrefs, SmartPlaylistRule, SmartPlaylistRules
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo, PlaylistItemMeta, write_mhyp
    from iopenpod.sync._track_conversion import track_dict_to_info, trackinfo_to_eval_dict
    from iopenpod.sync.spl_evaluator import spl_update_from_parsed

    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--executable", type=Path)
    mode.add_argument("--reference-only", action="store_true", help="Validate reference vectors only; does not test C++")
    args = parser.parse_args()
    commands, expected = [], []
    standalone_valid = database_valid = rejection_cases = 0
    now, target = int(time.time()), 0xFEDCBA9876543210
    persistent = {1: 0xFEDCBA9800000001, 2: 0xFEDCBA9800000002, 3: 0, 0xFFFFFFFF: 0xFFFFFFFFFFFFFFFF}
    prefs = SmartPlaylistPrefs(check_limits=True, limit_sort=20, limit_value=2)
    rules = SmartPlaylistRules()
    with use_device_time_context(DeviceTimeContext.utc()):
        source = write_mhyp("Smart 🎧", [2, 1], playlist_id=target, timestamp=1700000000, smart_prefs=prefs, smart_rules=rules, item_metadata=[PlaylistItemMeta(group_id=7, track_persistent_id=persistent[2], mhip_persistent_id=0xFFFFFFFFFFFFFFFF), PlaylistItemMeta(track_persistent_id=persistent[1])])
    header, metadata, entries, _ = parts(source)
    header += b"unknown header"
    struct.pack_into("<I", header, 4, len(header))
    struct.pack_into("<H", header, 40, struct.unpack_from("<H", header, 40)[0] + 2)
    opaque = write_mhod_header(999, 31) + b"unknown"
    metadata.append(opaque)
    enriched = []
    for entry in entries:
        entry_header, objects, _, _ = parts(entry)
        entry_header += b"extended"
        struct.pack_into("<I", entry_header, 4, len(entry_header))
        position = bytearray(objects[0][:24] + b"head" + objects[0][24:] + b"tail")
        struct.pack_into("<I", position, 4, 28)
        struct.pack_into("<I", position, 8, len(position))
        objects[0] = bytes(position)
        struct.pack_into("<I", entry_header, 12, len(objects) + 1)
        entry = entry_header + b"".join(objects) + opaque + b"entry trailer"
        struct.pack_into("<I", entry, 8, len(entry))
        enriched.append(bytes(entry))
    struct.pack_into("<I", header, 12, len(metadata))
    struct.pack_into("<I", header, 16, len(enriched))
    assembled = header + b"".join(metadata) + b"".join(enriched) + b"playlist trailer"
    struct.pack_into("<I", assembled, 8, len(assembled))
    source = bytes(assembled)

    def add_raw(raw, selection, *, tracks=None, valid=True):
        nonlocal standalone_valid, rejection_cases
        tracks = persistent if tracks is None else tracks
        pack = str(len(tracks)) + "".join(f" {track} {pid} 0" for track, pid in tracks.items())
        commands.append(f"smart-materialize {raw.hex()} {len(selection)}" + "".join(f" {track}" for track in selection) + f" {pack}")
        if valid:
            result = reference_materialize(raw, selection, tracks)
            parsed = parse_itunesdb(io.BytesIO(bytes.fromhex(result["encoded"])), time_context=DeviceTimeContext.utc(), preserve_raw=True)
            assert [item["data"]["track_id"] for item in parsed["mhip_children"]] == selection
            expected.append(result)
            standalone_valid += 1
        else:
            expected.append({"ok": False})
            rejection_cases += 1

    for size in range(5):
        for selection in itertools.permutations(persistent, size):
            add_raw(source, list(selection))
    for removed_positions in ((0,), (1,), (0, 1)):
        _, _, rows, _ = parts(source)
        for index in removed_positions:
            _, objects, _, _ = parts(rows[index])
            rows[index] = rebuild(rows[index], [item for item in objects if struct.unpack_from("<I", item, 12)[0] != 100])
        add_raw(rebuild(source, entries=rows), [2, 1])
        add_raw(rebuild(source, entries=rows), [1, 3])
    # Old MHYP/MHIP versions omit extended identities but retain their original
    # headers when selected again. New entries still use the canonical writer.
    old_header, old_metadata, old_entries, trailer = parts(source)
    compact = []
    for entry in old_entries:
        eh, em, _, et = parts(entry)
        eh = eh[:44]
        struct.pack_into("<I", eh, 4, len(eh))
        encoded = eh + b"".join(em) + et
        struct.pack_into("<I", encoded, 8, len(encoded))
        compact.append(bytes(encoded))
    old_header = old_header[:60]
    struct.pack_into("<I", old_header, 4, len(old_header))
    old_source = old_header + b"".join(old_metadata) + b"".join(compact) + trailer
    struct.pack_into("<I", old_source, 8, len(old_source))
    add_raw(bytes(old_source), [1, 3, 2])
    add_raw(bytes(old_source), [2, 1])
    for selection in ([0], [999], [1, 1], [2**32]):
        add_raw(source, selection, valid=False)
    add_raw(source, [], tracks={1: persistent[1]}, valid=False)
    add_raw(source, [], tracks={**persistent, 2**32: 42}, valid=False)
    for offset, width, value in ((20, "B", 1), (28, "Q", 0), (42, "H", 0x100), (80, "H", 4)):
        invalid = bytearray(source)
        struct.pack_into("<" + width, invalid, offset, value)
        add_raw(bytes(invalid), [], valid=False)
    _, metadata, rows, _ = parts(source)
    add_raw(rebuild(source, metadata + [next(item for item in metadata if struct.unpack_from("<I", item, 12)[0] == 50)]), [], valid=False)
    add_raw(rebuild(source, [item for item in metadata if struct.unpack_from("<I", item, 12)[0] != 51]), [], valid=False)
    add_raw(rebuild(source, entries=rows + [rows[0]]), [], valid=False)
    for offset, width, value in ((16, "H", 256), (24, "I", 999), (32, "I", 1), (36, "Q", 1), (44, "Q", 123)):
        invalid = bytearray(rows[0])
        struct.pack_into("<" + width, invalid, offset, value)
        add_raw(rebuild(source, entries=[bytes(invalid), rows[1]]), [], valid=False)
    _, objects, _, _ = parts(rows[0])
    add_raw(rebuild(source, entries=[rebuild(rows[0], objects + [objects[0]]), rows[1]]), [], valid=False)
    shortened = bytearray(objects[0][:28])
    struct.pack_into("<I", shortened, 8, len(shortened))
    add_raw(rebuild(source, entries=[rebuild(rows[0], [bytes(shortened)] + objects[1:]), rows[1]]), [], valid=False)
    dependent = bytearray(opaque)
    struct.pack_into("<I", dependent, 12, 52)
    add_raw(rebuild(source, metadata + [bytes(dependent)]), [], valid=False)

    for count, platform in ((0, 1), (1, 2), (31, 1), (2048, 2)):
        for live, force in ((True, False), (False, False), (False, True)):
            actual_prefs = SmartPlaylistPrefs(live_update=live, check_limits=True, limit_sort=20, limit_value=5)
            actual_rules = SmartPlaylistRules(rules=[SmartPlaylistRule(22, 0x10, from_value=1)])
            tracks = [TrackInfo(title=f"Musik 🎧 {n}", artist="Artist", album="Album", location=f":iPod_Control:Music:F00:T{n}.mp3", db_track_id=100 + n, play_count=n % 9) for n in range(count)]
            old = [100] if count else []
            info = PlaylistInfo("Smart", old, playlist_id=target, smart_prefs=actual_prefs, smart_rules=actual_rules)
            database = bytearray(write_mhbd(tracks, platform=platform, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789, playlists_type2=[info, PlaylistInfo("Untouched", old, playlist_id=555)], playlists_type5=[info]))
            write_hash58(database, bytes.fromhex("0011223344556677"))
            database = bytes(database)
            parsed = extract_datasets(parse_itunesdb(io.BytesIO(database), time_context=DeviceTimeContext.utc()))
            _inline_track_strings(parsed)
            eval_rows = [{**trackinfo_to_eval_dict(track_dict_to_info(row)), "track_id": row["track_id"]} for row in parsed["mhlt"]]
            pids = {row["track_id"]: row["db_track_id"] for row in parsed["mhlt"]}
            by_dataset = {kind: (offset, row) for _, _, kind, records in datasets(database) if kind in (2, 3, 5) for offset, row in records if struct.unpack_from("<Q", row, 28)[0] == target}
            assert set(by_dataset) == {2, 3, 5}
            copies = [by_dataset[kind] for kind in (2, 3, 5)]
            changes, primary = {}, None
            if live or force:
                _, objects, _, _ = parts(copies[0][1])
                p, r = (next(item for item in objects if struct.unpack_from("<I", item, 12)[0] == kind) for kind in (50, 51))
                pp, rr = _parse_mhod50(p, 24, len(p) - 24), _parse_mhod51(r, 24, len(r) - 24)
                selection = spl_update_from_parsed(pp, rr, eval_rows, time_context=DeviceTimeContext.utc())
                for offset, row in copies:
                    result = reference_materialize(row, selection, pids)
                    primary = primary or result
                    if result["changed"]:
                        changes[offset] = bytes.fromhex(result["encoded"])
            encoded = reference_rewrite(database, changes)
            decoded = extract_datasets(parse_itunesdb(io.BytesIO(encoded), time_context=DeviceTimeContext.utc()))
            assert len(decoded["mhlt"]) == count  # Membership removal never deletes tracks.
            commands.append(f"smart-refresh {database.hex()} {target} {int(force)} {now} UTC 42 0")
            expected.append(
                {"ok": True, "encoded": encoded.hex(), "changed": encoded != database, "evaluated": live or force, "selection_changed": primary["selection_changed"] if primary else False, "changed_records": len(changes), "added": primary["added"] if primary else [], "removed": primary["removed"] if primary else []}
            )
            database_valid += 1

            if count == 31 and live:

                def reject_database(raw, identity=target, force=False):
                    nonlocal rejection_cases
                    parse_itunesdb(io.BytesIO(raw), time_context=DeviceTimeContext.utc())
                    commands.append(f"smart-refresh {raw.hex()} {identity} {int(force)} {now} UTC 42 0")
                    expected.append({"ok": False})
                    rejection_cases += 1

                primary_offset, primary_row = copies[0]
                mirror_offset, mirror_row = copies[1]
                for offset, row in ((primary_offset, primary_row), (mirror_offset, mirror_row)):
                    for field_offset, fmt, value in ((20, "B", 1), (42, "H", 0x100), (80, "H", 4)):
                        invalid = bytearray(row)
                        struct.pack_into("<" + fmt, invalid, field_offset, value)
                        reject_database(reference_rewrite(database, {offset: bytes(invalid)}))
                _, mirror_objects, mirror_entries, _ = parts(mirror_row)
                conflicting = []
                for item in mirror_objects:
                    item = bytearray(item)
                    if struct.unpack_from("<I", item, 12)[0] == 50:
                        struct.pack_into("<I", item, struct.unpack_from("<I", item, 4)[0] + 8, 3)
                    conflicting.append(bytes(item))
                reject_database(reference_rewrite(database, {mirror_offset: rebuild(mirror_row, conflicting)}))
                for raw_field, fmt, value in ((16, "H", 256), (44, "Q", 123)):
                    invalid = bytearray(mirror_entries[0])
                    struct.pack_into("<" + fmt, invalid, raw_field, value)
                    reject_database(reference_rewrite(database, {mirror_offset: rebuild(mirror_row, entries=[bytes(invalid)])}))
                # A second row with the same identity in either canonical or
                # auxiliary datasets must fail, even if the data looks harmless.
                for kind in (2, 3):
                    other_offset, other = next((offset, row) for _, _, dataset, records in datasets(database) if dataset == kind for offset, row in records if struct.unpack_from("<Q", row, 28)[0] == 555)
                    invalid = bytearray(other)
                    struct.pack_into("<Q", invalid, 28, target)
                    reject_database(reference_rewrite(database, {other_offset: bytes(invalid)}))
                invalid = bytearray(primary_row)
                struct.pack_into("<Q", invalid, 28, 99)
                reject_database(reference_rewrite(database, {primary_offset: bytes(invalid)}))
                for identity_value in (0, 42, 555):
                    reject_database(database, identity_value)

    if args.reference_only:
        print(json.dumps({"reference_vectors_validated": standalone_valid + database_valid, "rejection_cases_prepared": rejection_cases, "cpp_checked": False, "device_writes": False}, indent=2))
        return
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    answers = run.stdout.splitlines()
    assert len(answers) == len(expected), (len(answers), len(expected), run.stderr)
    for index, (line, result) in enumerate(zip(answers, expected, strict=True)):
        actual = json.loads(line)
        for key, value in result.items():
            assert actual.get(key) == value, (index, key, str(actual.get(key))[:200], str(value)[:200], actual.get("error"))
    print(json.dumps({"ok": True, "cases": len(commands), "standalone_cases": standalone_valid, "database_cases": database_valid, "rejection_cases": rejection_cases, "device_writes": False, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
