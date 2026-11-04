"""Compare native music/podcast/audiobook authoring with retained Python writers.

The complete-draft comparison for music lives in ``music_addition_parity.py``.
This script covers the media kinds the generalized author adds: the new MHIT
bytes are compared with ``write_mhit()`` and the device categories and grouped
podcast list are inspected structurally, independently of the native code.
"""

import argparse
import io
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

from database_rewrite_parity import datasets
from record_codec_parity import parts

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

NOW = 1700000000
DB_ID_2 = 3000


def text(raw, kind):
    _, metadata, _, _ = parts(raw)
    found = [item for item in metadata if struct.unpack_from("<I", item, 12)[0] == kind]
    assert len(found) <= 1
    if not found:
        return ""
    item = found[0]
    length = struct.unpack_from("<I", item, 28)[0]
    return item[40:40 + length].decode("utf-16-le")


def records(database, dataset_kind):
    return [row for _, _, kind, rows in datasets(database) if kind == dataset_kind for _, row in rows]


def playlist(database, dataset_kind, playlist_id):
    for row in records(database, dataset_kind):
        if struct.unpack_from("<Q", row, 28)[0] == playlist_id:
            return row
    raise AssertionError(f"playlist {playlist_id} is missing from dataset {dataset_kind}")


def main():
    from iopenpod.itunesdb_parser import parse_itunesdb
    from iopenpod.itunesdb_writer.mhbd_writer import write_mhbd
    from iopenpod.itunesdb_writer.mhit_writer import TrackInfo, write_mhit
    from iopenpod.itunesdb_writer.mhyp_writer import PlaylistInfo

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    commands, expected = [], []

    def source_database(version):
        podcast = PlaylistInfo("Podcasts", [], playlist_id=200, podcast_flag=1)
        return write_mhbd(
            [TrackInfo(title=f"Old {i}", location=f":iPod_Control:Music:F00:OLD{i}.mp3", artist="Artist",
                       album="Album", db_track_id=10000 + i, date_added=1600000000) for i in range(2)],
            db_id=2000, platform=2, reference_info={"version": version, "db_id_2": DB_ID_2},
            master_playlist_id=100, podcast_master_playlist_id=101,
            playlists_type2=[podcast], playlists_type3=[podcast],
            playlists_type5=[PlaylistInfo("Music", [], playlist_id=500, master=True, mhsd5_type=4),
                             PlaylistInfo("Audiobooks", [], playlist_id=501, master=True, mhsd5_type=5)])

    def media(**values):
        """One authoring request; the dict is the single source for both sides."""
        base = {"kind": 1, "filetype": "mp3", "filetype_desc": "", "size": 2345678, "length": 180123,
                "bitrate": 192, "sample_rate": 44100, "year": 2026, "track_number": 0, "total_tracks": 0,
                "disc_number": 1, "total_discs": 1, "vbr": False, "bookmark": 0, "artist": "Artist",
                "album": "Album", "album_artist": "", "genre": "Genre", "composer": "", "comment": "",
                "category": "", "description": "", "subtitle": "", "show": "", "episode": "", "network": "",
                "keywords": "", "sort_show": "", "show_locale": "", "grouping": "",
                "enclosure": "", "rss": "", "title": "Title", "location": ":iPod_Control:Music:F01:NEW.mp3"}
        base.update(values)
        return base

    def add(database, request, valid=True):
        strings = (request["title"], request["location"], request["artist"], request["album"],
                   request["album_artist"], request["genre"])
        arguments = " ".join(value.encode().hex() or "-" for value in strings)
        facts = (request["kind"], (request["filetype"].encode().hex() or "-"),
                 (request["filetype_desc"].encode().hex() or "-"), request["size"], request["length"],
                 request["bitrate"], request["sample_rate"], request["year"], request["track_number"],
                 request["total_tracks"], request["disc_number"], request["total_discs"], int(request["vbr"]),
                 request["bookmark"])
        tail = " ".join((request[name].encode().hex() or "-") for name in
                        ("composer", "comment", "category", "description", "subtitle", "show", "episode",
                         "network", "keywords", "sort_show", "show_locale", "grouping", "enclosure", "rss"))
        commands.append(f"media-batch {database.hex()} {NOW} 10000 - 1 {arguments} " +
                        " ".join(map(str, facts)) + " " + tail)
        expected.append({"ok": valid})

    def kind_of(request):
        return {1: 0x01, 4: 0x04, 8: 0x08}[request["kind"]]

    def track_info(request, identity):
        return TrackInfo(
            title=request["title"], location=request["location"], size=request["size"], length=request["length"],
            filetype=request["filetype"], bitrate=request["bitrate"], sample_rate=request["sample_rate"],
            vbr=request["vbr"], artist=request["artist"], album=request["album"],
            album_artist=request["album_artist"], genre=request["genre"], composer=request["composer"],
            comment=request["comment"], year=request["year"], track_number=request["track_number"],
            total_tracks=request["total_tracks"], disc_number=request["disc_number"],
            total_discs=request["total_discs"], media_type=kind_of(request),
            podcast_flag=1 if request["kind"] == 4 else 0,
            skip_when_shuffling=request["kind"] != 1, remember_position=request["kind"] != 1,
            bookmark_time=request["bookmark"], filetype_desc=request["filetype_desc"],
            category=request["category"], description=request["description"], subtitle=request["subtitle"],
            show_name=request["show"], episode_id=request["episode"], network_name=request["network"],
            keywords=request["keywords"], sort_show=request["sort_show"], show_locale=request["show_locale"],
            grouping=request["grouping"], podcast_enclosure_url=request["enclosure"],
            podcast_rss_url=request["rss"], album_id=identity["album_id"], artist_id=identity["artist_id"],
            db_track_id=int(identity["persistent_id"]), date_added=NOW)

    def episode(**values):
        base = media(kind=4, title="Episode 1", location=":iPod_Control:Music:F01:EP1.mp3",
                     artist="Host", album="Daily Show", album_artist="", genre="Podcast",
                     category="News", description="First episode", subtitle="Sub", show="Daily Show",
                     episode="ep-1", network="Network", keywords="news", sort_show="Daily Show",
                     show_locale="en", filetype_desc="MPEG audio file",
                     enclosure="https://example.invalid/ep1.mp3", rss="https://example.invalid/feed.xml")
        base.update(values)
        return base

    def book(**values):
        base = media(kind=8, title="Chapter 1", location=":iPod_Control:Music:F02:BOOK.m4b",
                     filetype="m4b", filetype_desc="AAC audio file", artist="Narrator", album="A Book",
                     genre="Audiobook", bookmark=5000)
        base.update(values)
        return base

    versions = (0x19, 0x2D, 0x4F)
    cases = []
    for version in versions:
        source = source_database(version)
        for request, valid in (
                (media(title="Song", artist="Band", album="Record", genre="Rock"), True),
                (episode(), True),
                (episode(title="Episode A", location=":iPod_Control:Music:F03:EPA.m4a", filetype="m4a",
                         filetype_desc="AAC audio file", enclosure="https://example.invalid/epa.m4a"), True),
                (book(), True),
                (episode(title="Bad", location=":iPod_Control:Music:F04:BAD.m4b", filetype="m4b",
                         filetype_desc="AAC audio file"), False),
                (media(title="Bad", rss="https://example.invalid/x"), False),
                (media(title="Bad", location=":iPod_Control:Music:F00:..:EVIL.mp3"), False)):
            add(source, request, valid)
            cases.append((version, request, valid))

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    if os.name == "nt":
        env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
    process = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n",
                             capture_output=True, text=True, encoding="utf-8", env=env, timeout=180, check=False)
    assert process.returncode == 0, process.stderr
    lines = process.stdout.splitlines()
    assert len(lines) == len(expected), (len(lines), len(expected), process.stderr)

    checked = 0
    for index, (line, wanted, case) in enumerate(zip(lines, expected, cases, strict=True)):
        version, request, valid = case
        actual = json.loads(line)
        assert actual.get("ok") is wanted["ok"], (index, actual)
        if not valid:
            assert "error" in actual, (index, actual)
            continue
        checked += 1
        assert actual["consistent"] is True, (index, actual)
        result = bytes.fromhex(actual["encoded"])
        parse_itunesdb(io.BytesIO(result))
        identity = actual["tracks"][0]
        assert identity["kind"] == request["kind"], (index, identity)
        # Independent reference for the complete MHIT record.
        reference_track = write_mhit(track_info(request, identity), identity["track_id"], DB_ID_2,
                                     db_version=version)
        actual_track = next(row for row in records(result, 1)
                            if struct.unpack_from("<I", row, 16)[0] == identity["track_id"])
        assert actual_track == reference_track, (index, "track bytes differ", request["kind"], version)
        # Device categories and the grouped podcast list.
        if request["kind"] == 1:
            assert actual["categories"] == ["500"], (index, actual)
            entries = parts(playlist(result, 5, 500))[2]
            assert [struct.unpack_from("<I", entry, 24)[0] for entry in entries] == [identity["track_id"]]
            assert parts(playlist(result, 5, 501))[2] == []
        elif request["kind"] == 8:
            assert actual["categories"] == ["501"], (index, actual)
            entries = parts(playlist(result, 5, 501))[2]
            assert [struct.unpack_from("<I", entry, 24)[0] for entry in entries] == [identity["track_id"]]
            assert parts(playlist(result, 5, 500))[2] == []
            assert parts(playlist(result, 3, 200))[2] == []
        else:
            assert actual["categories"] == [], (index, actual)
            assert actual["podcast_playlists"] == ["200"], (index, actual)
            entries = parts(playlist(result, 3, 200))[2]
            assert len(entries) >= 2, (index, "podcast list is not grouped")
            header_entry, child = entries[0], entries[1]
            assert struct.unpack_from("<H", header_entry, 16)[0] == 256
            assert struct.unpack_from("<I", header_entry, 24)[0] == 0
            assert text(header_entry, 1) == request["album"]
            assert struct.unpack_from("<I", child, 24)[0] == identity["track_id"]
            assert struct.unpack_from("<I", child, 32)[0] == struct.unpack_from("<I", header_entry, 20)[0]

    print(json.dumps({"ok": True, "media_addition_cases": len(expected),
                      "complete_track_comparison": True, "profiles": list(versions),
                      "kinds": ["music", "podcast", "audiobook"], "device_writes": False}))


if __name__ == "__main__":
    main()
