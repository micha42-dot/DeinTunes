"""Compare the native PC index writer with the retained Python MediaIndex.

The native side scans a folder written by mutagen and produces the index; the
Python side must find the same collection key and load every row as PCTrack.
"""

import argparse
import json
import os
import sqlite3
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.application.local_index import MediaIndex, configuration_key
    from iopenpod.sync.pc_library import PCTrack
    from mutagen.id3 import ID3, PCST, TALB, TDRC, TIT2, TPE1, TRCK

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()

    # 120 MPEG frames so the native probe can measure the real duration.
    frame = b"\xff\xfb\x90\x00" + bytes(413)

    with tempfile.TemporaryDirectory(prefix="deintunes-import-") as folder:
        base = Path(folder)
        music = base / "music"
        (music / "cd1").mkdir(parents=True)

        song = music / "cd1" / "Song.mp3"
        song.write_bytes(b"")
        tags = ID3()
        tags.add(TIT2(encoding=3, text="Song"))
        tags.add(TPE1(encoding=3, text="Band"))
        tags.add(TALB(encoding=3, text="Record"))
        tags.add(TRCK(encoding=3, text="3/9"))
        tags.add(TDRC(encoding=3, text="2024"))
        tags.save(song, v2_version=4)

        episode = music / "Episode.mp3"
        episode.write_bytes(b"")
        episode_tags = ID3()
        episode_tags.add(TIT2(encoding=3, text="Folge 1"))
        episode_tags.add(PCST())
        episode_tags.save(episode, v2_version=4)

        for path in (song, episode):
            with path.open("ab") as handle:
                for _ in range(120):
                    handle.write(frame)

        index = base / "media-index.sqlite3"
        # The probe links Qt (SQLite driver), so it keeps the inherited PATH.
        env = dict(os.environ)
        env.pop("PYTHONPATH", None)
        run = subprocess.run([str(args.executable.resolve(strict=True)), "--import", str(index), str(music)],
                             capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
        assert run.returncode == 0, (run.stdout, run.stderr)
        result = json.loads(run.stdout)
        assert result["ok"] is True, result
        assert result["tracks_written"] == 2 and result["skipped"] == 0, result

        entries = [{"directory": str(music), "recurse": True, "media_types": ["music"]}]
        expected_key = configuration_key(entries)
        assert result["configuration"] == expected_key, (result["configuration"], expected_key)

        # Every row must load as PCTrack, and restore() must find the collection.
        connection = sqlite3.connect(index)
        rows = connection.execute("SELECT path, metadata FROM tracks ORDER BY path").fetchall()
        connection.close()
        assert len(rows) == 2, rows
        tracks = [PCTrack(**json.loads(metadata)) for _path, metadata in rows]
        titles = sorted(track.title for track in tracks)
        assert titles == ["Folge 1", "Song"], titles
        assert any(track.artist == "Band" and track.album == "Record" for track in tracks), tracks
        assert any(track.is_podcast for track in tracks), "Podcast flag was not stored"

        store = MediaIndex(index)
        restored = store.restore(entries)
        store.close()
        assert sorted(track.title for track in restored) == ["Folge 1", "Song"], restored

    print(json.dumps({"ok": True, "import_cases": 2, "reference": "MediaIndex/PCTrack",
                      "collection_key": "python-compatible", "device_writes": False}))


if __name__ == "__main__":
    main()
