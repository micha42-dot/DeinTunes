"""Compare C++ HASH58 with the retained Python implementation; no device writes."""

import argparse
import json
import os
import random
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.itunesdb_writer.hash58 import compute_hash58, write_hash58
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    rng = random.Random(582026)
    commands, expected = [], []

    def add(command, result):
        commands.append(command)
        expected.append(result)

    def signed_case(database, firewire):
        source = bytes(database)
        signed = bytearray(source)
        write_hash58(signed, firewire)
        add(f"hash58-sign {firewire.hex()} {source.hex()}", {"ok": True, "encoded": signed.hex(), "verified": True})
        add(f"hash58-verify {firewire.hex()} {signed.hex()}", {"ok": True, "verified": True})
        for offset, valid in ((24, True), (50, True), (80, False), (88, False), (len(signed) - 1, False), (48, False)):
            changed = bytearray(signed)
            changed[offset] ^= 1
            add(f"hash58-verify {firewire.hex()} {changed.hex()}", {"ok": True, "verified": valid})
        wrong = bytes([firewire[0] ^ 0x55]) + firewire[1:]
        other = bytearray(source)
        write_hash58(other, wrong)
        # The historical LCM-derived key is not injective: e.g. either byte
        # paired with zero derives the same value. Compare the actual reference.
        add(f"hash58-verify {wrong.hex()} {signed.hex()}", {"ok": True, "verified": other[88:108] == signed[88:108]})

    for size in (*range(130), 255, 256, 511, 512, 513, 4096, 1048576):
        data = rng.randbytes(size)
        firewire = rng.randbytes(8)
        add(f"hash58 {firewire.hex()} {data.hex() or '-'}", {"ok": True, "signature": compute_hash58(firewire, data).hex()})
    for firewire in (bytes(8), bytes([255]) * 8, bytes(range(8)), rng.randbytes(20)):
        for size in (108, 109, 119, 120, 127, 128, 129, 1024):
            data = bytearray(rng.randbytes(size))
            data[:4] = b"mhbd"
            signed_case(data, firewire)
    # Vary both bytes of every key pair; catches table indexing and zero LCM.
    for byte in range(256):
        firewire = bytes((byte, (byte * 7) & 255, 0, byte, byte, 255, 17, byte))
        data = rng.randbytes(100)
        add(f"hash58 {firewire.hex()} {data.hex()}", {"ok": True, "signature": compute_hash58(firewire, data).hex()})
    for platform, count in ((1, 0), (2, 31), (2, 2048)):
        data = write_mhbd([TrackInfo(title=f"Musik 🎧 {i}", location=f":iPod_Control:Music:F00:{i}.mp3", db_track_id=i + 100) for i in range(count)], db_id=0xFEDCBA9889ABCDEF, platform=platform, master_playlist_id=123, podcast_master_playlist_id=456)
        signed_case(data, rng.randbytes(8))
    valid = bytearray(108)
    valid[:4] = b"mhbd"
    for size in range(108):
        add(f"hash58-sign 0011223344556677 {valid[:size].hex() or '-'}", {"ok": False})
    for size in range(8):
        add(f"hash58-sign {bytes(size).hex() or '-'} {valid.hex()}", {"ok": False})
    valid[:4] = b"oops"
    add(f"hash58-sign 0011223344556677 {valid.hex()}", {"ok": False})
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
            assert actual.get(key) == value, (command[:100], key, str(actual.get(key))[:100], str(value)[:100])
    print(json.dumps({"ok": True, "hash58_reference_cases": len(expected), "largest_database_tracks": 2048, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
