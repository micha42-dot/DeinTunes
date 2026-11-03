"""Compare the desktop read model and cached queries with actual Python database output."""

import argparse
import io
import json
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_shared.device_time import DeviceTimeContext
    from iopenpod.itunesdb_shared.extraction import extract_datasets
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo
    from iopenpod.itunesdb_writer.mhod_spl_writer import SmartPlaylistPrefs, SmartPlaylistRules
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []
    categories = {1: 0, 4: 1, 6: 1, 8: 2, 0x40: 3, 0x60: 3, 2: 4, 0x20: 5}

    def text(record, kind):
        matches = [item["data"] for item in record.get("mhod_children", record.get("children", [])) if item["data"].get("mhod_type") == kind]
        return matches[0].get("string") if len(matches) == 1 else None

    def projection(raw):
        parsed = extract_datasets(parse_itunesdb(io.BytesIO(raw), time_context=DeviceTimeContext.utc()))
        rows = []
        for source in parsed.get("mhlt", []):
            rows.append({"id": source["track_id"], "category": categories.get(source.get("media_type"), 6), "text": [text(source, kind) for kind in (1, 4, 3, 5)], "numeric": [source.get(name) for name in ("length", "date_added", "date_released")]})
        playlists = []
        for source in parsed.get("mhlp", []):
            kinds = {item["data"].get("mhod_type") for item in source["mhod_children"]}
            playlists.append({"id": str(source["playlist_id"]), "title": text(source, 1), "smart": {50, 51} <= kinds, "master": source["master_flag"] != 0, "tracks": [item["data"]["track_id"] for item in source["mhip_children"]]})
        return rows, playlists

    def add(source, compressed, rows, playlists, category=-1, sort=0, ascending=True, offset=0, limit=200, search=""):
        result = [row for row in rows if (category == -1 or row["category"] == category) and (not search or any(value is not None and search.casefold() in value.casefold() for value in row["text"]))]
        if sort:
            def key(row):
                return row["text"][sort - 1].casefold() if sort <= 3 and row["text"][sort - 1] is not None else row["numeric"][sort - 4] if sort >= 4 else None
            available = [row for row in result if key(row) is not None]
            unavailable = [row for row in result if key(row) is None]
            result = sorted(available, key=key, reverse=not ascending) + unavailable
        wanted = {"ok": True, "compressed": compressed, "tracks": len(rows), "total": len(result), "rows": [{k: row[k] for k in ("id", "category", "text")} for row in result[offset:offset + limit]], "playlists": playlists}
        commands.append(f"{'desktop-library ' + source.hex() if source is not None else 'desktop-cached -'} {category} {sort} {int(ascending)} {offset} {limit} {search.encode().hex() or '-'}")
        expected.append(wanted)

    commands.append("desktop-cached - -1 0 1 0 20 -")
    expected.append({"ok": False})
    for count in (0, 1, 31, 2048):
        tracks = []
        for n in range(count):
            title = ("Straße", "ALPHA", "alpha", "🎧 Podcast", "中文", "e\u0301", "é", "", "Song")[n % 9]
            tracks.append(TrackInfo(title=title, artist="Artist" if n % 3 else "", album=f"Album {n % 5}", genre="Genre" if n % 2 else "", location=f":iPod_Control:Music:F00:T{n}.mp3",
                                    length=(n % 7) * 1000, media_type=(1, 4, 6, 8, 0x40, 0x60, 2, 0x20, 0x4000)[n % 9], db_track_id=0xFEDCBA9800000000 + n,
                                    date_added=1700000000 + n % 5, date_released=1700000000 + n % 3))
        normal = PlaylistInfo("Manual", [track.db_track_id for track in tracks[:3]], playlist_id=0xFEDCBA9800000100)
        smart = PlaylistInfo("Smart", [], playlist_id=0xFEDCBA9800000200, smart_prefs=SmartPlaylistPrefs(), smart_rules=SmartPlaylistRules())
        raw = write_mhbd(tracks, db_id=123, master_playlist_id=456, podcast_master_playlist_id=789, playlists_type2=[normal, smart], playlists_type5=[smart])
        rows, playlists = projection(raw)
        head = struct.unpack_from("<I", raw, 4)[0]
        packed = bytearray(raw[:head]) + zlib.compress(raw[head:], 1)
        struct.pack_into("<I", packed, 8, len(packed))
        struct.pack_into("<I", packed, 12, 2)
        struct.pack_into("<H", packed, 168, 1)
        for source, compressed in ((raw, False), (packed, True)):
            add(source, compressed, rows, playlists)
            for category in range(-1, 7):
                add(None, compressed, rows, playlists, category=category, offset=1, limit=7)
            for sort in range(7):
                for ascending in (False, True):
                    add(None, compressed, rows, playlists, sort=sort, ascending=ascending, limit=20)
            for search in ("STRASSE", "ALPHA", "🎧", "é", "e\u0301", "album 2", "GENRE", "absent"):
                add(None, compressed, rows, playlists, search=search, sort=1, limit=13)
            add(None, compressed, rows, playlists, offset=999999, limit=0)
            for query in ("-1 -1 1 0 20 -", "-1 99 1 0 20 -", "99 0 1 0 20 -", "-2 0 1 0 20 -", "-1 0 1 0 1001 -"):
                commands.append("desktop-cached - " + query)
                expected.append({"ok": False})
        # Failed reload must not fabricate an empty replacement for cached data.
        commands.append("desktop-library 6d686264 -1 0 1 0 20 -")
        expected.append({"ok": False})
        add(None, True, rows, playlists, limit=3)
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["WINDIR"]) / "System32")
    process = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n", capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert process.returncode == 0, process.stderr
    lines = process.stdout.removesuffix("\n").split("\n")
    assert len(lines) == len(expected)
    for index, (line, wanted) in enumerate(zip(lines, expected, strict=True)):
        actual = json.loads(line)
        for key, value in wanted.items():
            assert actual.get(key) == value, (index, key, str(actual.get(key))[:180], str(value)[:180], actual.get("error"))
    print(json.dumps({"ok": True, "desktop_library_cases": len(commands), "max_reference_tracks": 2048, "python_required_by_probe": False}, indent=2))


if __name__ == "__main__":
    main()
