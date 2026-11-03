"""Compare real C++ smart selections with parsed Python rules and real databases."""

import argparse
import io
import json
import os
import random
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.application.local_playlists import evaluate
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_parser.ipod_library import _inline_track_strings
    from iopenpod.itunesdb_parser.mhod_parser import _parse_mhod50, _parse_mhod51
    from iopenpod.itunesdb_shared.device_time import DeviceTimeContext, use_device_time_context
    from iopenpod.itunesdb_shared.extraction import extract_datasets
    from iopenpod.itunesdb_shared.mhod_defs import (
        SPL_HOST_BOOLEAN_FIELD_KEYS,
        SPL_HOST_DATE_FIELD_KEYS,
        SPL_HOST_INT_FIELD_KEYS,
        SPL_HOST_STRING_FIELD_KEYS,
    )
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhod_spl_writer import (
        RuleGroup,
        SmartPlaylistPrefs,
        SmartPlaylistRule,
        SmartPlaylistRules,
        write_mhod50,
        write_mhod51,
    )
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo
    from iopenpod.sync._track_conversion import track_dict_to_info, trackinfo_to_eval_dict
    from iopenpod.sync.spl_evaluator import spl_update_from_parsed

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    now = int(time.time())
    commands, expected = [], []

    def add(command, result):
        commands.append(command)
        expected.append(result)

    def packed(rows, unavailable=()):
        values = [str(len(rows))]
        for row in rows:
            fields = []
            for field, key in SPL_HOST_STRING_FIELD_KEYS.items():
                if isinstance(row.get(key), str):
                    fields.append(f"{field} s {row[key].encode().hex() or '-'}")
            for field, key in {**SPL_HOST_INT_FIELD_KEYS, 0x85: "location_kind"}.items():
                if isinstance(row.get(key), int):
                    fields.append(f"{field} u {int(row[key])}")
            for field, key in SPL_HOST_DATE_FIELD_KEYS.items():
                if isinstance(row.get(key), int):
                    fields.append(f"{field} i {row[key]}")
            for field, key in SPL_HOST_BOOLEAN_FIELD_KEYS.items():
                value = row.get("checked_flag", 0) == 0 if field == 0x1D else bool(row.get("has_artwork") or row.get("artwork_count") or row.get("artwork_id_ref")) if field == 0x25 else bool(row.get("purchased_flag") or row.get("Purchased")) if field == 0x29 else bool(row.get(key, 0))
                fields.append(f"{field} b {int(value)}")
            fields += [f"{field} x -" for field in unavailable]
            values.append(f"{row['track_id']} {row.get('db_track_id', 0)} {len(fields)} " + " ".join(fields))
        return " ".join(values)

    def blobs(prefs, rules):
        p, r = write_mhod50(prefs), write_mhod51(rules)
        return p, r, _parse_mhod50(p, 24, len(p) - 24), _parse_mhod51(r, 24, len(r) - 24)

    def case(rows, rules=None, prefs=None, memberships=None, zone="UTC", *, longest=False, unavailable=(), error=False):
        prefs = prefs or SmartPlaylistPrefs()
        rules = rules or SmartPlaylistRules()
        p, r, pp, rr = blobs(prefs, rules)
        context = DeviceTimeContext.utc() if zone == "UTC" else DeviceTimeContext.fixed_offset(int(zone[1:]))
        lookup = "-" if memberships is None else str(len(memberships)) + "".join(f" {key} {len(ids)}" + "".join(f" {value}" for value in sorted(ids)) for key, ids in memberships.items())
        command = f"smart-eval {p.hex()} {r.hex()} {now} {zone} 1234 {int(longest)} {lookup} {packed(rows, unavailable)}"
        if error:
            add(command, {"ok": False})
        elif longest:
            playlist = {"playlist_id": 42, "local_order": "longest", "smart_playlist_data": pp, "smart_playlist_rules": rr}
            actual = evaluate(playlist, [{**row, "_path": f"track-{n}.mp3"} for n, row in enumerate(rows)], refresh=True)
            add(command, {"ok": True, "ids": [str(row["track_id"]) for row in actual]})
        else:
            result = spl_update_from_parsed(pp, rr, rows, memberships, context)
            add(command, {"ok": True, "ids": [str(value) for value in result]})

    names = ["Straße", "STRASSE", "The Alpha", "alpha", "é", "e\u0301", "漢字🎧", "", "Prefix suffix", "Other", "Ärzte", "Ende\x00"]
    rows = []
    offsets = (-9 * 86400, -8 * 86400, -7 * 86400 + 7200, -86400, 86400, 9 * 86400)
    for n, title in enumerate(names):
        row = {"track_id": 2**63 + n + 1, "Title": title, "length": n * 1000, "size": n * 1024 * 1024, "checked_flag": n % 3 == 0, "has_artwork": n % 2, "purchased_flag": n % 2, "compilation_flag": n % 3 == 1, "location_kind": 1 if n % 2 else 2}
        for field, key in SPL_HOST_STRING_FIELD_KEYS.items():
            row.setdefault(key, names[(n + field) % len(names)])
        for field, key in SPL_HOST_INT_FIELD_KEYS.items():
            row.setdefault(key, (0, 1, 7, 100, 0xFFFFFFFF, 2**64 - 1)[(n + field) % 6])
        for field, key in SPL_HOST_DATE_FIELD_KEYS.items():
            row[key] = now + offsets[(n + field) % len(offsets)]
        rows.append(row)
    string_actions = (0x01000001, 0x03000001, 0x01000002, 0x03000002, 0x01000004, 0x03000004, 0x01000008, 0x03000008)
    int_actions = (1, 0x02000001, 0x10, 0x02000010, 0x40, 0x02000040, 0x100, 0x02000100)
    for field in SPL_HOST_STRING_FIELD_KEYS:
        for action in string_actions:
            case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, action, string_value="strasse")]))
        case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, 0x01000002, string_value="")]))
    for field in SPL_HOST_INT_FIELD_KEYS:
        for action in int_actions:
            case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, action, from_value=100, to_value=1)]))
        case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, 1, from_value=2**64 - 1)]))
    for field in SPL_HOST_DATE_FIELD_KEYS:
        for zone, context in (("UTC", DeviceTimeContext.utc()), ("@20700", DeviceTimeContext.fixed_offset(20700))):
            for action in int_actions:
                case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, action, from_value=context.unix_to_mac(now - 86400), to_value=context.unix_to_mac(now + 86400))]), zone=zone)
            for action in (0x200, 0x02000200):
                case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, action, from_date=-7, from_units=86400)]), zone=zone)
        case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, 0x200, from_date=-(2**63), from_units=2**64 - 1)]))
    for field in SPL_HOST_BOOLEAN_FIELD_KEYS:
        for action in (1, 0x02000001):
            case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, action)]))
    membership = {0xFEDCBA9889ABCDEF: {rows[n]["track_id"] for n in (1, 3, 7)}, 123: set()}
    for field in (0x85, 0x3C):
        for action in (0x400, 0x02000400):
            case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(field, action, from_value=1)]))
    for playlist in membership:
        for action in (1, 0x02000001):
            case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(0x28, action, from_value=playlist)]), memberships=membership)
    for conjunction in ("AND", "OR"):
        nested = SmartPlaylistRules(conjunction, [SmartPlaylistRule(0x02, 0x01000002, string_value="a"), RuleGroup(SmartPlaylistRules("OR", [SmartPlaylistRule(0x19, 0x10, from_value=3), RuleGroup(SmartPlaylistRules("AND", []))]))])
        case(rows, nested)
        case(rows, SmartPlaylistRules(conjunction, [RuleGroup(SmartPlaylistRules("OR", []))]))
        case(rows, SmartPlaylistRules(conjunction, []))
    case(rows, prefs=SmartPlaylistPrefs(match_checked_only=True))
    rule_cases = len(commands)

    limits = [dict(row) for row in rows]
    for n, row in enumerate(limits):
        row.update(length=(0, 1000, 60000, 61000, 30000, 1800000)[n % 6], size=(0, 1, 1024 * 1024, 2 * 1024 * 1024, 1024**3)[n % 5])
    for limit_type in (1, 2, 3, 4, 5):
        for sort in (3, 4, 5, 7, 16, 20, 21, 23):
            for reverse in (0, 0x80000000):
                prefs = SmartPlaylistPrefs(check_rules=False, check_limits=True, limit_type=limit_type, limit_sort=sort | reverse, limit_value=1)
                case(limits, prefs=prefs)
        case(limits, prefs=SmartPlaylistPrefs(check_rules=False, check_limits=True, limit_type=limit_type, limit_sort=3, limit_value=0))
    for kind, count in ((1, 60), (4, 3600)):
        boundary = [{"track_id": n + 1, "Title": str(n), "length": 1000} for n in range(count)]
        prefs = SmartPlaylistPrefs(check_rules=False, check_limits=True, limit_type=kind, limit_sort=3, limit_value=1)
        case(boundary, prefs=prefs)
        case(boundary, prefs=prefs, longest=True)
    case(limits, prefs=SmartPlaylistPrefs(check_rules=False, check_limits=False), longest=True)
    case(limits, prefs=SmartPlaylistPrefs(check_rules=False, check_limits=True, limit_type=1, limit_value=2), longest=True)
    limit_cases = len(commands) - rule_cases

    # Unsupported semantics cannot masquerade as an empty or universal result.
    for rules in (SmartPlaylistRules(rules=[SmartPlaylistRule(0x9F, 0x03000001, string_value="work")]), SmartPlaylistRules(rules=[SmartPlaylistRule(0x19, 0x20, from_value=1)])):
        case(rows, rules, error=True)
    case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(0x28, 1, from_value=999)]), memberships=membership, error=True)
    case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(0x02, 0x01000002, string_value="a")]), unavailable=(2,), error=True)
    case(rows, SmartPlaylistRules(rules=[SmartPlaylistRule(0x9F, 1)]), prefs=SmartPlaylistPrefs(check_rules=False))
    case([{**rows[0], "track_id": 0}], error=True)
    case([rows[0], rows[0]], error=True)
    case(rows, prefs=SmartPlaylistPrefs(check_limits=True, limit_sort=99), error=True)
    case(rows, prefs=SmartPlaylistPrefs(check_limits=True, limit_type=99, limit_sort=3), error=True)

    rng = random.Random(51512026)
    for _ in range(120):
        field = rng.choice(list(SPL_HOST_INT_FIELD_KEYS))
        rules = SmartPlaylistRules(rng.choice(("AND", "OR")), [SmartPlaylistRule(field, rng.choice(int_actions), from_value=rng.randrange(150), to_value=rng.randrange(150)), SmartPlaylistRule(2, rng.choice(string_actions), string_value=rng.choice(("a", "STRASSE", "", "é")))])
        case(rows, rules, SmartPlaylistPrefs(check_limits=True, limit_sort=rng.choice((3, 4, 16, 20)), limit_type=rng.randrange(1, 6), limit_value=rng.randrange(4)))

    source_cases = 0
    for count in (0, 1, 31, 2048):
        tracks = [
            TrackInfo(
                title=f"Episode {n}",
                location=f":iPod_Control:Music:F00:T{n}.mp3",
                artist=f"Artist {n % 3}",
                album=f"Album {n % 7}",
                genre="Podcast",
                comment="Example",
                grouping="Group",
                composer="Composer",
                album_artist="Album Artist",
                show_name="Show",
                category="Category",
                description="Description",
                sort_name=f"Sort {n}",
                sort_artist="Sort Artist",
                sort_album="Sort Album",
                sort_album_artist="Sort AA",
                sort_composer="Sort Composer",
                sort_show="Sort Show",
                filetype="mp3",
                filetype_desc="MP3",
                size=100000,
                length=1000 * (n + 1),
                bitrate=128 + n % 3,
                sample_rate=44100,
                play_count=n % 9,
                skip_count=n % 3,
                rating=(n % 6) * 20,
                checked_flag=n % 2,
                compilation_flag=n % 3 == 0,
                purchased_aac_flag=n % 2,
                podcast_flag=n % 2,
                artwork_count=n % 2,
                season_number=n % 5,
                date_added=1700000000 + n,
                last_played=1700000000 + n * 10,
                last_modified=1700000000 + n,
                last_skipped=1700000000 + n,
            )
            for n in range(count)
        ]
        database = write_mhbd(tracks, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789, playlists_type2=[PlaylistInfo("Empty", [], playlist_id=555)])
        with use_device_time_context(DeviceTimeContext.utc()):
            parsed = extract_datasets(parse_itunesdb(io.BytesIO(database)))
        _inline_track_strings(parsed)
        eval_rows = [{**trackinfo_to_eval_dict(track_dict_to_info(row)), "track_id": row["track_id"]} for row in parsed["mhlt"]]
        source_rules = [SmartPlaylistRules(rules=[SmartPlaylistRule(6, 1, from_value=44100)]), SmartPlaylistRules(rules=[SmartPlaylistRule(0x39, 1, from_value=1)]), SmartPlaylistRules(rules=[SmartPlaylistRule(0x25, 1)]), SmartPlaylistRules(rules=[SmartPlaylistRule(0x85, 0x400, from_value=1)])]
        if count == 31:
            source_rules += [SmartPlaylistRules(rules=[SmartPlaylistRule(field, 0x01000002, string_value="o")]) for field in SPL_HOST_STRING_FIELD_KEYS]
            source_rules += [SmartPlaylistRules(rules=[SmartPlaylistRule(field, 0x10, from_value=0)]) for field in SPL_HOST_INT_FIELD_KEYS]
            source_rules += [SmartPlaylistRules(rules=[SmartPlaylistRule(field, 1)]) for field in SPL_HOST_BOOLEAN_FIELD_KEYS]
        if count == 2048:
            source_rules = [SmartPlaylistRules(rules=[SmartPlaylistRule(0x16, 0x10, from_value=3)])]
        for rules in source_rules:
            prefs = SmartPlaylistPrefs(check_limits=True, limit_sort=20, limit_value=15)
            p, r, pp, rr = blobs(prefs, rules)
            result = spl_update_from_parsed(pp, rr, eval_rows, {555: set()}, DeviceTimeContext.utc())
            add(f"smart-source {database.hex()} {p.hex()} {r.hex()} {now} UTC 1234 0", {"ok": True, "ids": [str(value) for value in result]})
            source_cases += 1
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    answers = run.stdout.splitlines()
    assert len(answers) == len(expected), (len(answers), len(expected), run.stderr)
    for index, (command, line, result) in enumerate(zip(commands, answers, expected, strict=True)):
        actual = json.loads(line)
        for key, value in result.items():
            assert actual.get(key) == value, (index, command[:120], command.split()[3:6] if command.startswith("smart-source ") else "", key, str(actual.get(key))[:300], str(value)[:300], actual.get("error"))
    print(json.dumps({"ok": True, "cases": len(commands), "rule_cases": rule_cases, "limit_cases": limit_cases, "database_cases": source_cases, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
