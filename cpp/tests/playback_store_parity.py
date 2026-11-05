"""Two-way check of the local playback journal against the retained store.

Python's ``PlaybackStore`` and the native store get the same sequence; the
resulting rows, the key normalization and the completed-play counters must
match. Only ``last_played`` is allowed to differ (wall clock vs wall clock).
"""

import argparse
import sqlite3
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def run_probe(executable: Path, *arguments) -> str:
    result = subprocess.run([str(executable), "--probe", *map(str, arguments)],
                            capture_output=True, text=True, encoding="utf-8", timeout=120)
    assert result.returncode == 0, result.stderr
    return result.stdout


def rows(database: Path):
    connection = sqlite3.connect(database)
    try:
        schema = connection.execute("PRAGMA table_info(playback)").fetchall()
        data = connection.execute(
            "SELECT path,position,duration,listened,plays FROM playback ORDER BY path").fetchall()
        journal = connection.execute("PRAGMA journal_mode").fetchone()[0]
    finally:
        connection.close()
    return schema, data, journal


def main():
    from iopenpod.application.playback_store import PlaybackStore

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)

    with tempfile.TemporaryDirectory(prefix="deintunes-playback-") as folder:
        base = Path(folder)
        first = base / "Erste.mp3"
        second = base / "Zweite.mp3"
        python_database = base / "python.sqlite3"
        native_database = base / "native.sqlite3"

        python_store = PlaybackStore(python_database)
        python_store.save_playback(first, 1200, 60000, 42.5)
        python_store.save_playback(first, 0, 60000, 0, completed=True)
        python_store.save_playback(second, 30500, 60000, 2500.0)
        python_store.close()

        for arguments in (
            ("--save", first, "1200", "60000", "42.5"),
            ("--save", first, "0", "60000", "0", "--completed"),
            ("--save", second, "30500", "60000", "2500.0"),
        ):
            run_probe(executable, "--db", native_database, *arguments)

        # ── the stored rows and the schema must be identical ──
        python_schema, python_rows, python_journal = rows(python_database)
        native_schema, native_rows, native_journal = rows(native_database)
        assert python_rows == native_rows, (python_rows, native_rows)
        assert python_schema == native_schema, (python_schema, native_schema)
        assert python_journal.lower() == native_journal.lower() == "wal", (python_journal, native_journal)

        # ── both readers see the same state for both files ──
        fresh = PlaybackStore(python_database)
        for path in (first, second):
            reference = fresh.playback_state(path)
            native = run_probe(executable, "--db", native_database, "--state", path).split()
            expected = [float(reference["position"]), float(reference["duration"]),
                        round(reference["listened"], 3)]
            actual = [float(native[0]), float(native[1]), round(float(native[2]), 3)]
            assert actual == expected, (path, actual, expected)
        fresh.close()

        # ── the completed play is counted on both sides ──
        python_facts = {row[0]: row[4] for row in python_rows}
        native_facts = {}
        for line in run_probe(executable, "--db", native_database, "--facts").splitlines():
            plays, _timestamp, key = line.split("\t", 2)
            native_facts[key] = int(plays)
        assert python_facts == native_facts, (python_facts, native_facts)
        assert list(python_facts.values()).count(1) == 1, python_facts

    print('{"ok": true, "rows": 2, "reference": "PlaybackStore", "device_writes": false}')


if __name__ == "__main__":
    main()
