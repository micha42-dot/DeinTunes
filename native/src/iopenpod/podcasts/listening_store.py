"""Small durable host-only listening updates, separate from the RSS catalog."""
import sqlite3
from contextlib import closing
from pathlib import Path
from threading import RLock

# Other local-store instances (e.g. playlist workers) may read during creation.
# Never expose the not-yet-committed schema to another thread in this process.
_LOCK = RLock()

SCHEMA = """
CREATE TABLE listening (
    feed_url TEXT NOT NULL,
    episode_key TEXT NOT NULL,
    play_count INTEGER NOT NULL CHECK(play_count >= 0),
    last_played INTEGER NOT NULL CHECK(last_played >= 0),
    listened_override INTEGER CHECK(listened_override IN (0, 1)),
    PRIMARY KEY(feed_url, episode_key)
) WITHOUT ROWID
"""


def validate_connection(connection):
    if connection.execute("PRAGMA user_version").fetchone()[0] != 1:
        raise ValueError("Unsupported podcast listening journal version.")
    if connection.execute("SELECT 1 FROM sqlite_master WHERE type IN ('trigger','view')").fetchone():
        raise ValueError("Unexpected objects in podcast listening journal.")
    connection.execute("SELECT feed_url,episode_key,play_count,last_played,listened_override FROM listening LIMIT 0")


def read_states(path):
    path = Path(path)
    if not path.exists():
        return {}
    with _LOCK, closing(sqlite3.connect(path.as_uri() + "?mode=ro", uri=True)) as connection:
        validate_connection(connection)
        result = {}
        for feed, key, plays, played, override in connection.execute(
                "SELECT feed_url,episode_key,play_count,last_played,listened_override FROM listening"):
            if (not isinstance(feed, str) or not isinstance(key, str)
                    or not isinstance(plays, int) or plays < 0
                    or not isinstance(played, int) or played < 0
                    or override not in (None, 0, 1)):
                raise ValueError("Invalid state in podcast listening journal.")
            result[feed, key] = plays, played, None if override is None else bool(override)
        return result


def write_states(path, rows):
    """Commit an entire user selection, or retain the previous committed state."""
    if not rows:
        return
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with _LOCK:
        existed = path.exists()
        _write_locked(path, rows, existed)


def _write_locked(path, rows, existed):
    with closing(sqlite3.connect(path)) as connection:
        # Bootstrap separately: a failed first update leaves an empty valid journal.
        if not existed:
            with connection:
                connection.execute("BEGIN IMMEDIATE")
                connection.execute(SCHEMA)
                connection.execute("PRAGMA user_version=1")
        validate_connection(connection)
        connection.execute("PRAGMA synchronous=FULL")
        with connection:
            connection.executemany("""
                INSERT INTO listening VALUES (?, ?, ?, ?, ?)
                ON CONFLICT(feed_url,episode_key) DO UPDATE SET
                    play_count=excluded.play_count,
                    last_played=excluded.last_played,
                    listened_override=excluded.listened_override
            """, rows)
