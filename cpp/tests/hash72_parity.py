"""Compare native HASH72 and HashInfo codecs with hashlib and PyCryptodome."""

import argparse
import hashlib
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
    from iopenpod.itunesdb_writer.hash72 import _hash_extract, _hash_generate
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    rng = random.Random(72012026)
    commands, expected = [], []

    def add(command, result):
        commands.append(command)
        expected.append(result)

    def digest(source):
        source = bytearray(source)
        for start, length in ((24, 8), (88, 20), (114, 46)):
            source[start : start + length] = bytes(length)
        return hashlib.sha1(source).digest()

    def run(source):
        uuid, random, iv = rng.randbytes(20), rng.randbytes(12), rng.randbytes(16)
        material = b"HASHv0" + uuid + random + iv
        canonical = bytearray(source)
        canonical[48:50] = b"\x02\x00"
        signature = _hash_generate(digest(canonical), iv, random)
        canonical[114:160] = signature
        assert _hash_extract(signature, digest(canonical)) == (iv, random)
        add(f"hash72-run {source.hex()} {(material + b'opaque tail').hex()}", {"ok": True, "digest": digest(source).hex(), "signature": signature.hex(), "encoded": canonical.hex(), "extracted": material.hex(), "verified": True})
        add(f"hash72-extract {canonical.hex()} {uuid.hex()}", {"ok": True, "extracted": material.hex()})
        for position in (0, 14, 45):
            corrupt = bytearray(canonical)
            corrupt[114 + position] ^= 1
            add(f"hash72-verify {corrupt.hex()} {material.hex()}", {"ok": True, "verified": False})
            add(f"hash72-extract {corrupt.hex()} {uuid.hex()}", {"ok": True, "extracted": None})
        corrupt = bytearray(canonical)
        corrupt[-1] ^= 1
        if len(canonical) > 160:
            add(f"hash72-verify {corrupt.hex()} {material.hex()}", {"ok": True, "verified": False})
            add(f"hash72-extract {corrupt.hex()} {uuid.hex()}", {"ok": True, "extracted": None})
        add(f"hash72-info {(material + b'future bytes').hex()}", {"ok": True, "encoded": (material + b"future bytes").hex()})

    for size in (160, 161, 244, 245, 315, 4096, 65536):
        for _ in range(7):
            data = bytearray(rng.randbytes(size))
            data[:4] = b"mhbd"
            struct.pack_into("<I", data, 4, min(size, 244))
            struct.pack_into("<I", data, 8, size)
            run(data)
    for count in (0, 1, 31, 2048):
        tracks = [TrackInfo(title=f"Titel 🎧 {n}", album="Album", artist="Artist", db_track_id=n + 100, location=f":iPod_Control:Music:F00:T{n}.mp3") for n in range(count)]
        source = write_mhbd(tracks, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789)
        run(source)
    material = b"HASHv0" + bytes(range(20)) + bytes(range(12)) + bytes(range(16))
    for length in range(54):
        add(f"hash72-info {material[:length].hex() or '-'}", {"ok": False})
    add(f"hash72-info {(b'broken' + material[6:]).hex()}", {"ok": False})
    add(f"hash72-info {(material + bytes(65536)).hex()}", {"ok": False})
    data = bytearray(rng.randbytes(244))
    data[:4] = b"mhbd"
    struct.pack_into("<I", data, 4, 244)
    for length in (0, 4, 108, 159):
        add(f"hash72-run {data[:length].hex() or '-'} {material.hex()}", {"ok": False})
    for header in (0, 159, 245):
        struct.pack_into("<I", data, 4, header)
        add(f"hash72-run {data.hex()} {material.hex()}", {"ok": False})
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    result = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert result.returncode == 0, result.stderr
    lines = result.stdout.splitlines()
    assert len(lines) == len(expected), (len(lines), len(expected))
    for index, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            assert actual.get(key) == value, (index, key, str(actual.get(key))[:100], str(value)[:100], actual.get("error"))
    print(json.dumps({"ok": True, "hash72_cases": len(commands), "max_reference_database_tracks": 2048, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
