"""Compare the native device integrity check with the retained Python one.

The C++ harness writes a synthetic iPod tree (--fixture) that also holds the
iTunesDB; the Python reference runs `check_integrity` over the same tracks and
the same iOpenPod.json. Both reports must agree on missing tracks, stale mapping
entries, orphan files and the user-facing summary sentence.
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def mapping_entry(db_track_id):
    return {
        "db_track_id": db_track_id,
        "source_format": "mp3",
        "ipod_format": "mp3",
        "source_size": 5,
        "source_mtime": 0.0,
        "last_sync": "2026-01-01T00:00:00+00:00",
        "was_transcoded": False,
    }


def main():
    from iopenpod.sync.integrity import check_integrity
    from iopenpod.sync.mapping import MappingFile

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = str(args.executable.resolve(strict=True))

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)

    with tempfile.TemporaryDirectory(prefix="deintunes-integrity-") as folder:
        base = Path(folder)
        fixture = subprocess.run([executable, "--fixture", str(base)],
                                 capture_output=True, text=True, encoding="utf-8", env=env, timeout=120)
        assert fixture.returncode == 0, (fixture.stdout, fixture.stderr)
        root = Path(fixture.stdout.strip().splitlines()[-1])
        assert (root / "iPod_Control" / "iTunes" / "iTunesDB").is_file(), root

        data = {
            "version": 6,
            "created": "2026-01-01T00:00:00+00:00",
            "modified": "2026-01-01T00:00:00+00:00",
            "tracks": {
                "fp-kept": [mapping_entry(1)],
                "fp-movie": [mapping_entry(3)],
                "fp-gone": [mapping_entry(2)],
                "fp-ghost": [mapping_entry(99)],
            },
        }
        (root / "iPod_Control" / "iTunes" / "iOpenPod.json").write_text(
            json.dumps(data, sort_keys=True), encoding="utf-8")

        tracks = [
            {"Location": ":iPod_Control:Music:F00:Kept.mp3", "Title": "Kept", "db_track_id": 1},
            {"Location": ":iPod_Control:Music:F00:Gone.mp3", "Title": "Gone", "db_track_id": 2},
            {"Location": ":iPod_Control:Music:F01:Movie.m4v", "Title": "Movie", "db_track_id": 3},
        ]
        reference = check_integrity(root, tracks, MappingFile.from_dict(data))

        native_run = subprocess.run([executable, "--check", str(root)],
                                    capture_output=True, text=True, encoding="utf-8", env=env, timeout=120)
        assert native_run.returncode == 0, (native_run.stdout, native_run.stderr)
        report = json.loads(native_run.stdout)

        assert len(reference.missing_files) == report["missing"] == 1, (reference.summary, report)
        assert [track["Title"] for track in reference.missing_files] == ["Gone"], reference.missing_files
        assert len(reference.stale_mappings) == report["stale"] == 2, (reference.stale_mappings, report)
        assert sorted(tuple(item) for item in reference.stale_mappings) == [("fp-ghost", 99), ("fp-gone", 2)], (
            reference.stale_mappings)
        assert [path.name for path in reference.orphan_files] == ["Orphan.mp3"], reference.orphan_files
        assert report["orphans"] == 1 and report["rebuild"] is False and report["errors"] == 0, report
        assert report["clean"] is False, report
        assert report["summary"] == reference.summary, (report["summary"], reference.summary)

    print(json.dumps({"ok": True, "checks": ["missing", "stale", "orphans", "summary"],
                      "reference": "integrity.check_integrity", "device_writes": False}))


if __name__ == "__main__":
    main()
