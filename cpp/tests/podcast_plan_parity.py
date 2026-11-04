"""Compare the slot planning with the retained build_podcast_managed_plan.

Both sides receive the same feeds and device tracks and must decide the same
additions and removals, in the same order, with the same byte accounting.
The PC-track builder is replaced by a lightweight stub on the Python side: this
comparison is about the decisions, not about reading audio files.
"""

import argparse
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "native/src"))

NOW = 1_700_000_000


def episode(guid, pub_date, size=100, status="not_downloaded", track_id=0, override=None, url=True):
    return {"guid": guid, "pub_date": pub_date, "size_bytes": size, "status": status,
            "ipod_db_track_id": track_id, "listened_override": override, "url": url}


def track(track_id, guid, size=100, date_added=NOW - 3600, media_type=4, play_count=0):
    return {"track_id": track_id, "media_type": media_type, "title": guid, "album": "Sendung",
            "enclosure_url": f"https://example.invalid/{guid}.mp3", "play_count": play_count,
            "recent_play_count": 0, "size_bytes": size, "date_added": date_added}


def feed(episodes, slots=2, fill_mode="newest", clear_method="remove", listened=False,
         older_than="never"):
    return {"title": "Sendung", "slots": slots, "fill_mode": fill_mode,
            "clear_method": clear_method, "clear_when_listened": listened,
            "clear_older_than": older_than, "episodes": episodes}


def on_ipod(entry, track_id):
    entry["status"] = "on_ipod"
    entry["ipod_db_track_id"] = track_id
    return entry


def cases():
    newest_rotate = feed([episode("a", 100), episode("b", 300), episode("c", 200), episode("d", 400)], 2)
    on_ipod(newest_rotate["episodes"][0], 11)
    on_ipod(newest_rotate["episodes"][2], 13)

    listened = feed([episode("a", 100), episode("b", 200)], 2, listened=True)
    on_ipod(listened["episodes"][1], 12)

    override = feed([episode("a", 100), episode("b", 200)], 2, listened=True)
    on_ipod(override["episodes"][1], 12)
    override["episodes"][1]["listened_override"] = False

    next_replace = feed([episode("a", 100), episode("b", 200), episode("c", 300), episode("d", 400)],
                        2, "next", "replace", listened=True)
    on_ipod(next_replace["episodes"][1], 12)

    next_remove = feed([episode("a", 100), episode("b", 200), episode("c", 300)], 2, "next", "remove",
                       listened=True)
    on_ipod(next_remove["episodes"][1], 12)

    aged = feed([episode("a", 100), episode("b", 200)], 2, "next", "remove", older_than="1_day")
    on_ipod(aged["episodes"][0], 11)

    duplicated = feed([episode("a", 100), episode("a", 300), episode("b", 200)], 2)

    return [
        ("newest-fresh", [feed([episode("a", 100), episode("b", 300), episode("c", 200)], 2)], []),
        ("newest-rotate", [newest_rotate], [track(11, "a"), track(13, "c")]),
        ("newest-over-budget", [feed([episode("a", 100), episode("b", 200)], 1, clear_method="replace")],
         [track(11, "a"), {**track(12, "b"), "track_id": 12}]),
        ("newest-listen-skip", [listened], [{**track(12, "b"), "play_count": 3}]),
        ("listened-override-keep", [override], [{**track(12, "b"), "play_count": 3}]),
        ("newest-remove-mode", [feed([episode("a", 100), episode("b", 300), episode("c", 200)], 1)],
         [{**track(12, "b"), "track_id": 12}, {**track(13, "c"), "track_id": 13}]),
        ("next-replace", [next_replace], [{**track(12, "b"), "play_count": 1}]),
        ("next-replace-no-successor",
         [feed([episode("a", 100), episode("b", 200)], 2, "next", "replace", listened=True)],
         [{**track(12, "b"), "play_count": 1}]),
        ("next-remove", [next_remove], [{**track(12, "b"), "play_count": 1}]),
        ("age-clear", [aged], [{**track(11, "a"), "date_added": NOW - 3 * 86400}]),
        ("age-never", [feed([episode("a", 100)], 2, "next", "remove")],
         [{**track(11, "a"), "date_added": NOW - 3 * 86400}]),
        ("age-unknown", [feed([episode("a", 100)], 2, "next", "remove", older_than="bogus")],
         [{**track(11, "a"), "date_added": NOW - 3 * 86400}]),
        ("multi-feed", [feed([episode("a", 100), episode("b", 300)], 1),
                        feed([episode("x", 100), episode("y", 400)], 1)], []),
        ("duplicate-guid", [duplicated], []),
        ("no-url", [feed([episode("a", 100, url=False), episode("b", 200)], 2)], []),
        ("zero-slots", [feed([episode("a", 100), episode("b", 200)], 0)], []),
        ("subscribed-empty", [feed([], 2)], []),
    ]


