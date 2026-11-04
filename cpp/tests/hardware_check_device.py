"""Read-only check of a real iPod against the retained Python parser.

Compares the native desktop projection with the reference for the same device
database: track count, the first rows in source order and the playlist list.
Nothing is written to the device.

    python cpp/tests/hardware_check_device.py --executable cpp/build-Release/core-probe.exe \
        --device D:/iPod_Control
"""

import argparse
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    parser.add_argument("--device", required=True, type=Path, help="iPod_Control folder")
    parser.add_argument("--rows", type=int, default=8)
    parser.add_argument("--playcounts-executable", type=Path,
                        help="playcounts-tests binary for the Play Counts comparison")
    args = parser.parse_args()

    database = args.device / "iTunes" / "iTunesDB"
    data = database.read_bytes()
    line = (f"desktop-library {data.hex()} -1 0 1 0 {args.rows} -")
    run = subprocess.run([str(args.executable.resolve(strict=True)), "--probe"],
                         input=line + "\n", capture_output=True, text=True,
                         encoding="utf-8", timeout=300)
    assert run.returncode == 0, run.stderr
    native = json.loads(run.stdout.splitlines()[0])
    assert native["ok"] is True, native

    from iopenpod.itunesdb_parser.ipod_library import load_ipod_library

    library = load_ipod_library(str(database))
    assert library is not None, "The reference could not read the device database"
    tracks = library["mhlt"]

    assert native["tracks"] == len(tracks), (native["tracks"], len(tracks))
    expected_titles = [track.get("Title") or None for track in tracks[: args.rows]]
    native_titles = [row["text"][0] for row in native["rows"]]
    assert native_titles == expected_titles, (native_titles, expected_titles)

    reference_playlists = [playlist.get("Title") for playlist in library.get("mhlp", [])]
    native_playlists = [playlist["title"] for playlist in native["playlists"]]
    assert native_playlists == reference_playlists, (native_playlists, reference_playlists)

    # The device clock: the zone its own Preferences and database declare.
    clock = {"source": None, "offset": None}
    preferences = args.device / "Device" / "Preferences"
    header = data[:0x70]
    database_offset = (int.from_bytes(header[0x6C:0x70], "little", signed=True)
                       if len(header) >= 0x70 and header[:4] == b"mhbd" else None)
    # The shared core function is exercised through core-probe's time-preferences.
    if database_offset is not None:
        prefs = preferences.read_bytes() if preferences.is_file() else b""
        now = 1702390475
        line = f"time-preferences {prefs.hex()} {database_offset} {now}"
        clock_probe = subprocess.run([str(args.executable.resolve(strict=True)), "--probe"],
                                     input=line + "\n", capture_output=True, text=True,
                                     encoding="utf-8", timeout=300)
        assert clock_probe.returncode == 0, clock_probe.stderr
        native_clock = json.loads(clock_probe.stdout.splitlines()[0])
        assert native_clock["ok"] is True, native_clock

        from iopenpod.itunesdb_shared.device_time import read_device_time_context

        reference_clock = read_device_time_context(str(args.device.parent),
                                                   database_offset=database_offset)
        sources = {0: "utc", 1: "database_header", 2: "device_preferences"}
        assert sources[native_clock["source"]] == reference_clock.source, (
            native_clock, reference_clock.source)
        assert native_clock["offset"] == reference_clock.offset_at_unix(now), (
            native_clock["offset"], reference_clock.offset_at_unix(now))
        clock = {"source": reference_clock.source,
                 "offset": reference_clock.offset_at_unix(now)}

    # The device's own Play Counts file: entries and their activity flags.
    counts = args.device / "iTunes" / "Play Counts"
    entries = 0
    active = 0
    if counts.is_file() and args.playcounts_executable:
        raw = counts.read_bytes()
        probe = subprocess.run([str(args.playcounts_executable.resolve(strict=True)), "--probe"],
                               input=raw.hex() + "\n", capture_output=True, text=True,
                               encoding="utf-8", timeout=300)
        assert probe.returncode == 0, probe.stderr
        native_counts = json.loads(probe.stdout.splitlines()[0])
        assert native_counts["ok"] is True, native_counts

        from iopenpod.itunesdb_parser.playcounts import parse_playcounts

        reference = parse_playcounts(str(counts))
        assert reference is not None, "The reference could not read the device Play Counts"
        expected = [{"play_count": entry.play_count, "last_played_mac": entry.last_played_mac,
                     "bookmark_time": entry.bookmark_time, "rating": entry.rating,
                     "skip_count": entry.skip_count, "last_skipped_mac": entry.last_skipped_mac}
                    for entry in reference]
        assert native_counts["entries"] == expected, "The Play Counts entries differ"
        entries = len(expected)
        active = sum(1 for entry in reference if entry.has_data)

    print(json.dumps({"ok": True, "device": str(args.device), "tracks": native["tracks"],
                      "playlists": len(native_playlists), "rows": args.rows,
                      "playcounts_entries": entries, "playcounts_active": active,
                      "clock_source": clock["source"], "clock_offset": clock["offset"],
                      "reference": "load_ipod_library/parse_playcounts/read_device_time_context",
                      "device_writes": False}))


if __name__ == "__main__":
    main()
