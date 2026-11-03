"""Compare C++ text/URL/chapter metadata with real Python format readers and writers."""

import argparse
import json
import os
import random
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.itunesdb_parser.mhod_parser import _parse_chapter_data
    from iopenpod.itunesdb_shared.mhod_defs import STRING_MHOD_TYPES
    from iopenpod.itunesdb_writer.mhod_writer import (
        build_chapter_blob,
        write_mhod_chapter_data,
        write_mhod_podcast_url,
        write_mhod_string,
    )

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []

    def add(command, result):
        commands.append(command)
        expected.append(result)

    texts = [b"", b"A", "Grüße 🎧 漢字 e\u0301\x00Ende".encode(), b"line\n\r\ttext", b"\x00", b"\xff\xc0\xe0\x80\xed\xa0\x80", b"\xf0\x9f", b"\xe2\x82", b"a" * 4097, b"a" * 8193, ("é" * 2047 + "🎧").encode(), ("é" * 4095 + "🎧").encode(), ("🎧" * 4097).encode()]
    for kind in sorted(STRING_MHOD_TYPES):
        for index, text in enumerate(texts):
            unknown_32, unknown_36 = (0xFFFFFFFF, 1234) if index % 2 else (1, 0)
            data = bytearray(write_mhod_string(kind, text, unknown_32, unknown_36))
            if data:
                struct.pack_into("<II", data, 16, 0xDEADBEEF, 0xAABBCCDD)
            add(f"mhod-text {kind} {text.hex() or '-'} 3735928559 2864434397 {unknown_32} {unknown_36}", {"ok": True, "encoded": data.hex()})
    for kind in (15, 16):
        for text in texts + [("a" * 4095 + "🎧").encode(), ("a" * 4094 + "é").encode(), ("a" * 4094 + "€").encode()]:
            data = bytearray(write_mhod_podcast_url(kind, text))
            if data:
                struct.pack_into("<II", data, 16, 3, 7)
            add(f"mhod-url {kind} {text.hex() or '-'} 3 7 0 0", {"ok": True, "encoded": data.hex()})
    for command, kind in (("mhod-text", 17), ("mhod-text", 32), ("mhod-text", 50), ("mhod-url", 1)):
        add(f"{command} {kind} 61 0 0 0 0", {"ok": False})
        add(f"{command} {kind} - 0 0 0 0", {"ok": True, "encoded": ""})
    text_count = len(commands)

    def chapter_result(data, chapters=None, preamble=(0, 0, 0)):
        result = {"ok": True, "encoded": data.hex()}
        if data:
            header = struct.unpack_from("<I", data, 4)[0]
            parsed = _parse_chapter_data(data, header, len(data) - header)
            result["document"] = {"preamble": [parsed[key] for key in ("unk024", "unk028", "unk032")], "chapters": parsed["chapters"]}
            result["blob"] = build_chapter_blob(chapters, *preamble).hex() if chapters is not None else data[header:].hex()
        return result

    cases = [[], [{"startpos": 0, "title": ""}], [{"startpos": 0, "title": "Anfang 🎧"}, {"startpos": 120000, "title": "Grüße & 漢字"}, {"startpos": 0xFFFFFFFF, "title": "Ende\x00"}], [{"startpos": n * 1000, "title": f"Kapitel {n}"} for n in range(500)]]
    for title in ("a" * 65535, "a" * 65534 + "🎧", "a" * 65536, "🎧" * 32768):
        cases.append([{"startpos": 123, "title": title}])
    rng = random.Random(172026)
    for _ in range(20):
        cases.append([{"startpos": rng.randrange(0xFFFFFFFF), "title": "".join(rng.choice("abc äößé漢字🎧\x00\n") for _ in range(rng.randrange(30)))} for _ in range(rng.randrange(1, 12))])
    for index, chapters in enumerate(cases):
        preamble = (0, 0xFFFFFFFF, 123) if index % 2 else (0, 0, 0)
        data = write_mhod_chapter_data(chapters, *preamble)
        command = f"chapters-new {preamble[0]} {preamble[1]} {preamble[2]} {len(chapters)}" + "".join(f" {chapter['startpos']} {chapter['title'].encode().hex() or '-'}" for chapter in chapters)
        add(command, chapter_result(data, chapters, preamble))
        if data:
            add(f"chapters {data.hex()}", chapter_result(data))
    chapters = [{"startpos": 0, "title": "Erstes Kapitel"}, {"startpos": 12345, "title": "Zweites Kapitel"}]
    source = write_mhod_chapter_data(chapters, 1, 2, 3)
    for title in ("", "Bearbeitet 🎧", "a" * 65534 + "🎧"):
        edited = [dict(item) for item in chapters]
        edited[0] = {"startpos": 987654, "title": title}
        add(f"chapters-edit {source.hex()} 0 987654 {title.encode().hex() or '-'}", chapter_result(write_mhod_chapter_data(edited, 1, 2, 3)))

    # Unknown MHOD headers, atom fields, opaque atoms and trailing bytes survive.
    extended = bytearray(source[:24] + b"extended" + source[24:] + b"mhod trailer")
    struct.pack_into("<II", extended, 4, 32, len(extended))
    struct.pack_into("<II", extended, 16, 0xDEADBEEF, 0xFFFFFFFF)
    add(f"chapters {extended.hex()}", {"ok": True, "encoded": extended.hex()})
    changed = bytearray(source)
    changed[24 + 12 + 16 : 24 + 12 + 20] = b"\x01\x02\x03\x04"
    chap_at = 24 + 12 + 20
    changed[chap_at + 16 : chap_at + 20] = b"\xaa\xbb\xcc\xdd"
    # Corrupt a UTF-16 title without changing declared ranges; preserve its bytes.
    name_at = chap_at + 20
    changed[name_at + 22 : name_at + 24] = b"\xd8\x00"
    add(f"chapters {changed.hex()}", {"ok": True, "encoded": changed.hex()})
    for tag in (b"zzzz", b"\xa9ab\x00"):
        opaque = struct.pack(">I4s", 15, tag) + b"unknown"
        changed = bytearray(source[:chap_at] + opaque + source[chap_at:])
        struct.pack_into("<I", changed, 8, len(changed))
        struct.pack_into(">I", changed, 36, len(changed) - 36)
        struct.pack_into(">I", changed, 48, 4)
        add(f"chapters {changed.hex()}", {"ok": True, "encoded": changed.hex()})
    # A tail belonging to the name atom must not be consumed as part of its text.
    first_chap_size = struct.unpack_from(">I", source, chap_at)[0]
    first_name_size = struct.unpack_from(">I", source, name_at)[0]
    end = name_at + first_name_size
    changed = bytearray(source[:end] + b"name trailer" + source[end:])
    struct.pack_into("<I", changed, 8, len(changed))
    for at in (36, chap_at, name_at):
        struct.pack_into(">I", changed, at, struct.unpack_from(">I", source, at)[0] + 12)
    add(f"chapters {changed.hex()}", {"ok": True, "encoded": changed.hex()})
    # A chapter's name may not extend into its following sibling even if the
    # complete file has enough bytes. The reference's permissive parser did so.
    for at, value in ((36, 19), (48, 0xFFFFFFFF), (chap_at, 19), (chap_at + 12, 0xFFFFFFFF), (name_at, first_chap_size + 10), (name_at + 20, 0xFFFFFFFF)):
        changed = bytearray(source)
        struct.pack_into(">I", changed, at, value)
        add(f"chapters {changed.hex()}", {"ok": False})
    for size in range(len(source)):
        changed = bytearray(source[:size])
        if size >= 12:
            struct.pack_into("<I", changed, 8, size)
        add(f"chapters {changed.hex() or '-'}", {"ok": False})
    add("chapters-new 0 0 0 501" + " 0 -" * 501, {"ok": False})
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=120)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.splitlines()
    assert len(lines) == len(expected), (len(lines), len(expected), run.stderr)
    for command, line, result in zip(commands, lines, expected, strict=True):
        actual = json.loads(line)
        for key, value in result.items():
            assert actual.get(key) == value, (command[:100], key, str(actual.get(key))[:150], str(value)[:150])
    print(json.dumps({"ok": True, "text_url_reference_cases": text_count, "chapter_reference_cases": len(commands) - text_count, "opaque_data_preserved": True, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
