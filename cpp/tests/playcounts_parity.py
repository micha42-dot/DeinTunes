"""Compare the Play Counts reader and merge with the retained parser.

Both sides get the same file bytes and the same starting counters; they must
produce the same entries and end up with the same per-track state.
"""

import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

TRACK_FIELDS = ["play_count_1", "play_count_2", "skip_count", "rating", "bookmark_time",
                "last_played", "last_skipped", "recent_playcount", "recent_skipcount"]


def entry(play_count=0, last_played=0, bookmark=0, rating=0, skip_count=0, last_skipped=0,
          length=28):
    """One raw entry; fields beyond `length` are dropped by the file."""
    values = [play_count, last_played, bookmark, rating, 0, skip_count, last_skipped]
    raw = b"".join(struct.pack("<I", value) for value in values)
    return raw[:length].ljust(length, b"\0")


def document(entries, entry_length=28, header_length=16, count=None):
    header = b"mhdp" + struct.pack("<III", header_length, entry_length,
                                   len(entries) if count is None else count)
    return header.ljust(header_length, b"\0") + b"".join(entries)


def track(play_count_1=0, play_count_2=0, skip_count=0, rating=0, bookmark_time=0,
          last_played=0, last_skipped=0, recent_playcount=0, recent_skipcount=0):
    return {"play_count_1": play_count_1, "play_count_2": play_count_2, "skip_count": skip_count,
            "rating": rating, "bookmark_time": bookmark_time, "last_played": last_played,
            "last_skipped": last_skipped, "recent_playcount": recent_playcount,
            "recent_skipcount": recent_skipcount}


def cases():
    full = document([entry(3, 3782844800, 4200, 40, 7, 3782844900), entry()])
    short = document([entry(2, 3782844800, 4200, 40, 7, 9, length=16)], entry_length=16)
    play_only = document([entry(5, length=4)], entry_length=4)
    empty = document([])
    padded = document([entry(1)], header_length=32)

    magic = bytearray(full)
    magic[0] = ord("x")

    return [
        ("full-entries", full, [track(10, 1, 0, 20, 0, 1690000000), track(),
                                track(0, 0, 0, 0, 0, 0, 0, 99)]),
        ("short-entries", short, [track()]),
        ("play-only", play_only, [track()]),
        ("rating-zero-keeps", document([entry(1, rating=0)]), [track(rating=60)]),
        ("rating-set", document([entry(1, rating=80)]), [track(rating=60)]),
        ("older-timestamps", document([entry(0, 3782844800, 0, 0, 0, 3782844900)]),
         [track(last_played=1800000000, last_skipped=1800000000)]),
        ("more-tracks-than-entries", document([entry(2, 3782844800)]),
         [track(), track(0, 0, 0, 0, 0, 0, 0, 5, 6)]),
        ("more-entries-than-tracks", document([entry(1), entry(2)]), [track()]),
        ("empty-document", empty, [track()]),
        ("padded-header", padded, [track()]),
        ("bad-magic", bytes(magic), [track()]),
        ("too-small", b"mhdp", [track()]),
        ("truncated", document([entry(1)], count=2), [track()]),
        ("no-tracks", full, []),
    ]


def state(track_dict):
    return {"play_count_1": track_dict.get("play_count_1", 0),
            "play_count_2": track_dict.get("play_count_2", 0),
            "skip_count": track_dict.get("skip_count", 0),
            "rating": track_dict.get("rating", 0),
            "bookmark_time": track_dict.get("bookmark_time", 0),
            "last_played": track_dict.get("last_played", 0),
            "last_skipped": track_dict.get("last_skipped", 0),
            "recent_playcount": track_dict.get("recent_playcount", 0),
            "recent_skipcount": track_dict.get("recent_skipcount", 0),
            "app_rating": track_dict.get("app_rating")}


def reference(data, tracks, folder):
    from iopenpod.itunesdb_parser.playcounts import merge_playcounts, parse_playcounts
    from iopenpod.itunesdb_shared.device_time import DeviceTimeContext

    path = Path(folder) / "Play Counts"
    path.write_bytes(data)
    entries = parse_playcounts(path)
    if entries is None:
        return {"ok": False}
    dicts = [dict(entry_track) for entry_track in tracks]
    merge_playcounts(dicts, entries, time_context=DeviceTimeContext.utc())
    return {"ok": True,
            "entries": [{"play_count": item.play_count, "last_played_mac": item.last_played_mac,
                         "bookmark_time": item.bookmark_time, "rating": item.rating,
                         "skip_count": item.skip_count,
                         "last_skipped_mac": item.last_skipped_mac} for item in entries],
            "tracks": [state(item) for item in dicts]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)

    with tempfile.TemporaryDirectory(prefix="deintunes-playcounts-") as folder:
        matrix = cases()
        requests, expected = [], []
        for name, data, tracks in matrix:
            requests.append(";".join([data.hex()] + [",".join(
                str(item[field]) for field in TRACK_FIELDS) for item in tracks]))
            expected.append((name, reference(data, tracks, folder)))

        env = dict(os.environ)
        env.pop("PYTHONPATH", None)
        run = subprocess.run([str(executable), "--probe"], input="\n".join(requests) + "\n",
                             capture_output=True, text=True, encoding="utf-8", env=env,
                             timeout=180)
        assert run.returncode == 0, run.stderr
        lines = [line for line in run.stdout.splitlines() if line.strip()]
        assert len(lines) == len(expected), (len(lines), len(expected), run.stderr)

        for (name, wanted), line in zip(expected, lines, strict=True):
            native = json.loads(line)
            assert native["ok"] is wanted["ok"], (name, native["ok"], wanted["ok"])
            if not wanted["ok"]:
                continue
            assert native["entries"] == wanted["entries"], (name, "entries")
            assert native["tracks"] == wanted["tracks"], (name, "tracks")

    print(json.dumps({"ok": True, "cases": len(matrix), "reference": "parse_playcounts/merge_playcounts",
                      "fields": TRACK_FIELDS + ["app_rating"], "device_writes": False}))


if __name__ == "__main__":
    main()