class StubTrack:
    """Stands in for the PC track so no audio file has to be read."""

    def __init__(self, size, guid):
        self.size = size
        self.guid = guid


class FixedTime:
    @staticmethod
    def time():
        return NOW


def reference_plan(case_feeds, case_tracks):
    import iopenpod.podcasts.podcast_sync as sync
    from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed

    feeds = []
    for entry in case_feeds:
        episodes = []
        for fields in entry["episodes"]:
            episodes.append(PodcastEpisode(
                guid=fields["guid"], title=fields["guid"],
                audio_url=f"https://example.invalid/{fields['guid']}.mp3" if fields["url"] else "",
                pub_date=fields["pub_date"], size_bytes=fields["size_bytes"], status=fields["status"],
                ipod_db_track_id=fields["ipod_db_track_id"],
                listened_override=fields["listened_override"]))
        feeds.append(PodcastFeed(
            feed_url="https://example.invalid/feed.xml", title=entry["title"],
            episode_slots=entry["slots"], fill_mode=entry["fill_mode"],
            clear_method=entry["clear_method"], clear_when_listened=entry["clear_when_listened"],
            clear_older_than=entry["clear_older_than"], episodes=episodes))

    tracks = [{"media_type": entry["media_type"], "Title": entry["title"],
               "Album": entry["album"], "Podcast Enclosure URL": entry["enclosure_url"],
               "db_track_id": entry["track_id"], "play_count_1": entry["play_count"],
               "recent_playcount": entry["recent_play_count"], "size": entry["size_bytes"],
               "date_added": entry["date_added"]} for entry in case_tracks]

    saved_track_builder, saved_time = sync.episode_to_pc_track, sync.time
    sync.episode_to_pc_track = lambda episode, feed=None, store=None: StubTrack(
        getattr(episode, "size_bytes", 0), episode.guid)
    sync.time = FixedTime
    try:
        plan = sync.build_podcast_managed_plan(feeds, tracks)
    finally:
        sync.episode_to_pc_track, sync.time = saved_track_builder, saved_time
    return {"add": [item.pc_track.guid for item in plan.to_add],
            "remove": [item.db_track_id for item in plan.to_remove],
            "bytes_to_add": plan.storage.bytes_to_add,
            "bytes_to_remove": plan.storage.bytes_to_remove}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)

    matrix = cases()
    requests, expected = [], []
    for name, feeds, tracks in matrix:
        requests.append(json.dumps({"now": NOW, "feeds": feeds, "tracks": tracks},
                                   ensure_ascii=False))
        expected.append((name, reference_plan(feeds, tracks)))

    env = dict(os.environ)
    env.pop("PYTHONPATH", None)  # the probe links Qt, so PATH stays inherited
    run = subprocess.run([str(executable), "--probe"], input="\n".join(requests) + "\n",
                         capture_output=True, text=True, encoding="utf-8", env=env, timeout=180)
    assert run.returncode == 0, run.stderr
    lines = [line for line in run.stdout.splitlines() if line.strip()]
    assert len(lines) == len(expected), (len(lines), len(expected), run.stderr)

    for (name, wanted), line in zip(expected, lines, strict=True):
        native = json.loads(line)
        for key in ("add", "remove", "bytes_to_add", "bytes_to_remove"):
            assert native[key] == wanted[key], (name, key, native[key], wanted[key])

    print(json.dumps({"ok": True, "cases": len(matrix), "reference": "build_podcast_managed_plan",
                      "fields": ["add", "remove", "bytes_to_add", "bytes_to_remove"],
                      "device_writes": False}))


if __name__ == "__main__":
    main()
