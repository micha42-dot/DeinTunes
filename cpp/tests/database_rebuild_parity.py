"""Compare native list composition with Python-produced records and independent assembly."""

import argparse
import io
import json
import os
import random
import struct
import subprocess
import sys
from pathlib import Path

from database_rewrite_parity import datasets

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def reference_rebuild(source, edits):
    changes = dict(edits)
    output = bytearray(source[:struct.unpack_from("<I", source, 4)[0]])
    deltas = []
    for at, size, kind, records in datasets(source):
        if at not in changes:
            output += source[at:at + size]
            continue
        source_rows = dict(records)
        header = struct.unpack_from("<I", source, at + 4)[0]
        list_header = struct.unpack_from("<I", source, at + header + 4)[0]
        child = bytearray(source[at:at + header + list_header])
        entries = changes[at]
        retained = {entry for entry in entries if isinstance(entry, int)}
        for entry in entries:
            child += source_rows[entry] if isinstance(entry, int) else entry
        struct.pack_into("<I", child, 8, len(child))
        struct.pack_into("<I", child, header + 8, len(entries))
        output += child
        deltas.append({"offset": at, "type": kind, "before": len(records), "after": len(entries),
                       "inserted": sum(not isinstance(entry, int) for entry in entries),
                       "removed": [offset for offset, _ in records if offset not in retained]})
    struct.pack_into("<I", output, 8, len(output))
    return bytes(output), deltas


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_writer.hash58 import write_hash58
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo, write_mhit
    from iopenpod.itunesdb_writer.mhsd_writer import write_mhsd
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo, write_playlist

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    args = parser.parse_args()
    commands, expected = [], []
    rng = random.Random(20261102)

    def add(source, edits, limit=512 * 1024 * 1024, valid=True):
        command = f"database-rebuild {source.hex()} {limit} {len(edits)}"
        for offset, records in edits:
            command += f" {offset} {len(records)}"
            command += "".join(f" s {record}" if isinstance(record, int) else f" b {record.hex() or '-'}" for record in records)
        commands.append(command)
        if valid:
            result, deltas = reference_rebuild(source, edits)
            # The retained parser independently checks every constructed stream.
            parse_itunesdb(io.BytesIO(result))
            expected.append({"ok": True, "encoded": result.hex(), "changed": result != source, "lists": deltas})
        else:
            expected.append({"ok": False})

    for platform in (1, 2):
        for count in (0, 1, 13, 513):
            tracks = [TrackInfo(title=f"Musik 日本語 🎧 {i}", artist="Straße", album=f"Album {i % 3}", location=f":iPod_Control:Music:F00:T{i}.mp3", db_track_id=1000 + i) for i in range(count)]
            source = bytearray(write_mhbd(tracks, db_id=0xFEDCBA9889ABCDEF, platform=platform,
                master_playlist_id=123, podcast_master_playlist_id=456,
                playlists_type2=[PlaylistInfo("Type 2", [], playlist_id=789)],
                playlists_type3=[PlaylistInfo("Distinct type 3", [], playlist_id=790)],
                playlists_type5=[PlaylistInfo("Distinct type 5", [], playlist_id=791)]))
            source += write_mhsd(9, b"opaque preserved payload")
            struct.pack_into("<I", source, 8, len(source))
            struct.pack_into("<I", source, 20, struct.unpack_from("<I", source, 20)[0] + 1)
            write_hash58(source, bytes.fromhex("0011223344556677"))
            source = bytes(source)
            groups = datasets(source)
            at, _, _, source_records = next(group for group in groups if group[2] == 1)
            refs = [offset for offset, _ in source_records]
            new_track = write_mhit(TrackInfo(title="Neu 🎧", artist="New artist", location=":iPod_Control:Music:F01:NEW.mp3", db_track_id=50000), 50000, db_version=79)
            new_playlist = write_playlist(PlaylistInfo("Neue Playlist 🎧", [], playlist_id=50001))
            add(source, [])
            add(source, [(at, refs)])
            add(source, [(at, [raw for _, raw in source_records])])
            add(source, [(at, [*reversed(refs), new_track])])
            add(source, [(at, [new_track, *refs])])
            add(source, [(at, refs[1:])])
            add(source, [(at, [])])
            changed, _ = reference_rebuild(source, [(at, [])])
            add(source, [(at, [])], len(changed))
            add(source, [(at, [])], len(changed) - 1, False)
            edits = [(at, refs[::2] + [new_track])]
            for dataset_at, _, kind, rows in groups:
                if kind in (2, 3, 5):
                    update = (dataset_at, [*[offset for offset, _ in rows], new_playlist])
                    add(source, [update])
                    edits.append(update)
                elif kind in (6, 10):
                    add(source, [(dataset_at, [new_track])])
                elif kind in (4, 8) and rows:
                    add(source, [(dataset_at, [offset for offset, _ in reversed(rows)])])
                    add(source, [(dataset_at, [raw for _, raw in rows])])
            add(source, list(reversed(edits)))
            candidate, _ = reference_rebuild(source, [(at, [new_track])])
            add(source, [(at, [new_track])], len(source), len(candidate) <= len(source))
            add(source, [(0, [])], valid=False)
            add(source, [(at + 1, [])], valid=False)
            add(source, [(at, []), (at, [])], valid=False)
            add(source, [(groups[-1][0], [])], valid=False)
            add(source, [(at, [new_playlist])], valid=False)
            add(source, [(at, [b""])], valid=False)
            add(source, [(at, [new_track[:-1]])], valid=False)
            add(source, [(at, [new_track + b"\0"])], valid=False)
            add(source, [(at, [groups[-1][0]])], valid=False)
            foreign = next(rows[0][0] for _, _, kind, rows in groups if kind == 2 and rows)
            add(source, [(at, [foreign])], valid=False)
            if refs:
                add(source, [(at, [refs[0], refs[0]])], valid=False)
                add(source, [(at, [refs[0] + 1])], valid=False)
            malformed = bytearray(source)
            struct.pack_into("<I", malformed, 20, 0xFFFFFFFF)
            add(bytes(malformed), [], valid=False)
            if count == 13:
                for _ in range(50):
                    selected = rng.sample(refs, rng.randrange(len(refs) + 1))
                    if rng.choice((False, True)):
                        selected.insert(rng.randrange(len(selected) + 1), new_track)
                    add(source, [(at, selected)])

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
    process = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n",
        capture_output=True, text=True, encoding="utf-8", env=env, timeout=120, check=False)
    assert process.returncode == 0, process.stderr
    lines = process.stdout.splitlines()
    assert len(lines) == len(expected), (len(lines), len(expected), process.stderr)
    for i, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            assert actual.get(key) == value, (i, key, str(actual.get(key))[:160], str(value)[:160])
    print(json.dumps({"ok": True, "rebuild_cases": len(expected), "source_platforms": [1, 2], "device_writes": False}))


if __name__ == "__main__":
    main()
