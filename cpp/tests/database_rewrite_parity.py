"""Compare C++ database drafts to reference-produced databases; no filesystem writes."""

import argparse
import io
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

from record_codec_parity import parts, rebuild

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def datasets(source):
    at = struct.unpack_from("<I", source, 4)[0]
    result = []
    for _ in range(struct.unpack_from("<I", source, 20)[0]):
        header, size, kind = struct.unpack_from("<III", source, at + 4)
        records = []
        if kind in (1, 2, 3, 4, 5, 6, 8, 10):
            list_at = at + header
            list_header, count = struct.unpack_from("<II", source, list_at + 4)
            entry_at = list_at + list_header
            for _ in range(count):
                length = struct.unpack_from("<I", source, entry_at + 8)[0]
                records.append((entry_at, source[entry_at : entry_at + length]))
                entry_at += length
            assert entry_at == at + size
        result.append((at, size, kind, records))
        at += size
    assert at == len(source)
    return result


def reference_rewrite(source, edits):
    output = bytearray(source[: struct.unpack_from("<I", source, 4)[0]])
    for at, size, _, records in datasets(source):
        start = len(output)
        cursor = at
        for offset, raw in records:
            if offset in edits:
                output += source[cursor:offset] + edits[offset]
                cursor = offset + len(raw)
        output += source[cursor : at + size]
        struct.pack_into("<I", output, start + 8, len(output) - start)
    struct.pack_into("<I", output, 8, len(output))
    return bytes(output)


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_writer.hash58 import write_hash58
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhod_writer import write_mhod_string
    from iopenpod.itunesdb_writer.mhsd_writer import write_mhsd
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected, checked = [], [], []

    def add(source, edits, *, limit=None, valid=True):
        name = "database-rewrite-limit" if limit is not None else "database-rewrite"
        command = f"{name} {source.hex()} " + (f"{limit} " if limit is not None else "") + str(len(edits))
        command += "".join(f" {offset} {value.hex() or '-'}" for offset, value in edits)
        commands.append(command)
        if valid:
            result = reference_rewrite(source, dict(edits))
            # The existing parser independently checks the reconstructed stream.
            parse_itunesdb(io.BytesIO(result))
            expected.append({"ok": True, "encoded": result.hex(), "changed": result != source, "source_hashing_scheme": struct.unpack_from("<H", source, 48)[0]})
        else:
            expected.append({"ok": False})

    for platform, count in ((1, 0), (2, 1), (1, 31), (2, 2048)):
        tracks = [TrackInfo(title="B" * 1000 if n == count - 1 and count > 1 else f"Musik 🎧 {n}", artist="Artist", album=f"Album {n % 3}", location=f":iPod_Control:Music:F00:T{n}.mp3", db_track_id=n + 100) for n in range(count)]
        source = bytearray(write_mhbd(tracks, db_id=0xFEDCBA9889ABCDEF, platform=platform, master_playlist_id=123, podcast_master_playlist_id=456, playlists_type2=[PlaylistInfo("Lokale Playlist", [100] if count else [], playlist_id=789)], playlists_type3=[], playlists_type5=[]))
        source += write_mhsd(9, b"opaque dataset retained")
        struct.pack_into("<I", source, 8, len(source))
        struct.pack_into("<I", source, 20, struct.unpack_from("<I", source, 20)[0] + 1)
        write_hash58(source, bytes.fromhex("0011223344556677"))
        source = bytes(source)
        groups = datasets(source)
        records = [item for _, _, _, items in groups for item in items]
        add(source, [])
        add(source, [records[0]])
        playlist = next((items[-1] for _, _, kind, items in groups if kind == 2 and items), None)
        edits = []
        if playlist:
            offset, raw = playlist
            _, metadata, _, _ = parts(raw)
            metadata[0] = write_mhod_string(1, "Playlist bearbeitet 🎧")
            edits.append((offset, rebuild(raw, metadata)))
        track_rows = next(items for _, _, kind, items in groups if kind == 1)
        if track_rows:
            offset, raw = track_rows[0]
            _, metadata, _, _ = parts(raw)
            metadata[0] = write_mhod_string(1, "C" * 1000)
            edits.append((offset, rebuild(raw, metadata)))
            if len(track_rows) > 1:
                offset, raw = track_rows[-1]
                _, metadata, _, _ = parts(raw)
                metadata[0] = write_mhod_string(1, "A")
                edits.append((offset, rebuild(raw, metadata)))
        add(source, list(reversed(edits)))
        result = reference_rewrite(source, dict(edits))
        add(source, edits, limit=max(len(source), len(result)))
        add(source, [], limit=len(source) - 1, valid=False)
        offset, raw = records[0]
        for target in (0, offset + 1, groups[-1][0], groups[-1][0] + 16, len(source) + 100):
            add(source, [(target, raw)], valid=False)
        add(source, [(offset, raw), (offset, raw)], valid=False)
        add(source, [(offset, b"")], valid=False)
        add(source, [(offset, b"bad!" + raw[4:])], valid=False)
        add(source, [(offset, raw[:-1])], valid=False)
        malformed = bytearray(raw)
        struct.pack_into("<I", malformed, 12, 0xFFFFFFFF)
        add(source, [(offset, malformed)], valid=False)
        if track_rows:
            offset, raw = track_rows[0]
            _, metadata, _, _ = parts(raw)
            metadata.append(write_mhod_string(8, "Additional text"))
            add(source, [(offset, rebuild(raw, metadata))], limit=len(source), valid=False)
        checked.append({"platform": platform, "tracks": count})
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
    print(json.dumps({"ok": True, "rewrite_cases": len(expected), "reference_databases": checked, "device_writes": False, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
