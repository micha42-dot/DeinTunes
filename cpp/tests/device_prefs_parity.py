"""Compare the native iTunesPrefs reader/writer with the retained Python one.

The C++ harness dumps the parsed frpd state and applies the protective settings
to the same device trees; the Python reference must read identical fields and
its own byte recipe must produce the same file byte for byte.
"""

import argparse
import json
import os
import plistlib
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

ID_A = bytes(range(0x11, 0x19))
ID_B = bytes([0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x01, 0x02])
HISTORY_START = 384
BLOCK = 128


def fixture_prefs(sync_mode=1, auto_open=1, setup_done=0, library_id=ID_A, size=1232):
    buf = bytearray(size)
    buf[0:4] = b"frpd"
    buf[8] = setup_done
    buf[9] = auto_open
    buf[10] = sync_mode
    buf[11] = 0x01
    buf[12:20] = library_id
    if size > 31:
        buf[31] = 0x01
    if size > 34:
        buf[34] = 0x01
    return buf


def put_string(buf, offset, value):
    encoded = value.encode("utf-8")[:63]
    buf[offset:offset + 64] = encoded.ljust(64, b"\x00")


def expected_protected(existing, library_id, user, host):
    """The exact byte recipe of sync/itunes_prefs.py protect_from_itunes()."""
    from iopenpod.sync.itunes_prefs import (
        _MAGIC,
        _OFF_AUTO_OPEN,
        _OFF_ENABLE_DISK,
        _OFF_LIBRARY_ID,
        _OFF_SETUP_DONE,
        _OFF_SYNC_MODE,
        _write_padded_string,
    )

    if len(existing) >= 32 and existing[:4] == _MAGIC:
        buf = bytearray(existing)
    else:
        buf = bytearray(1232)
        buf[:4] = _MAGIC
    buf[_OFF_SYNC_MODE] = 0x00
    buf[_OFF_AUTO_OPEN] = 0x00
    buf[_OFF_SETUP_DONE] = 0x01
    buf[_OFF_ENABLE_DISK] = 0x01
    buf[_OFF_LIBRARY_ID:_OFF_LIBRARY_ID + 8] = library_id
    if len(buf) < HISTORY_START + BLOCK:
        buf.extend(b"\x00" * (HISTORY_START + BLOCK - len(buf)))
    _write_padded_string(buf, HISTORY_START, user, 64)
    _write_padded_string(buf, HISTORY_START + 64, host, 64)
    return bytes(buf)


STANDARD_ARRAYS = (
    "AudiobookPlaylistIDs", "AudiobookTrackIDs", "MoviePlaylistIDs", "MovieTrackIDs",
    "MusicAlbumIDs", "MusicArtistIDs", "MusicGenreNames", "MusicPlaylistIDs",
    "MusicTrackIDs", "PodcastChannelIDs", "PodcastPlaylistIDs", "PodcastTrackIDs",
    "TVShowAlbumIDs", "TVShowNames", "TVShowPlaylistIDs", "TVShowTrackIDs",
)

# A plist as iTunes leaves it behind: foreign keys, an existing array, data and
# an old totals dictionary that has to be replaced.
EXISTING_PLIST = (
    '<?xml version="1.0" encoding="UTF-8"?>\n'
    '<plist version="1.0">\n<dict>\n'
    '\t<key>EstimatedDeviceTotals</key>\n\t<dict>\n'
    '\t\t<key>totalDiskBytes</key>\n\t\t<integer>1</integer>\n\t</dict>\n'
    '\t<key>MusicFolderLocation</key>\n\t<string>iPod_Control/Music</string>\n'
    '\t<key>MusicTrackIDs</key>\n\t<array>\n\t\t<integer>7</integer>\n\t\t<integer>8</integer>\n\t</array>\n'
    '\t<key>SetupData</key>\n\t<data>AAEC</data>\n'
    '\t<key>Version</key>\n\t<integer>42</integer>\n'
    '</dict>\n</plist>\n'
)

