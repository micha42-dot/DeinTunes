"""Durable listening state, separated from long-running metadata index writes."""
import os
import sqlite3
import threading
import time
from pathlib import Path

from iopenpod.infrastructure.settings_paths import default_data_dir


def playback_path():
    return Path(default_data_dir()) / "library/playback.sqlite3"


class PlaybackStore:
    def __init__(self, path=None):
        self.path = Path(path or playback_path())
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.lock = threading.RLock()
        self.connection = sqlite3.connect(self.path, timeout=0.5, check_same_thread=False)
        self.connection.execute("PRAGMA journal_mode=WAL")
        self.connection.execute("""CREATE TABLE IF NOT EXISTS playback (
            path TEXT PRIMARY KEY, position INTEGER NOT NULL, duration INTEGER NOT NULL,
            listened REAL NOT NULL, plays INTEGER NOT NULL DEFAULT 0, last_played INTEGER NOT NULL DEFAULT 0)""")
        self.connection.commit()

    @staticmethod
    def key(path):
        return os.path.normcase(str(Path(path).absolute()))

    def playback_state(self, path):
        with self.lock:
            row = self.connection.execute("SELECT position,duration,listened FROM playback WHERE path=?", (self.key(path),)).fetchone()
            return dict(zip(("position", "duration", "listened"), row or (0, 0, 0), strict=True))

    def save_playback(self, path, position, duration, listened, *, completed=False):
        with self.lock, self.connection:
            self.connection.execute("""INSERT INTO playback VALUES(?,?,?,?,?,?) ON CONFLICT(path) DO UPDATE SET
                position=excluded.position,duration=excluded.duration,listened=excluded.listened,
                plays=playback.plays+excluded.plays,last_played=MAX(playback.last_played,excluded.last_played)""",
                (self.key(path), int(position), int(duration), listened, int(completed), int(time.time()) if completed else 0))

    def facts(self):
        with self.lock:
            return {path: {"local_plays": plays, "last_played": played}
                    for path, plays, played in self.connection.execute("SELECT path,plays,last_played FROM playback")}

    def close(self):
        self.connection.close()
