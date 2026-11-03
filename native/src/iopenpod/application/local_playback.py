"""Local listening journal: checkpoints are host-owned and never sync writes."""
from __future__ import annotations

import time

from .playback_store import PlaybackStore


class PlaybackJournal:
    def __init__(self, index=None, clock=time.monotonic):
        self.index = index or PlaybackStore()
        self.clock = clock
        self.path = ""
        self.position = self.duration = self.listened = 0
        self.last_tick = self.saved_at = clock()
        self.finished = False

    def start(self, path, resume=False):
        self.flush()
        state = self.index.playback_state(path)
        self.path = path
        self.position = state["position"] if resume else 0
        self.listened = state["listened"] if resume else 0
        self.duration = state["duration"]
        self.finished = False
        self.last_tick = self.saved_at = self.clock()
        return self.position

    def seek(self, position):
        self.position = max(0, position)
        self.last_tick = self.clock()

    def update(self, position, duration, playing):
        if self.finished:
            return
        now = self.clock()
        elapsed = max(0, (now - self.last_tick) * 1000)
        delta = position - self.position
        if playing and 0 < delta <= elapsed + 1500:
            self.listened += min(delta, elapsed)
        self.position, self.duration, self.last_tick = max(0, position), max(0, duration), now
        if now - self.saved_at >= 10:
            self.flush()

    def finish(self):
        if not self.path or self.finished:
            return False
        self.finished = True
        complete = self.duration > 0 and self.listened >= min(30000, self.duration / 2)
        self.position = self.listened = 0
        self.index.save_playback(self.path, 0, self.duration, 0, completed=complete)
        return complete

    def flush(self):
        if self.path:
            self.index.save_playback(self.path, self.position, self.duration, self.listened)
            self.saved_at = self.clock()

    def stop(self):
        self.flush()
        self.path = ""

    def close(self):
        self.stop()
        self.index.close()
