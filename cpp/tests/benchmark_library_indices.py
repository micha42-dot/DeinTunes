"""Measure index construction only; exclude process startup, input parsing and JSON output."""

import argparse
import json
import os
import statistics
import subprocess
import sys
import time
from pathlib import Path
from types import SimpleNamespace

from library_index_parity import track_arguments

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhod52_writer import write_library_indices

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--tracks", type=int, default=10000)
    parser.add_argument("--iterations", type=int, default=3)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    if not 1 <= args.tracks <= 100000 or not 1 <= args.iterations <= 10:
        parser.error("Use 1..100000 tracks and 1..10 iterations")
    tracks = [
        TrackInfo(
            title=f"{('The Alpha', 'Straße', 'Élan', '漢字', 'Musik 🎧')[n % 5]} {n}",
            location=f":iPod_Control:Music:F00:T{n}.mp3",
            artist=f"Artist {n % 113}",
            album=f"Album {n % 97}",
            album_artist=f"Album Artist {n % 37}",
            genre=("Rock", "Jazz", "Podcast")[n % 3],
            composer=f"Composer {n % 19}",
            show_name=f"Series {n % 43}",
            sort_name=f"Explicit {n}" if n % 17 == 0 else None,
            track_number=n % 12,
            disc_number=n % 3,
            season_number=n % 7,
            episode_number=n % 31,
        )
        for n in range(args.tracks)
    ]
    caps = SimpleNamespace(supports_video=True)
    python_times = []
    expected = None
    for _ in range(args.iterations):
        start = time.perf_counter_ns()
        encoded, count = write_library_indices(tracks, caps)
        python_times.append(time.perf_counter_ns() - start)
        if expected is not None:
            assert encoded == expected
        expected = encoded
        assert count == 18
    command = f"library-indices-timed 3 {track_arguments(tracks)}\n"
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    run = subprocess.run([str(args.executable.resolve(strict=True))], input=command * args.iterations, capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    rows = [json.loads(line) for line in run.stdout.splitlines()]
    assert len(rows) == args.iterations
    cpp_times = []
    for row in rows:
        assert row["ok"] and row["count"] == 18
        assert bytes.fromhex(row["encoded"]) == expected
        cpp_times.append(int(row["elapsed_ns"]))
    python_median, cpp_median = statistics.median(python_times), statistics.median(cpp_times)
    report = {
        "tracks": args.tracks,
        "sort_categories": 9,
        "iterations": args.iterations,
        "python_version": sys.version.split()[0],
        "byte_identical": True,
        "python_median_ms": round(python_median / 1000000, 3),
        "cpp_median_ms": round(cpp_median / 1000000, 3),
        "speedup": round(python_median / cpp_median, 2),
        "measurement": "Index construction only; excludes process startup, input parsing and output serialization. No GUI or hardware sync measurement.",
    }
    rendered = json.dumps(report, indent=2)
    if args.report:
        args.report.write_text(rendered + "\n", encoding="utf-8")
    print(rendered)


if __name__ == "__main__":
    main()
