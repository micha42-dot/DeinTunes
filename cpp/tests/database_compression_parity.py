"""Compare native CDB streams with Python's independent zlib decoder and real databases."""

import argparse
import io
import json
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_shared.device_time import DeviceTimeContext
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []

    def add(command, result):
        commands.append(command)
        expected.append(result)

    def packed(raw, payload):
        result = bytearray(raw[: struct.unpack_from("<I", raw, 4)[0]]) + payload
        struct.pack_into("<I", result, 8, len(result))
        struct.pack_into("<I", result, 12, 2)
        struct.pack_into("<H", result, 168, 1)
        return bytes(result)

    for count in (0, 1, 31, 2048):
        tracks = [TrackInfo(title=f"Musik 🎧 {n}", album="Album", artist="Artist", db_track_id=n + 100, location=f":iPod_Control:Music:F00:T{n}.mp3") for n in range(count)]
        source = write_mhbd(tracks, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789)
        head = struct.unpack_from("<I", source, 4)[0]
        for level in range(10):
            compressed = packed(source, zlib.compress(source[head:], level))
            parse_itunesdb(io.BytesIO(compressed), time_context=DeviceTimeContext.utc())
            add(f"cdb-decode {compressed.hex()} 536870912", {"ok": True, "encoded": source.hex(), "compressed": True})
            add(f"cdb-encode {source.hex()} {level} 536870912", {"ok": True, "uncompressed": source})
        add(f"cdb-decode {source.hex()} 536870912", {"ok": True, "encoded": source.hex(), "compressed": False})
        compressed = packed(source, zlib.compress(source[head:], 1))
        for length in (0, 4, head - 1, head, len(compressed) - 1):
            raw = bytearray(compressed[:length])
            if len(raw) >= 12:
                struct.pack_into("<I", raw, 8, len(raw))
            add(f"cdb-decode {raw.hex() or '-'} 536870912", {"ok": False})
        corrupt = bytearray(compressed)
        corrupt[-1] ^= 1
        add(f"cdb-decode {corrupt.hex()} 536870912", {"ok": False})
        add(f"cdb-decode {packed(source, compressed[head:] + b'trailing').hex()} 536870912", {"ok": False})
        add(f"cdb-decode {packed(source, zlib.compress(source[head:], 1) + zlib.compress(b'other')).hex()} 536870912", {"ok": False})
        if len(source) > len(compressed):
            add(f"cdb-decode {compressed.hex()} {len(source) - 1}", {"ok": False})
        add(f"cdb-encode {source.hex()} 10 536870912", {"ok": False})
        add(f"cdb-encode {source.hex()} 0 {len(source)}", {"ok": False})
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    lines = run.stdout.splitlines()
    assert len(lines) == len(expected)
    for index, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            if key == "uncompressed" and actual.get("ok"):
                raw = bytes.fromhex(actual["encoded"])
                head = struct.unpack_from("<I", raw, 4)[0]
                assert struct.unpack_from("<I", raw, 8)[0] == len(raw)
                assert struct.unpack_from("<I", raw, 12)[0] == 2 and struct.unpack_from("<H", raw, 168)[0] == 1
                decoder = zlib.decompressobj()
                assert decoder.decompress(raw[head:]) == value[head:] and decoder.eof and not decoder.unused_data
                normalized = bytearray(raw[:head]) + decoder.flush()
                struct.pack_into("<I", normalized, 8, len(value))
                struct.pack_into("<I", normalized, 12, 1)
                struct.pack_into("<H", normalized, 168, 0)
                assert normalized[:head] == value[:head]
                parse_itunesdb(io.BytesIO(raw), time_context=DeviceTimeContext.utc())
            else:
                assert actual.get(key) == value, (index, key, str(actual.get(key))[:100], str(value)[:100], actual.get("error"))
    print(json.dumps({"ok": True, "cdb_cases": len(commands), "max_reference_database_tracks": 2048, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
