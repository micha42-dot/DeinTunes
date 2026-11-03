"""Batch-compare the real C++ clock and SPL codecs to the retained Python implementation."""

import argparse
import io
import json
import os
import struct
import subprocess
import sys
import tempfile
from datetime import UTC, datetime, timedelta
from importlib import resources
from pathlib import Path
from zoneinfo import ZoneInfo, reset_tzpath

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))
sys.path.insert(0, str(ROOT / "scripts"))


def main():
    # All reference contexts use the pinned package, independent of host tzdb.
    reset_tzpath(())
    ZoneInfo.clear_cache()
    from generate_cpp_timezones import END, START, explicit_transitions, tzif_tables
    from iopenpod.itunesdb_parser.mhod_parser import _parse_mhod50, _parse_mhod51
    from iopenpod.itunesdb_shared.device_time import (
        _CITY_TIMEZONE_NAMES,
        _ZONE_ALIASES,
        DeviceTimeContext,
        read_device_time_context,
    )
    from iopenpod.itunesdb_shared.mhod_defs import SPL_FIELD_TYPE_MAP, write_mhod_header
    from iopenpod.itunesdb_writer.mhod_spl_writer import (
        RuleGroup,
        SmartPlaylistPrefs,
        SmartPlaylistRule,
        SmartPlaylistRules,
        write_mhod50,
        write_mhod51,
    )

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []

    def add(command, value):
        commands.append(command)
        expected.append(value)

    package = resources.files("tzdata.zoneinfo")
    names = sorted({_ZONE_ALIASES.get(name, name) for name in _CITY_TIMEZONE_NAMES.values()} | {"UTC"})
    epoch = datetime(1970, 1, 1, tzinfo=UTC)

    def offset_for(context, at):
        # Windows' fromtimestamp rejects some pre-1970 values. Aware datetime
        # arithmetic exercises the same ZoneInfo rules without that OS limit.
        return int((epoch + timedelta(seconds=at)).astimezone(context.timezone).utcoffset().total_seconds())

    def utc_case(name, context, at):
        try:
            mac = context.unix_to_mac(at)
            result = {"ok": True, "offset": offset_for(context, at), "mac": mac, "unix": str(context.mac_to_unix(mac))}
        except (ValueError, OverflowError):
            result = {"ok": False}
        add(f"time-utc {name} {at}", result)

    def local_case(name, context, mac):
        if 0 <= mac <= 0xFFFFFFFF:
            add(f"time-local {name} {mac}", {"ok": True, "unix": str(context.mac_to_unix(mac))})

    time_count = 0
    for name in names:
        raw = package.joinpath(*name.split("/")).read_bytes()
        context = DeviceTimeContext(ZoneInfo.from_file(io.BytesIO(raw), key=name), name, "device_preferences")
        for at in explicit_transitions(raw):
            if START + 86400 < at < END - 86400:
                for delta in (-1, 0, 1):
                    utc_case(name, context, at + delta)
                before, after = offset_for(context, at - 1), offset_for(context, at)
                for wall in (at + before - 1, at + before, at + after - 1, at + after, at + (before + after) // 2):
                    local_case(name, context, wall + 2082844800)
                # Exercise local-only TZif/POSIX boundary changes, including
                # strict-after behavior even when the UTC offset is unchanged.
                for offset in set(tzif_tables(raw)[1]):
                    for delta in (-1, 0, 1):
                        local_case(name, context, at + offset + delta + 2082844800)
        # Includes future POSIX-tail transitions beyond the TZif explicit table.
        for year in (1970, 2000, 2026, 2038, 2039, 2040):
            for month in range(1, 13):
                for day in (1, 15):
                    utc_case(name, context, int((datetime(year, month, day, 12, tzinfo=UTC) - epoch).total_seconds()))
        for mac in (0, 1, 2082844800, 0xFFFFFFFF):
            local_case(name, context, mac)
    for offset in (0, 3600, 19800, 20700, -12600, 86399, -86399):
        context = DeviceTimeContext.fixed_offset(offset)
        for at in (-1, 0, 1, 1700000000, 0xFFFFFFFF - 2082844800 - offset, 0xFFFFFFFF - 2082844800 - offset + 1):
            utc_case(f"@{offset}", context, at)
        for mac in (0, 1, 2082844800, 0xFFFFFFFF):
            local_case(f"@{offset}", context, mac)
    for zone in ("@86400", "@-86400", "No/Such_Zone"):
        add(f"time-utc {zone} 1700000000", {"ok": False})
    add("time-utc UTC 9223372036854775807", {"ok": False})
    with tempfile.TemporaryDirectory(prefix="cpp-device-time-") as directory:
        device = Path(directory) / "iPod_Control/Device"
        device.mkdir(parents=True)
        cases = [(b"", None), (b"", 3600)]
        for raw in range(49):
            data = bytearray(2892)
            struct.pack_into("<h", data, 0xB10, raw)
            cases.append((data, None))
        for raw in (-32768, 0, 480, 481, 960, 32767):
            data = bytearray(2924)
            struct.pack_into("<h", data, 0xB22, raw)
            cases.append((data, None))
        for city in list(_CITY_TIMEZONE_NAMES) + [65535]:
            data = bytearray(2952)
            struct.pack_into("<H", data, 0xB70, city)
            cases.append((data, 3600))
        for data, fallback in cases:
            (device / "Preferences").write_bytes(data)
            try:
                context = read_device_time_context(Path(directory), database_offset=fallback)
                result = {"ok": True, "name": context.name, "source": {"utc": 0, "database_header": 1, "device_preferences": 2}[context.source], "offset": context.offset_at_unix(1700000000)}
            except (ValueError, OverflowError):
                result = {"ok": False}
            add(f"time-preferences {bytes(data).hex() or '-'} {fallback if fallback is not None else '-'} 1700000000", result)
    time_count = len(commands)

    def rules_expected(rules):
        result = {"version_word": rules["unk004"], "conjunction": rules["conjunction"], "rules": []}
        for rule in rules["rules"]:
            item = {"field": rule["field_id"], "action": rule["action_id"], "marker": rule.get("group_marker", 0)}
            if "group" in rule:
                item["group"] = rules_expected(rule["group"])
            elif "string_value" in rule:
                item["text"] = rule["string_value"]
            elif "from_value" in rule:
                for key in ("from_value", "from_date", "from_units", "to_value", "to_date", "to_units"):
                    item[key] = str(rule[key])
                item["opaque"] = [rule[key] for key in ("unk052", "unk056", "unk060", "unk064", "unk068")]
            else:
                item["raw"] = rule["raw_data"].hex()
            result["rules"].append(item)
        return result

    smart_count = 0
    for limit_type in range(1, 6):
        for reverse in (0, 0x80000000):
            for flags in range(8):
                value = SmartPlaylistPrefs(live_update=bool(flags & 1), check_rules=bool(flags & 2), check_limits=bool(flags & 4), limit_type=limit_type, limit_sort=0x14 | reverse, limit_value=0xFFFFFFFF, match_checked_only=bool(flags & 1))
                blob = write_mhod50(value)
                parsed = _parse_mhod50(blob, 24, len(blob) - 24)
                add(f"prefs {blob.hex()}", dict(ok=True, encoded=blob.hex(), **parsed))
    value = bytearray(write_mhod50(SmartPlaylistPrefs()))
    value[16:24] = bytes(range(8))
    value[29:32] = b"\xff\x00\xaa"
    value[-12:] = bytes(range(12))
    for size in (12, 13, 14, 72):
        blob = bytearray(value[: 24 + size])
        struct.pack_into("<I", blob, 8, len(blob))
        parsed = _parse_mhod50(blob, 24, size)
        parsed.setdefault("match_checked_only", None)
        parsed.setdefault("reverse_sort", None)
        add(f"prefs {blob.hex()}", dict(ok=True, encoded=blob.hex(), **parsed))
        changed = bytearray(blob)
        struct.pack_into("<I", changed, 32, 1234)
        add(f"prefs-limit {blob.hex()} 1234", dict(ok=True, encoded=changed.hex(), limit_value=1234))

    rule_sets = [
        SmartPlaylistRules(),
        SmartPlaylistRules(
            "OR",
            [
                SmartPlaylistRule(2, 0x01000002, string_value="Grüße 🎧\x00漢字"),
                SmartPlaylistRule(0x16, 0x10, from_value=2**64 - 1, from_date=-(2**63), from_units=86400, to_value=123, to_date=-(2**63) + 1, to_units=3, unk052=123, unk068=0xFFFFFFFF),
                RuleGroup(SmartPlaylistRules("AND", [SmartPlaylistRule(4, 0x03000001, string_value="Ärzte"), RuleGroup(SmartPlaylistRules("OR", [SmartPlaylistRule(7, 0x40, from_value=2000, to_value=2040)]))]), header_bytes=bytes(range(40))),
            ],
            unk004=0xDEADBEEF,
        ),
    ]
    for field_id, kind in SPL_FIELD_TYPE_MAP.items():
        rule_sets.append(SmartPlaylistRules(rules=[SmartPlaylistRule(field_id, 0x01000001, string_value="é🎧") if kind == 1 else SmartPlaylistRule(field_id, 1, from_value=12345, from_date=-3, from_units=86400)]))
    for rules in rule_sets:
        blob = write_mhod51(rules)
        add(f"rules {blob.hex()}", {"ok": True, "encoded": blob.hex(), "document": rules_expected(_parse_mhod51(blob, 24, len(blob) - 24))})
    for text in ("", "Musik 🎧\x00漢字", "é" * 2047 + "😀"):
        original = SmartPlaylistRules(rules=[SmartPlaylistRule(2, 0x01000002, string_value="Before")])
        blob = write_mhod51(original)
        original.rules[0].string_value = text
        result = write_mhod51(original)
        add(f"rule-text {blob.hex()} {text.encode().hex() or '-'}", {"ok": True, "encoded": result.hex()})
    for field_id, action in ((0x16, 1), (0x10, 0x200), (0x17, 0x02000200)):
        for from_value, from_date, units in ((7, 0, 86400), (7 * 86400, 0, 86400), (0, 5, 1), (2**63, 0, 0), (0, -(2**63), 1)):
            original = SmartPlaylistRules(rules=[SmartPlaylistRule(field_id, action)])
            blob = write_mhod51(original)
            original.rules[0].from_value = from_value
            original.rules[0].from_date = from_date
            original.rules[0].from_units = units
            original.rules[0].to_value = 55
            original.rules[0].to_date = 4
            original.rules[0].to_units = 3
            result = write_mhod51(original)
            add(f"rule-number {blob.hex()} {from_value} {from_date} {units} 55 4 3", {"ok": True, "encoded": result.hex()})

    # Preserve unknown bytes in headers, trailers and opaque short numeric data.
    blob = bytearray(write_mhod51(SmartPlaylistRules(rules=[SmartPlaylistRule(0x16, 1)])))
    blob[16:24] = bytes(range(8))
    blob[40:160] = bytes(range(120))
    blob[24 + 136 + 12 : 24 + 136 + 52] = bytes(range(40))
    blob += b"unknown trailer"
    struct.pack_into("<I", blob, 8, len(blob))
    add(f"rules {blob.hex()}", {"ok": True, "encoded": blob.hex()})
    for payload in (b"", b"\x00\xff\x01", bytes(range(67))):
        raw_rule = bytearray(56)
        struct.pack_into(">III", raw_rule, 0, 0x16, 1, 0)
        struct.pack_into(">I", raw_rule, 52, len(payload))
        body = bytearray(136)
        body[:4] = b"SLst"
        struct.pack_into(">III", body, 4, 0x10001, 1, 0)
        blob = write_mhod_header(51, 24 + len(body) + len(raw_rule) + len(payload)) + body + raw_rule + payload
        add(f"rules {blob.hex()}", {"ok": True, "encoded": blob.hex()})
    canonical = write_mhod51(SmartPlaylistRules(rules=[SmartPlaylistRule(0x16, 1)]))
    for size in range(24, len(canonical)):
        broken = bytearray(canonical[:size])
        struct.pack_into("<I", broken, 8, size)
        add(f"rules {broken.hex()}", {"ok": False})
    for size in range(24, 36):
        broken = bytearray(write_mhod50(SmartPlaylistPrefs())[:size])
        struct.pack_into("<I", broken, 8, size)
        add(f"prefs {broken.hex()}", {"ok": False})
    smart_count = len(commands) - time_count

    child_env = dict(os.environ)
    child_env.pop("PYTHONPATH", None)
    if os.name == "nt":
        child_env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=child_env, timeout=120)
    assert run.returncode == 0, run.stderr
    answers = run.stdout.splitlines()
    assert len(answers) == len(expected), (len(answers), len(expected), run.stderr)
    for command, line, result in zip(commands, answers, expected, strict=True):
        actual = json.loads(line)
        for key, value in result.items():
            assert actual.get(key) == value, (command[:180], key, actual.get(key), value)
    print(json.dumps({"ok": True, "time_reference_cases": time_count, "timezones": len(names), "smart_reference_cases": smart_count, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
