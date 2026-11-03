"""Compare atomic C++ smart dependency batches to the retained Python orchestrator."""

import argparse
import io
import json
import os
import random
import struct
import subprocess
import sys
import time
from pathlib import Path

from database_rewrite_parity import datasets, reference_rewrite
from record_codec_parity import parts
from smart_materialization_parity import reference_materialize

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_parser.ipod_library import _inline_track_strings
    from iopenpod.itunesdb_parser.mhod_parser import _parse_mhod50, _parse_mhod51
    from iopenpod.itunesdb_shared.device_time import DeviceTimeContext
    from iopenpod.itunesdb_shared.extraction import extract_datasets
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhod_spl_writer import SmartPlaylistPrefs, SmartPlaylistRule, SmartPlaylistRules, prefs_from_parsed, rules_from_parsed
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo
    from iopenpod.sync._playlist_builder import _reevaluate_live_update
    from iopenpod.sync._track_conversion import track_dict_to_info, trackinfo_to_eval_dict
    from iopenpod.sync.spl_evaluator import spl_update

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    now = int(time.time())
    commands, expected = [], []
    rng = random.Random(11012026)
    context = DeviceTimeContext.utc()
    target_base = 0xFEDCBA9800000000

    def case(count, infos, force=False, invalid=False):
        tracks = [TrackInfo(title=f"Track {n}", artist="Artist", album="Album", location=f":iPod_Control:Music:F00:T{n}.mp3", db_track_id=n + 100, play_count=n % 9, length=n * 1000, size=n * 1024) for n in range(count)]
        source = write_mhbd(tracks, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789, playlists_type2=infos, playlists_type5=[])
        commands.append(f"smart-batch {source.hex()} {int(force)} {now} UTC 1234 0")
        if invalid:
            expected.append({"ok": False})
            return
        parsed = extract_datasets(parse_itunesdb(io.BytesIO(source), time_context=context))
        _inline_track_strings(parsed)
        rows = [{**trackinfo_to_eval_dict(track_dict_to_info(row)), "track_id": row["track_id"]} for row in parsed["mhlt"]]
        persistent = {row["track_id"]: row["db_track_id"] for row in parsed["mhlt"]}
        candidates, originals, raw = [], {}, {}
        for _, _, kind, records in datasets(source):
            if kind not in (2, 3):
                continue
            for offset, row in records:
                identity = struct.unpack_from("<Q", row, 28)[0]
                if identity in (456, 789):
                    continue
                raw[(kind, identity)] = (offset, row)
                if kind != 2:
                    continue
                _, metadata, entries, _ = parts(row)
                documents = {struct.unpack_from("<I", item, 12)[0]: item for item in metadata}
                old = [struct.unpack_from("<I", entry, 24)[0] for entry in entries]
                info = PlaylistInfo(str(identity), old, playlist_id=identity)
                if 50 in documents:
                    p, r = documents[50], documents[51]
                    info.smart_prefs = prefs_from_parsed(_parse_mhod50(p, 24, len(p) - 24))
                    info.smart_rules = rules_from_parsed(_parse_mhod51(r, 24, len(r) - 24))
                    originals[identity] = bool(info.smart_prefs.live_update)
                    if force:
                        info.smart_prefs.live_update = True
                candidates.append(info)
        _reevaluate_live_update(candidates, [], set(persistent), rows, spl_update, context)
        changes, reports = {}, []
        for info in candidates:
            if not info.smart_prefs:
                continue
            active = force or originals[info.playlist_id]
            report = {"id": str(info.playlist_id), "evaluated": active, "selection_changed": False, "changed_records": 0, "added": [], "removed": [], "added_groups": [], "removed_groups": []}
            if active:
                for kind in (2, 3):
                    offset, row = raw[(kind, info.playlist_id)]
                    result = reference_materialize(row, info.track_ids, persistent)
                    if kind == 2:
                        report.update({key: result[key] for key in ("selection_changed", "added", "removed")})
                    if result["changed"]:
                        changes[offset] = bytes.fromhex(result["encoded"])
                        report["changed_records"] += 1
            reports.append(report)
        encoded = reference_rewrite(source, changes)
        parsed_result = extract_datasets(parse_itunesdb(io.BytesIO(encoded), time_context=context))
        assert len(parsed_result["mhlt"]) == count
        expected.append({"ok": True, "encoded": encoded.hex(), "changed": encoded != source, "reports": reports})

    def smart(n, rule, live=True, check=True):
        return PlaylistInfo(str(n), [100], playlist_id=target_base + n, smart_prefs=SmartPlaylistPrefs(live_update=live, check_rules=check), smart_rules=SmartPlaylistRules(rules=rule))

    for count in (0, 1, 31, 2048):
        a = smart(1, [SmartPlaylistRule(22, 0x10, from_value=3)])
        b = smart(2, [SmartPlaylistRule(40, 1, from_value=target_base + 1)])
        c = smart(3, [SmartPlaylistRule(40, 0x02000001, from_value=target_base + 1)])
        for order in ([b, c, a], [a, b, c], [c, b, a]):
            case(count, order)
        case(count, [smart(1, [SmartPlaylistRule(40, 1, from_value=target_base + 2)]), smart(2, [], live=False)])
        case(count, [smart(1, [SmartPlaylistRule(40, 1, from_value=999)], check=False)])
        case(count, [smart(1, [SmartPlaylistRule(40, 1, from_value=999)])], invalid=True)
        case(count, [smart(1, [SmartPlaylistRule(40, 1, from_value=target_base + 2)]), smart(2, [SmartPlaylistRule(40, 1, from_value=target_base + 1)])], invalid=True)
        case(count, [smart(1, [SmartPlaylistRule(40, 1, from_value=target_base + 1)])], invalid=True)
        case(count, [smart(1, [SmartPlaylistRule(40, 1, from_value=target_base + 2)]), smart(2, [], live=False)], force=True)
    for _ in range(60):
        count = rng.choice((0, 1, 9, 31))
        infos = []
        for n in range(1, rng.randrange(2, 10)):
            rules = [SmartPlaylistRule(40, rng.choice((1, 0x02000001)), from_value=target_base + rng.randrange(1, n))] if n > 1 else [SmartPlaylistRule(22, 0x10, from_value=rng.randrange(8))]
            info = smart(n, rules, live=rng.choice((True, True, False)))
            info.smart_prefs.check_limits = True
            info.smart_prefs.limit_sort = 20
            info.smart_prefs.limit_value = rng.randrange(12)
            infos.append(info)
        rng.shuffle(infos)
        case(count, infos, force=rng.choice((True, False)))
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    answers = run.stdout.splitlines()
    assert len(answers) == len(expected), (len(answers), len(expected))
    for index, (answer, wanted) in enumerate(zip(answers, expected, strict=True)):
        actual = json.loads(answer)
        for key, value in wanted.items():
            assert actual.get(key) == value, (index, key, str(actual.get(key))[:200], str(value)[:200], actual.get("error"))
    print(json.dumps({"ok": True, "batch_cases": len(commands), "device_writes": False, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
