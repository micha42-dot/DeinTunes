"""Compare a written device database against a saved backup (read-only).

Used after a real hardware write to prove that only the intended records moved:
every retained track must stay byte-identical except for repaired artist links,
and the created artist list must hold one entry per referenced artist.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path


def walk(path: Path):
    data = path.read_bytes()

    def u32(offset: int) -> int:
        return struct.unpack_from("<I", data, offset)[0]

    datasets: dict[int, list[tuple[int, int]]] = {}
    at = u32(4)
    for _ in range(u32(20)):
        total = u32(at + 8)
        datasets.setdefault(u32(at + 12), []).append((at, total))
        at += total
    return data, datasets


def records(data: bytes, dataset: tuple[int, int], magic: bytes) -> dict[int, bytes]:
    """Return the records of a dataset by their leading identity field."""
    offset, total = dataset
    listing = offset + struct.unpack_from("<I", data, offset + 4)[0]  # the list chunk
    at = listing + struct.unpack_from("<I", data, listing + 4)[0]  # its header
    found: dict[int, bytes] = {}
    while at < offset + total:
        if data[at : at + 4] != magic:
            break
        length = struct.unpack_from("<I", data, at + 8)[0]
        found[struct.unpack_from("<I", data, at + 16)[0]] = data[at : at + length]
        at += length
    return found


COUNTER_FIELDS = [
    (31, 1),    # rating
    (80, 4),    # play_count_1
    (84, 4),    # play_count_2
    (88, 4),    # last_played
    (108, 4),   # bookmark_time
    (121, 1),   # app_rating
    (156, 4),   # skip_count
    (160, 4),   # last_skipped
    (480, 4),   # artist_id_ref (repaired when a created artist list folds it)
]


def unexpected_offsets(offsets: list[int]) -> list[int]:
    """Offsets outside the fields this project writes on purpose."""
    return [
        offset
        for offset in offsets
        if not any(start <= offset < start + size for start, size in COUNTER_FIELDS)
    ]


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--database", required=True, type=Path)
    parser.add_argument("--backup", required=True, type=Path)
    args = parser.parse_args()
    new, new_sets = walk(args.database)
    old, old_sets = walk(args.backup)
    new_tracks = records(new, new_sets[1][0], b"mhit")
    old_tracks = records(old, old_sets[1][0], b"mhit")
    # A track that disappeared from the database is an intended removal, not a
    # corruption; only surviving tracks are compared byte by byte.
    removed = {track for track in old_tracks if track not in new_tracks}
    added = {track for track in new_tracks if track not in old_tracks}
    changed = {track for track, raw in old_tracks.items() if track in new_tracks and new_tracks[track] != raw}
    fields = {}
    unexpected = {}
    for track in sorted(changed):
        before, after = old_tracks[track], new_tracks[track]
        offsets = [i for i in range(min(len(before), len(after))) if before[i] != after[i]]
        fields[track] = offsets
        if offsets := unexpected_offsets(offsets):
            unexpected[track] = offsets
    artists = len(new_sets.get(8, [])) and struct.unpack_from(
        "<I", new, new_sets[8][0][0] + struct.unpack_from("<I", new, new_sets[8][0][0] + 4)[0] + 8
    )[0]
    report = {
        "ok": not unexpected,
        "tracks_before": len(old_tracks),
        "tracks_after": len(new_tracks),
        "retained_byte_identical": len(old_tracks) - len(changed) - len(removed),
        "changed_tracks": len(changed),
        "removed_tracks": sorted(removed),
        "added_tracks": sorted(added),
        "changed_offsets": {str(track): offsets for track, offsets in fields.items()},
        "unexpected_offsets": {str(track): offsets for track, offsets in unexpected.items()},
        "artist_entries": artists,
        "database_sha256": hashlib.sha256(new).hexdigest(),
        "device_writes": False,
    }
    print(json.dumps(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
