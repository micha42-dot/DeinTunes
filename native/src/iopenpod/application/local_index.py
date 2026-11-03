"""Rebuildable host metadata index; never used as authority for device writes."""
from __future__ import annotations

import hashlib
import json
import sqlite3
import threading
import time
from dataclasses import asdict
from pathlib import Path

from iopenpod.infrastructure.settings_paths import default_data_dir
from iopenpod.sync.pc_library import PCLibrary, PCTrack

from .playback_store import PlaybackStore, playback_path


def index_path():
    return Path(default_data_dir()) / "library" / "media-index.sqlite3"


def configuration_key(entries):
    from iopenpod.infrastructure.media_folders import media_folder_entries_to_settings
    return hashlib.sha256(json.dumps(media_folder_entries_to_settings(entries), sort_keys=True).encode()).hexdigest()


class MediaIndex:
    def __init__(self, path=None):
        self.path = Path(path or index_path())
        self.path.parent.mkdir(parents=True, exist_ok=True)
        self.lock = threading.RLock()
        self.connection = sqlite3.connect(self.path, timeout=15, check_same_thread=False)
        self.connection.execute("PRAGMA journal_mode=WAL")
        self.connection.executescript("""
            CREATE TABLE IF NOT EXISTS tracks (
                id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL, stamp TEXT NOT NULL,
                metadata TEXT NOT NULL, added REAL NOT NULL, plays INTEGER NOT NULL DEFAULT 0);
            CREATE TABLE IF NOT EXISTS snapshots (configuration TEXT PRIMARY KEY, paths TEXT NOT NULL);
        """)
        columns = {row[1] for row in self.connection.execute("PRAGMA table_info(tracks)")}
        for name in ("last_played", "unchecked"):
            if name not in columns:
                self.connection.execute(f"ALTER TABLE tracks ADD COLUMN {name} INTEGER NOT NULL DEFAULT 0")
        self.connection.commit()
        history_path = playback_path() if self.path.resolve() == index_path().resolve() else self.path.with_suffix(".playback.sqlite3")
        self.playback = PlaybackStore(history_path)

    @staticmethod
    def key(path):
        import os
        return os.path.normcase(str(Path(path).absolute()))

    def get(self, path, stamp):
        with self.lock:
            row = self.connection.execute("SELECT metadata FROM tracks WHERE path=? AND stamp=?", (self.key(path), stamp)).fetchone()
        return PCTrack(**json.loads(row[0])) if row else None

    def put(self, track, stamp):
        with self.lock:
            self.connection.execute("""INSERT INTO tracks(path,stamp,metadata,added) VALUES(?,?,?,?)
                ON CONFLICT(path) DO UPDATE SET stamp=excluded.stamp,metadata=excluded.metadata""",
                (self.key(track.path), stamp, json.dumps(asdict(track)), time.time()))

    def snapshot(self, entries, tracks):
        with self.lock:
            self.connection.execute("INSERT OR REPLACE INTO snapshots VALUES (?,?)", (configuration_key(entries), json.dumps([self.key(track.path) for track in tracks])))
            self.connection.commit()

    def restore(self, entries):
        row = self.connection.execute("SELECT paths FROM snapshots WHERE configuration=?", (configuration_key(entries),)).fetchone()
        if not row:
            return []
        paths = set(json.loads(row[0]))
        return [PCTrack(**json.loads(metadata)) for path, metadata in self.connection.execute("SELECT path,metadata FROM tracks") if path in paths]

    def facts(self):
        with self.lock:
            facts = {path: {"track_id": key, "date_added_unix": added, "local_plays": plays, "last_played": played, "unchecked": unchecked}
                    for key, path, added, plays, played, unchecked in self.connection.execute("SELECT id,path,added,plays,last_played,unchecked FROM tracks")}
            for path, state in self.playback.facts().items():
                fact = facts.setdefault(path, {})
                fact["local_plays"] = fact.get("local_plays", 0) + state["local_plays"]
                fact["last_played"] = max(fact.get("last_played", 0), state["last_played"])
            return facts

    def playback_state(self, path):
        return self.playback.playback_state(path)

    def save_playback(self, path, position, duration, listened, *, completed=False):
        self.playback.save_playback(path, position, duration, listened, completed=completed)

    def record_play(self, path):
        with self.lock, self.connection:
            self.connection.execute("UPDATE tracks SET plays=plays+1,last_played=? WHERE path=?", (int(time.time()), self.key(path)))

    def set_checked(self, paths, checked):
        with self.lock, self.connection:
            self.connection.executemany("UPDATE tracks SET unchecked=? WHERE path=?", [(int(not checked), self.key(path)) for path in paths])

    def invalidate(self, path):
        with self.lock, self.connection:
            self.connection.execute("UPDATE tracks SET stamp='' WHERE path=?", (self.key(path),))

    def close(self):
        self.connection.close()
        self.playback.close()


class IndexedPCLibrary(PCLibrary):
    def __init__(self, roots, index):
        super().__init__(roots)
        self.index = index

    def _read_track(self, file_path, library_root=None):
        stat = file_path.stat()
        stamp = f"v1:{stat.st_mtime_ns}:{stat.st_size}"
        cached = self.index.get(file_path, stamp)
        if cached is not None:
            # A file can be encountered through a different configured root.
            cached.relative_path = self._relative_path_for(file_path, library_root)
            return cached
        track = super()._read_track(file_path, library_root)
        if track is not None:
            self.index.put(track, stamp)
        return track