TOTALS_INPUT = {
    "track_count": 12,
    "music_bytes": 4000000,
    "music_seconds": 3600,
    "video_tracks": 2,
    "video_bytes": 900000,
    "video_seconds": 1800,
    "podcast_tracks": 1,
    "podcast_bytes": 100000,
    "podcast_seconds": 600,
    "audiobook_tracks": 3,
    "audiobook_bytes": 300000,
    "audiobook_seconds": 900,
    "tv_show_tracks": 4,
    "tv_show_bytes": 400000,
    "tv_show_seconds": 1200,
    "music_video_tracks": 5,
    "music_video_bytes": 500000,
    "music_video_seconds": 1500,
    "photos": 7,
    "photo_bytes": 700000,
    "supports_photos": 0,
    "supports_videos": 1,
    "disk_total": 30000000000,
    "disk_free": 12345678901,
}


def reference_plist(existing: str, binary: bytes, values: dict) -> bytes:
    """plistlib bytes of protect_from_itunes() for explicit inputs."""
    import io
    import plistlib
    import shutil

    from iopenpod.sync.itunes_prefs import _build_device_totals

    class Usage:
        total = values["disk_total"]
        free = values["disk_free"]

    original = shutil.disk_usage
    shutil.disk_usage = lambda path: Usage()
    try:
        totals = _build_device_totals(
            "X:/ipod",
            values["track_count"], values["music_bytes"], values["music_seconds"],
            video_tracks=values["video_tracks"], video_bytes=values["video_bytes"],
            video_seconds=values["video_seconds"],
            podcast_tracks=values["podcast_tracks"], podcast_bytes=values["podcast_bytes"],
            podcast_seconds=values["podcast_seconds"],
            audiobook_tracks=values["audiobook_tracks"], audiobook_bytes=values["audiobook_bytes"],
            audiobook_seconds=values["audiobook_seconds"],
            tv_show_tracks=values["tv_show_tracks"], tv_show_bytes=values["tv_show_bytes"],
            tv_show_seconds=values["tv_show_seconds"],
            music_video_tracks=values["music_video_tracks"], music_video_bytes=values["music_video_bytes"],
            music_video_seconds=values["music_video_seconds"],
            total_photos=values["photos"], total_photo_bytes=values["photo_bytes"],
            supports_photos=bool(values["supports_photos"]),
            supports_videos=bool(values["supports_videos"]),
        )
    finally:
        shutil.disk_usage = original

    document = plistlib.loads(existing.encode("utf-8")) if existing else {}
    document["iPodPrefs"] = binary
    document["EstimatedDeviceTotals"] = totals
    for key in STANDARD_ARRAYS:
        document.setdefault(key, [])
    buffer = io.BytesIO()
    plistlib.dump(document, buffer, fmt=plistlib.FMT_XML)
    return buffer.getvalue()


