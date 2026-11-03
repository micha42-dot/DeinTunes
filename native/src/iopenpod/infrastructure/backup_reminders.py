"""Small, durable per-device reminder clock. Never accesses the device itself."""
import sqlite3
import time
from contextlib import closing
from pathlib import Path

from .settings_paths import default_data_dir

INTERVAL = 50 * 24 * 60 * 60


def _connect(path=None):
    path = Path(path) if path else Path(default_data_dir()) / "backup-reminders.sqlite3"
    path.parent.mkdir(parents=True, exist_ok=True)
    db = sqlite3.connect(path, timeout=2)
    db.execute("CREATE TABLE IF NOT EXISTS reminders (device TEXT PRIMARY KEY, since REAL NOT NULL)")
    return db


def reminder_due(device_id, *, now=None, path=None):
    """First encounter starts the clock; displaying a due reminder resets it."""
    now = time.time() if now is None else now
    with closing(_connect(path)) as db, db:
        row = db.execute("SELECT since FROM reminders WHERE device=?", (device_id,)).fetchone()
        if row is None:
            db.execute("INSERT INTO reminders VALUES (?, ?)", (device_id, now))
            return False
        if now - row[0] < INTERVAL:
            return False
        db.execute("UPDATE reminders SET since=? WHERE device=?", (now, device_id))
        return True


def record_backup(device_id, *, now=None, path=None):
    now = time.time() if now is None else now
    with closing(_connect(path)) as db, db:
        db.execute("INSERT OR REPLACE INTO reminders VALUES (?, ?)", (device_id, now))
