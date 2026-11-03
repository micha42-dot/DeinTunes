"""Differential check against the retained Python writer/parser; no device access."""
import argparse
import hashlib
import io
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhsd_writer import write_mhsd
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)
    child_env = dict(os.environ)
    child_env.pop("PYTHONPATH", None)
    if os.name == "nt":
        child_env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    checked = []
    with tempfile.TemporaryDirectory(prefix="deintunes-cpp-") as temporary:
        path = Path(temporary) / "Mediathek Grüße 🎧.db"
        for platform, count in ((1, 0), (2, 1), (1, 31), (2, 2048)):
            tracks = [TrackInfo(title=f"Musik 🎧 {i}", location=f":iPod_Control:Music:F00:T{i}.mp3",
                                artist="Michael", album=f"Album {i % 4}", db_track_id=i + 100)
                      for i in range(count)]
            data = write_mhbd(tracks, db_id=0xfedcba9889abcdef, platform=platform,
                              master_playlist_id=0xeeeeeeeeeeeeeeee, podcast_master_playlist_id=0xdddddddddddddddd,
                              playlists_type2=[PlaylistInfo("Local playlist", [100], playlist_id=123)],
                              playlists_type3=[], playlists_type5=[])
            reference = parse_itunesdb(io.BytesIO(data))
            path.write_bytes(data)
            before = hashlib.sha256(data).hexdigest()
            run = subprocess.run([str(executable), str(path)], env=child_env, capture_output=True,
                                 text=True, encoding="utf-8", errors="replace", timeout=30)
            assert run.returncode == 0, run.stderr
            actual = json.loads(run.stdout)
            assert actual["database_id"] == str(reference["db_id"])
            assert actual["version"] == reference["version"]
            assert actual["platform"] == reference["platform"] == platform
            assert actual["hashing_scheme"] == reference["hashing_scheme"]
            assert actual["header_length"] == struct.unpack_from("<I", data, 4)[0]
            assert actual["total_length"] == len(data)
            datasets = [item["data"] for item in reference["children"]]
            assert [item["type"] for item in actual["datasets"]] == [item["dataset_type"] for item in datasets]
            for native, legacy in zip(actual["datasets"], datasets, strict=True):
                assert native["record_count"] == len(legacy["children"][0]["data"])
                assert data[native["offset"]:native["offset"] + 4] == b"mhsd"
            assert hashlib.sha256(path.read_bytes()).hexdigest() == before
            checked.append({"platform": platform, "tracks": count, "bytes": len(data)})

        opaque = write_mhsd(9, b"unknown-genius-payload")
        extended = bytearray(data + opaque)
        struct.pack_into("<I", extended, 8, len(extended))
        struct.pack_into("<I", extended, 20, reference["child_count"] + 1)
        path.write_bytes(extended)
        run = subprocess.run([str(executable), str(path)], env=child_env, capture_output=True,
                             text=True, encoding="utf-8", timeout=30)
        assert run.returncode == 0, run.stderr
        assert json.loads(run.stdout)["datasets"][-1]["record_count"] is None
        for corrupt in (b"", data[:13], data[:-1], data + b"unaccounted trailer"):
            path.write_bytes(corrupt)
            run = subprocess.run([str(executable), str(path)], env=child_env, capture_output=True, timeout=30)
            assert run.returncode == 1
        missing = subprocess.run([str(executable), str(path.with_suffix(".missing"))], env=child_env,
                                 capture_output=True, timeout=30)
        assert missing.returncode == 1
    print(json.dumps({"ok": True, "reference_cases": checked, "opaque_dataset": True,
                      "corrupt_files_rejected": 4, "missing_file_rejected": True,
                      "unicode_path": True, "input_files_unchanged": True,
                      "python_needed_by_executable": False}, indent=2))


if __name__ == "__main__":
    main()
