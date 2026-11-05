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

        # Minimal MP4/M4V: ftyp + moov/mvhd (timescale 1000, duration 5000).
        def box(kind: bytes, payload: bytes) -> bytes:
            return (len(payload) + 8).to_bytes(4, "big") + kind + payload

        mvhd = bytes(12) + (1000).to_bytes(4, "big") + (5000).to_bytes(4, "big")
        movie = music / "Movie.m4v"
        movie.write_bytes(
            box(b"ftyp", b"M4V \x00\x00\x00\x00M4V isom") + box(b"moov", box(b"mvhd", mvhd))
        )

        index = base / "media-index.sqlite3"
        # The probe links Qt (SQLite driver), so it keeps the inherited PATH.
        env = dict(os.environ)
        env.pop("PYTHONPATH", None)
        run = subprocess.run([str(args.executable.resolve(strict=True)), "--import-video", str(index),
                              str(music)],
                             capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
        assert run.returncode == 0, (run.stdout, run.stderr)
        result = json.loads(run.stdout)
        assert result["ok"] is True, result
        assert result["tracks_written"] == 3 and result["skipped"] == 0, result

        entries = [{"directory": str(music), "recurse": True, "media_types": ["music", "video"]}]
        expected_key = configuration_key(entries)
        assert result["configuration"] == expected_key, (result["configuration"], expected_key)

        # Every row must load as PCTrack, and restore() must find the collection.
        connection = sqlite3.connect(index)
        rows = connection.execute("SELECT path, metadata FROM tracks ORDER BY path").fetchall()
        connection.close()
        assert len(rows) == 3, rows
        tracks = [PCTrack(**json.loads(metadata)) for _path, metadata in rows]
        titles = sorted(track.title for track in tracks)
        assert titles == ["Folge 1", "Movie", "Song"], titles
        assert any(track.artist == "Band" and track.album == "Record" for track in tracks), tracks
        assert any(track.is_podcast for track in tracks), "Podcast flag was not stored"
        video = next(track for track in tracks if track.title == "Movie")
        assert video.is_video and video.video_kind == "movie", video
        assert video.duration_ms == 5000, video

        store = MediaIndex(index)
        restored = store.restore(entries)
        assert sorted(track.title for track in restored) == ["Folge 1", "Movie", "Song"], restored

        # ── maintenance calls match the retained MediaIndex API ──
        def native(*arguments):
            run = subprocess.run([str(args.executable.resolve(strict=True)), *map(str, arguments)],
                                 capture_output=True, text=True, encoding="utf-8", env=env, timeout=120)
            assert run.returncode == 0, (run.stdout, run.stderr)
            return json.loads(run.stdout)

        key = MediaIndex.key(song)
        # record_play: one play and a timestamp, exactly like MediaIndex.record_play.
        native("--maintain-play", index, song)
        facts = store.facts()
        assert facts[key]["local_plays"] == 1 and facts[key]["last_played"] > 0, facts.get(key)

        # set_checked: the unchecked flag flips for exactly the requested entry.
        native("--maintain-check", index, "0", song)
        assert store.facts()[key]["unchecked"] == 1, store.facts().get(key)
        native("--maintain-check", index, "1", song)
        assert store.facts()[key]["unchecked"] == 0, store.facts().get(key)

        # invalidate: the stamp is cleared, so the old stamp no longer matches.
        connection = sqlite3.connect(index)
        try:
            stamp = connection.execute("SELECT stamp FROM tracks WHERE path=?", (key,)).fetchone()[0]
        finally:
            connection.close()
        assert store.get(song, stamp) is not None, "The row was not readable before invalidating"
        native("--maintain-invalidate", index, song)
        assert store.get(song, stamp) is None, "The invalidated stamp still matched"

        # remove: the row disappears (a native-only maintenance call).
        removed = native("--maintain-remove", index, episode)
        assert removed["removed"] == 1, removed
        assert store.get(episode, stamp) is None, "The removed row is still readable"
        store.close()

    print(json.dumps({"ok": True, "import_cases": 2, "reference": "MediaIndex/PCTrack",
                      "collection_key": "python-compatible", "device_writes": False}))


if __name__ == "__main__":
    main()