def main():
    from iopenpod.sync.itunes_prefs import _parse_plist, read_prefs

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = str(args.executable.resolve(strict=True))

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)
    checks = 0

    def run(*arguments):
        result = subprocess.run([executable, *map(str, arguments)],
                                capture_output=True, text=True, encoding="utf-8", env=env,
                                timeout=120)
        assert result.returncode == 0, (result.stdout, result.stderr)
        return json.loads(result.stdout)

    with tempfile.TemporaryDirectory(prefix="deintunes-prefs-") as folder:
        base = Path(folder)

        # ── Scenario 1: existing file with flags, id, history and an unknown byte. ──
        root = base / "existing"
        itunes = root / "iPod_Control" / "iTunes"
        itunes.mkdir(parents=True)
        (itunes / "iTunesDB").write_bytes(b"mhbd" + bytes(0x4C))
        prefs_bytes = fixture_prefs()
        prefs_bytes[40] = 0xAB
        put_string(prefs_bytes, HISTORY_START, "alice")
        put_string(prefs_bytes, HISTORY_START + 64, "mac")
        put_string(prefs_bytes, 512, "olduser")
        (itunes / "iTunesPrefs").write_bytes(prefs_bytes)

        reference = read_prefs(root)
        native = run("--prefs-dump", root)
        assert native["valid"] is True, native
        for key in ("setup_done", "auto_open", "sync_mode_auto", "sync_entire_library",
                    "enable_disk_use", "checked_only"):
            assert native[key] == getattr(reference, key), (key, native)
        assert native["library_id"] == reference.library_link_id.hex(), native
        assert native["history"] == [[e.username, e.hostname] for e in reference.sync_history], native
        assert native["history"][0] == ["alice", "mac"], native
        checks += 6

        expected = expected_protected(bytes(prefs_bytes), ID_A, "bob", "pc")
        written = run("--prefs-protect", root, "bob", "pc")
        actual = (itunes / "iTunesPrefs").read_bytes()
        assert actual == expected, (len(actual), len(expected))
        assert written["library_id"] == ID_A.hex() and written["history"][0] == ["bob", "pc"], written
        assert actual[40] == 0xAB, "An unknown byte was rewritten"
        assert actual[512:520] == b"olduser\x00", "A trailing history block was lost"
        reread = read_prefs(root)
        assert reread.sync_mode_auto is False and reread.auto_open is False and reread.setup_done, reread
        assert reread.sync_history[0].username == "bob", reread.sync_history
        checks += 3

        # ── Scenario 2: no prefs file; the id comes from the database. ──
        root = base / "fresh"
        itunes = root / "iPod_Control" / "iTunes"
        itunes.mkdir(parents=True)
        database = bytearray(0x50)
        database[0:4] = b"mhbd"
        database[0x48:0x50] = ID_B
        (itunes / "iTunesDB").write_bytes(bytes(database))
        written = run("--prefs-protect", root, "carol", "laptop")
        actual = (itunes / "iTunesPrefs").read_bytes()
        assert actual == expected_protected(b"", ID_B, "carol", "laptop"), len(actual)
        assert len(actual) == 1232, len(actual)
        assert written["library_id"] == ID_B.hex() and written["valid"] is True, written
        assert read_prefs(root).library_link_id == ID_B
        checks += 3

        # ── Scenario 3: a foreign file becomes a fresh frpd buffer. ──
        root = base / "foreign"
        itunes = root / "iPod_Control" / "iTunes"
        itunes.mkdir(parents=True)
        (itunes / "iTunesDB").write_bytes(bytes(database))
        foreign = b"XXXX" + bytes(1228)
        (itunes / "iTunesPrefs").write_bytes(foreign)
        assert run("--prefs-dump", root)["valid"] is False
        written = run("--prefs-protect", root, "dave", "desktop")
        actual = (itunes / "iTunesPrefs").read_bytes()
        assert actual == expected_protected(foreign, ID_B, "dave", "desktop"), len(actual)
        assert actual[0:4] == b"frpd" and written["library_id"] == ID_B.hex(), written
        checks += 3

        # ── Scenario 4: the plist bytes for explicit totals inputs. ──
        binary = bytes(fixture_prefs())
        binary_path = base / "binary.bin"
        binary_path.write_bytes(binary)
        inputs_file = base / "inputs.txt"
        inputs_file.write_text(
            "\n".join([f"binary={binary_path}"] +
                      [f"{key}={value}" for key, value in TOTALS_INPUT.items()]) + "\n",
            encoding="utf-8")
        built = base / "built.plist"
        result = run("--prefs-plist", inputs_file, built)
        actual = built.read_bytes()
        expected = reference_plist("", binary, TOTALS_INPUT)
        assert actual == expected, (len(actual), len(expected))
        assert result["bytes"] == len(expected), result
        checks += 2

        # ── Scenario 5: an existing plist keeps its foreign keys, byte-exact. ──
        existing_path = base / "existing.plist"
        existing_path.write_text(EXISTING_PLIST, encoding="utf-8")
        inputs_file.write_text(
            "\n".join([f"binary={binary_path}", f"existing={existing_path}"] +
                      [f"{key}={value}" for key, value in TOTALS_INPUT.items()]) + "\n",
            encoding="utf-8")
        rebuilt = base / "rebuilt.plist"
        run("--prefs-plist", inputs_file, rebuilt)
        actual = rebuilt.read_bytes()
        expected = reference_plist(EXISTING_PLIST, binary, TOTALS_INPUT)
        assert actual == expected, (actual[:400], expected[:400])
        loaded = plistlib.loads(actual)
        assert loaded["MusicFolderLocation"] == "iPod_Control/Music", loaded.keys()
        assert loaded["MusicTrackIDs"] == [7, 8] and loaded["Version"] == 42, loaded.keys()
        assert loaded["iPodPrefs"] == binary, "The embedded binary differs"
        checks += 4

        # ── Scenario 6: the read totals match _parse_plist field by field. ──
        root = base / "totals"
        itunes = root / "iPod_Control" / "iTunes"
        itunes.mkdir(parents=True)
        (itunes / "iTunesPrefs.plist").write_bytes(expected)
        native = run("--prefs-totals", root)
        totals = _parse_plist(plistlib.loads(expected))
        assert totals is not None and native is not None, native
        reference_values = {
            "total_disk_bytes": totals.total_disk_bytes,
            "free_disk_bytes": totals.free_disk_bytes,
            "other_disk_bytes": totals.other_disk_bytes,
            "total_music_tracks": totals.total_music_tracks,
            "total_music_bytes": totals.total_music_bytes,
            "total_music_seconds": totals.total_music_seconds,
            "total_audio_tracks": totals.total_audio_tracks,
            "total_audio_bytes": totals.total_audio_bytes,
            "total_audio_seconds": totals.total_audio_seconds,
            "total_video_tracks": totals.total_video_tracks,
            "total_video_bytes": totals.total_video_bytes,
            "total_podcast_tracks": totals.total_podcast_tracks,
            "total_podcast_bytes": totals.total_podcast_bytes,
            "total_photos": totals.total_photos,
            "total_photo_bytes": totals.total_photo_bytes,
            "supports_audio": totals.supports_audio,
            "supports_video": totals.supports_video,
            "supports_photos": totals.supports_photos,
            "supports_games": totals.supports_games,
            "used_bytes": totals.used_bytes,
        }
        for key, value in reference_values.items():
            assert native[key] == value, (key, native[key], value)
        assert abs(native["music_pct"] - totals.music_pct) < 1e-6, native["music_pct"]
        checks += len(reference_values) + 1

        # ── Scenario 7: protect writes the plist next to the binary. ──
        root = base / "embedded"
        itunes = root / "iPod_Control" / "iTunes"
        itunes.mkdir(parents=True)
        (itunes / "iTunesDB").write_bytes(bytes(database))
        run("--prefs-protect", root, "erin", "tablet")
        written_prefs = (itunes / "iTunesPrefs").read_bytes()
        embedded = plistlib.loads((itunes / "iTunesPrefs.plist").read_bytes())
        assert embedded["iPodPrefs"] == written_prefs, "The plist embeds another binary"
        assert embedded["EstimatedDeviceTotals"]["totalDiskBytes"] > 0, embedded["EstimatedDeviceTotals"]
        assert all(embedded[key] == [] for key in STANDARD_ARRAYS), "A standard array is missing"
        checks += 3

    print(json.dumps({"ok": True, "checks": checks, "reference": "itunes_prefs.read_prefs",
                      "byte_recipe": "protect_from_itunes", "totals": "_build_device_totals",
                      "device_writes": False}))


if __name__ == "__main__":
    main()

