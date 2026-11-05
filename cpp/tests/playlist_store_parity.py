"""Two-way check of the local playlist store against the retained reference.

The native store writes playlists; Python's ``LocalPlaylistStore`` must read the
same ids, titles and payloads. Then Python writes a playlist and the native dump
must see it, including keys the native side does not interpret.
"""

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def run_probe(executable: Path, *arguments) -> str:
    result = subprocess.run([str(executable), *map(str, arguments)],
                            capture_output=True, text=True, encoding="utf-8", timeout=120)
    assert result.returncode == 0, result.stderr
    return result.stdout


def main() -> int:
    from iopenpod.application.local_playlists import LocalPlaylistStore

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)

    with tempfile.TemporaryDirectory(prefix="deintunes-playlist-parity-") as directory:
        database = Path(directory) / "playlists.sqlite3"

        # ── native → Python ──
        native = run_probe(executable, "--write-database", database).split()
        assert len(native) == 2, native
        native_ids = sorted(int(value) for value in native)
        playlists = LocalPlaylistStore(database).all()
        assert [item["playlist_id"] for item in playlists] == native_ids, playlists
        titles = {item["Title"] for item in playlists}
        assert titles == {"Urlaub 2026", "Podcasts"}, titles
        assert all(isinstance(item["playlist_id"], int) for item in playlists), "ids must stay integers"
        urlaub = next(item for item in playlists if item["Title"] == "Urlaub 2026")
        assert urlaub["local_paths"] == ["D:/Musik/eins.mp3", "D:/Musik/zwei.mp3"], urlaub
        podcasts = next(item for item in playlists if item["Title"] == "Podcasts")
        assert podcasts["local_order"] == "longest", "an unknown key was lost"

        # ── Python → native ──
        store = LocalPlaylistStore(database)
        written = store.save({"Title": "Von Python", "local_paths": ["D:/Musik/drei.mp3"],
                              "sort_order": 1, "source_path": "D:/Listen/x.m3u8"})
        rows = [json.loads(line) for line in run_probe(executable, "--dump", database).splitlines()]
        assert len(rows) == 3, rows
        match = [row for row in rows if row["id"] == written["playlist_id"]]
        assert match and match[0]["title"] == "Von Python", rows
        payload = json.loads(match[0]["payload"])
        assert payload["source_path"] == "D:/Listen/x.m3u8", "the native side dropped a reference key"
        assert payload["local_paths"] == ["D:/Musik/drei.mp3"], payload

    print(json.dumps({"ok": True, "playlists": len(playlists) + 1,
                      "reference": "LocalPlaylistStore", "directions": ["native->python", "python->native"],
                      "device_writes": False}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
