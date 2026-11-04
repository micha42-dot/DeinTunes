"""Compare native ID3v2/MP4 tag reading with the mutagen-backed Python app.

The files are written by mutagen itself, so this is a cross-check of the native
parser against the library the Python application already uses.
"""

import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))


def main():
    from mutagen.id3 import ID3, APIC, CHAP, PCST, POPM, TALB, TCAT, TCOM, TCON, TDRC, TIT1, TIT2, TPE1, TPE2, TPOS, TRCK, TXXX, WFED

    # Not a decodable image; the reader must keep the stored bytes unchanged.
    cover_bytes = b"\x89PNG\r\n\x1a\ndeintunes-cover-art"

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()

    with tempfile.TemporaryDirectory(prefix="deintunes-tags-") as folder:
        base = Path(folder)
        mp3 = base / "episode.mp3"
        mp3.write_bytes(b"")
        tags = ID3()
        tags.add(TIT2(encoding=3, text="Folge 1 \u2013 Start"))
        tags.add(TPE1(encoding=3, text="Gastgeber"))
        tags.add(TALB(encoding=3, text="Sendung"))
        tags.add(TPE2(encoding=3, text="Gastgeber"))
        tags.add(TCON(encoding=3, text="Podcast"))
        tags.add(TCOM(encoding=3, text="Komponist"))
        tags.add(TIT1(encoding=3, text="Gruppe"))
        tags.add(TRCK(encoding=3, text="3/12"))
        tags.add(TPOS(encoding=3, text="2/2"))
        tags.add(TDRC(encoding=3, text="2026-02-03"))
        tags.add(TCAT(encoding=3, text="Nachrichten"))
        tags.add(TXXX(encoding=3, desc="SHOW", text="T\u00e4gliche Sendung"))
        tags.add(TXXX(encoding=3, desc="DESCRIPTION", text="Erste Folge"))
        tags.add(TXXX(encoding=3, desc="EPISODE_ID", text="ep-1"))
        tags.add(TXXX(encoding=3, desc="NETWORK", text="Netzwerk"))
        tags.add(TXXX(encoding=3, desc="SORT_SHOW", text="Taegliche Sendung"))
        tags.add(PCST())
        tags.add(WFED(url="https://example.invalid/feed.xml"))
        tags.add(CHAP(element_id="c1", start_time=0, end_time=60000,
                      sub_frames=[TIT2(encoding=3, text="Kapitel 1")]))
        tags.add(CHAP(element_id="c2", start_time=60000, end_time=120000,
                      sub_frames=[TIT2(encoding=3, text="Kapitel 2")]))
        tags.add(APIC(encoding=3, mime="image/png", type=3, desc="", data=cover_bytes))
        tags.add(POPM(email="user@example.invalid", rating=196, count=7))
        tags.save(mp3, v2_version=4)

        # Two chapters at the same start position are implausible: the retained
        # reader drops the whole timeline, and so must the native reader.
        duplicate = base / "duplicate.mp3"
        duplicate.write_bytes(b"")
        doubled = ID3()
        doubled.add(CHAP(element_id="d1", start_time=0, end_time=1000,
                         sub_frames=[TIT2(encoding=3, text="Eins")]))
        doubled.add(CHAP(element_id="d2", start_time=0, end_time=2000,
                         sub_frames=[TIT2(encoding=3, text="Zwei")]))
        doubled.save(duplicate, v2_version=4)

        # ID3v2.3 uses the non-syncsafe frame size and UTF-16 text frames.
        legacy = base / "legacy.mp3"
        legacy.write_bytes(b"")
        old = ID3()
        old.add(TIT2(encoding=1, text="Alter Titel \u00e4"))
        old.add(TPE1(encoding=1, text="K\u00fcnstler"))
        old.add(TALB(encoding=1, text="Album"))
        old.add(TRCK(encoding=1, text="7"))
        old.add(TDRC(encoding=1, text="1999"))
        old.save(legacy, v2_version=3)

        commands, expected = [], []
        for path, values in (
            (mp3, {"title": "Folge 1 \u2013 Start", "artist": "Gastgeber", "album": "Sendung",
                   "album_artist": "Gastgeber", "genre": "Podcast", "composer": "Komponist",
                   "grouping": "Gruppe", "year": 2026, "track_number": 3, "total_tracks": 12,
                   "disc_number": 2, "total_discs": 2, "category": "Nachrichten",
                   "show_name": "T\u00e4gliche Sendung", "description": "Erste Folge",
                   "episode_id": "ep-1", "network_name": "Netzwerk", "sort_show": "Taegliche Sendung",
                   "podcast_rss_url": "https://example.invalid/feed.xml",
                   "chapters": [{"start_ms": 0, "title": "Kapitel 1"},
                                {"start_ms": 60000, "title": "Kapitel 2"}],
                   "chapter_count": 2,
                   "cover_art_mime": "image/png", "cover_art_size": len(cover_bytes),
                   "cover_art_hex": cover_bytes.hex(),
                   "has_rating": True, "rating": 196, "rating_counter": 7, "tv_season": 0,
                   "is_podcast": True, "is_audiobook": False, "profile": "ID3v2.4"}),
            (legacy, {"title": "Alter Titel \u00e4", "artist": "K\u00fcnstler", "album": "Album",
                      "year": 1999, "track_number": 7, "total_tracks": 0,
                      "cover_art_mime": "", "cover_art_size": 0, "cover_art_hex": "",
                      "has_rating": False, "rating": 0, "rating_counter": 0,
                      "is_podcast": False, "profile": "ID3v2.3"}),
            (duplicate, {"chapters": [], "chapter_count": 0, "profile": "ID3v2.4 duplicate"}),
        ):
            commands.append("media-tags " + str(path).encode().hex())
            wanted = {key: value for key, value in values.items() if key != "profile"}
            expected.append((values["profile"], wanted))

        env = dict(os.environ)
        env.pop("PYTHONPATH", None)
        if os.name == "nt":
            env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
        process = subprocess.run([str(args.executable.resolve(strict=True))], input="\n".join(commands) + "\n",
                                 capture_output=True, text=True, encoding="utf-8", env=env, timeout=120, check=False)
        assert process.returncode == 0, process.stderr
        lines = process.stdout.splitlines()
        assert len(lines) == len(expected), (len(lines), len(expected), process.stderr)
        for index, (line, (profile, wanted)) in enumerate(zip(lines, expected, strict=True)):
            actual = json.loads(line)
            assert actual.get("ok") is True, (index, profile, actual)
            for key, value in wanted.items():
                assert actual.get(key) == value, (index, profile, key, actual.get(key), value)

    print(json.dumps({"ok": True, "tag_cases": 3, "reference": "mutagen",
                      "profiles": ["ID3v2.4", "ID3v2.3", "ID3v2.4 duplicate"],
                      "cover_art": "APIC compared byte for byte", "rating": "POPM compared raw",
                      "note": "MP4 ilst/chpl/covr/tvsn are covered by the native atom test",
                      "device_writes": False}))


if __name__ == "__main__":
    main()
