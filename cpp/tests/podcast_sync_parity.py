"""Compare the device reconciliation with the retained PodcastTrackMatcher.

Both sides receive the same feed and the same device tracks and must end up with
the same episode state: status, track link, playback history, listened override
and download path. Local file existence is supplied instead of touched.
"""

import argparse
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

FEED_URL = "https://example.invalid/feed.xml"


def episode(guid, title, url="", **extra):
    base = {"guid": guid, "title": title, "audio_url": url, "status": "not_downloaded",
            "downloaded_path": "", "ipod_db_track_id": 0, "play_count": 0, "last_played": 0,
            "listened_override": None}
    base.update(extra)
    return base


def track(track_id, title="", album="", enclosure="", media_type=4, play_count=0,
          recent_play_count=0, last_played=0):
    return {"track_id": track_id, "media_type": media_type, "title": title, "album": album,
            "enclosure_url": enclosure, "play_count": play_count,
            "recent_play_count": recent_play_count, "last_played": last_played}


def cases(downloaded: str):
    """The matrix; `downloaded` is a real file that exists on disk."""
    return [
        ("enclosure-match", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3")],
         [track(7, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 5, 0, 1700000000)], []),
        ("enclosure-match-stored-ahead", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3", status="on_ipod",
                  ipod_db_track_id=7, play_count=9, last_played=1800000000)],
         [track(7, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 2, 0, 1700000000)], []),
        ("title-album-fallback", "SENDUNG",
         [episode("e9", "FOLGE 9", "https://example.invalid/elsewhere.mp3")],
         [track(11, "Folge 9", "sendung")], []),
        ("title-album-unicode", "Grüße Show",
         [episode("e-ü", "ÉPISODE Ü", "https://example.invalid/x.mp3")],
         [track(12, "épisode ü", "GRÜSSE SHOW")], []),
        ("music-track-ignored", "Sendung",
         [episode("e2", "Folge 2", "https://example.invalid/ep-2.mp3")],
         [track(13, "Folge 2", "Sendung", "https://example.invalid/ep-2.mp3", media_type=1)], []),
        ("different-album", "Sendung",
         [episode("e3", "Folge 3", "https://example.invalid/ep-3.mp3")],
         [track(14, "Folge 3", "Andere Sendung")], []),
        ("negative-override", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3", listened_override=False,
                  play_count=1)],
         [track(7, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 9, 0, 1700000000)], []),
        ("recent-play-clears-override", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3", listened_override=False)],
         [track(7, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 9, 3, 1700000000)], []),
        ("positive-override", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3", listened_override=True)],
         [track(7, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 9, 0, 1700000000)], []),
        ("stale-link-file-kept", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3", status="on_ipod",
                  ipod_db_track_id=5, downloaded_path=downloaded)], [], [downloaded]),
        ("stale-link-file-gone", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3", status="downloaded",
                  downloaded_path=downloaded + ".gone")], [], [downloaded]),
        ("downloading-kept", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3", status="downloading",
                  downloaded_path=downloaded + ".partial")], [], []),
        ("already-reconciled", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3", status="on_ipod",
                  ipod_db_track_id=7, play_count=5, last_played=1700000000)],
         [track(7, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 5, 0, 1700000000)], []),
        ("mixed-feed", "Sendung",
         [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3"),
          episode("e2", "Folge 2", "https://example.invalid/ep-2.mp3", status="downloaded",
                  downloaded_path=downloaded),
          episode("e3", "Folge 3", "https://example.invalid/ep-3.mp3", status="on_ipod",
                  ipod_db_track_id=99),
          episode("e4", "", "https://example.invalid/ep-4.mp3")],
         [track(7, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 1, 0, 1690000000),
          track(8, "Folge 3", "Sendung")], [downloaded]),
        ("no-tracks", "Sendung", [episode("e1", "Folge 1", "https://example.invalid/ep-1.mp3")], [], []),
    ]


def reference_tracks(entries):
    """The track shape the retained matcher indexes."""
    return [{"media_type": entry["media_type"], "Title": entry["title"], "Album": entry["album"],
             "Podcast Enclosure URL": entry["enclosure_url"], "db_track_id": entry["track_id"],
             "play_count_1": entry["play_count"], "recent_playcount": entry["recent_play_count"],
             "last_played": entry["last_played"]} for entry in entries]


def main():
    from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed
    from iopenpod.podcasts.podcast_sync import PodcastTrackMatcher

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)

    with tempfile.TemporaryDirectory(prefix="deintunes-podsync-") as folder:
        downloaded = str(Path(folder) / "ep.mp3")
        Path(downloaded).write_bytes(b"audio")
        matrix = cases(downloaded)

        requests, expected = [], []
        for name, title, episodes, tracks, existing in matrix:
            requests.append(json.dumps({"feed_title": title, "episodes": episodes, "tracks": tracks,
                                        "existing_paths": existing}, ensure_ascii=False))
            feed = PodcastFeed(feed_url=FEED_URL, title=title,
                               episodes=[PodcastEpisode(**fields) for fields in episodes])
            changed = PodcastTrackMatcher(reference_tracks(tracks)).match_feed(feed)
            expected.append((name, changed, [{
                "guid": entry.guid, "status": entry.status, "downloaded_path": entry.downloaded_path,
                "ipod_db_track_id": entry.ipod_db_track_id, "play_count": entry.play_count,
                "last_played": entry.last_played, "listened_override": entry.listened_override,
            } for entry in feed.episodes]))

        env = dict(os.environ)
        env.pop("PYTHONPATH", None)  # the probe links Qt, so PATH stays inherited
        run = subprocess.run([str(executable), "--probe"], input="\n".join(requests) + "\n",
                             capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
        assert run.returncode == 0, run.stderr
        lines = [line for line in run.stdout.splitlines() if line.strip()]
        assert len(lines) == len(expected), (len(lines), len(expected), run.stderr)

        for (name, changed, episodes), line in zip(expected, lines, strict=True):
            native = json.loads(line)
            assert native["changed"] is changed, (name, "changed", native["changed"], changed)
            assert len(native["episodes"]) == len(episodes), (name, native["episodes"])
            for wanted, actual in zip(episodes, native["episodes"], strict=True):
                for key, value in wanted.items():
                    assert actual[key] == value, (name, wanted["guid"], key, actual[key], value)

    print(json.dumps({"ok": True, "cases": len(matrix), "reference": "PodcastTrackMatcher",
                      "fields": ["status", "ipod_db_track_id", "play_count", "last_played",
                                 "listened_override", "downloaded_path"],
                      "device_writes": False}))


if __name__ == "__main__":
    main()
