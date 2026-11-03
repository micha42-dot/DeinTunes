"""Read actual Python MediaIndex output with the C++ SQLite adapter, including live WAL."""

import argparse
import hashlib
import json
import math
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.application.local_index import MediaIndex, configuration_key
    from iopenpod.infrastructure.media_folders import MediaFolderEntry
    from iopenpod.sync.pc_library import PCTrack

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", type=Path, required=True)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)
    if ROOT not in executable.parents:
        raise ValueError("Test executable must be inside the project workspace")
    directory = Path(tempfile.mkdtemp(prefix="host-index-parity-", dir=executable.parent)).resolve()
    if directory.parent != executable.parent or directory.is_symlink():
        raise ValueError("Unexpected private test directory")
    file = directory / "media-index.sqlite3"
    index = None
    try:
        index = MediaIndex(file)
        tracks = []
        for i in range(9):
            track = PCTrack(
                path=str(directory / f"Straße 日本語 {i}.m4a"), relative_path=f"{i}.m4a",
                filename=f"{i}.m4a", extension=".m4a", mtime=1700000000.0, size=120,
                title=f"Titel {i} — 日本語", artist="Straße", album="Album", album_artist=None,
                genre=None, year=None, track_number=None, track_total=None, disc_number=None,
                disc_total=None, duration_ms=(i + 1) * 1000, bitrate=None, sample_rate=None,
                rating=None, is_podcast=i == 1, is_audiobook=i == 2, is_video=3 <= i <= 6,
                video_kind={3: "tv_show", 4: "movie", 5: "music_video", 6: "unknown"}.get(i, ""),
                date_released=1700000000,
            )
            index.put(track, "v1:0:120")
            tracks.append(track)
        entries = [MediaFolderEntry(str(directory))]
        index.snapshot(entries, tracks[:8])  # cached ninth track belongs to an older scan

        def compare(configuration, expected_tracks):
            facts = index.facts()
            expected = {
                "host_index": True, "configuration": configuration,
                "tracks": [
                    {"id": facts[index.key(track.path)]["track_id"], "category": [0, 1, 2, 3, 4, 5, 6, 0, 0][tracks.index(track)],
                     "title": track.title, "artist": track.artist, "duration_ms": track.duration_ms,
                     "added_mac": math.floor(facts[index.key(track.path)]["date_added_unix"]) + 2082844800,
                     "released_mac": track.date_released + 2082844800}
                    for track in expected_tracks
                ],
            }
            fingerprints = {path: hashlib.sha256(path.read_bytes()).hexdigest() for path in (file, Path(str(file) + "-wal"))}
            process = subprocess.run([str(executable), "--dump", str(file), configuration], capture_output=True, text=True, encoding="utf-8", timeout=15, check=False)
            if process.returncode:
                raise AssertionError(process.stderr or f"C++ reader exited {process.returncode}")
            actual = json.loads(process.stdout)
            if actual != expected:
                raise AssertionError({"expected": expected, "actual": actual})
            if any(hashlib.sha256(path.read_bytes()).hexdigest() != digest for path, digest in fingerprints.items()):
                raise AssertionError("C++ adapter modified the live index or its WAL")

        compare(configuration_key(entries), index.restore(entries))
        other = [MediaFolderEntry(str(directory), recurse=False)]
        index.snapshot(other, [tracks[8]])
        compare(configuration_key(entries), index.restore(entries))
        compare(configuration_key(other), index.restore(other))
        assert index.connection.execute("PRAGMA integrity_check").fetchone()[0] == "ok"
        print(json.dumps({"ok": True, "cases": 3, "live_wal": True, "source": "Python MediaIndex/PCTrack"}))
    finally:
        if index is not None:
            index.close()
        # Only exact files created in the verified private directory.
        for base in (file, file.with_suffix(".playback.sqlite3")):
            for suffix in ("", "-wal", "-shm", "-journal"):
                Path(str(base) + suffix).unlink(missing_ok=True)
        directory.rmdir()


if __name__ == "__main__":
    main()
