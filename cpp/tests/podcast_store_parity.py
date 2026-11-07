"""Two-way check of the podcast subscription document.

Python writes the document the retained store produces and the native reader
must return the same feeds; the native writer's document must load through the
retained models unchanged.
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


def store_path(root: Path) -> Path:
    return root / "iPod_Control" / "iOpenPodPodcasts" / "subscriptions.json"


def run(executable: Path, *arguments) -> str:
    env = dict(os.environ)
    env.pop("PYTHONPATH", None)  # the probe links Qt, so PATH stays inherited
    result = subprocess.run([str(executable), *map(str, arguments)], capture_output=True,
                            text=True, encoding="utf-8", env=env, timeout=180)
    assert result.returncode == 0, result.stderr
    return result.stdout


def main():
    from iopenpod.podcasts.models import (
        STATUS_DOWNLOADED,
        STATUS_NOT_DOWNLOADED,
        STATUS_ON_IPOD,
        PodcastEpisode,
        PodcastFeed,
    )

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--executable", required=True, type=Path)
    args = parser.parse_args()
    executable = args.executable.resolve(strict=True)

    with tempfile.TemporaryDirectory(prefix="deintunes-podstore-") as folder:
        root = Path(folder) / "ipod"

        # ── Python writes, the native reader must agree ───────────────────
        python_feed = PodcastFeed(
            feed_url="https://example.invalid/python.xml",
            title="Python Sendung",
            author="Autorin",
            artwork_url="https://example.invalid/cover.png?png",
            artwork_path="C:/cache/cover.png",
            category="Technik",
            language="de-at",
            last_refreshed=1760000000.0,
            episode_slots=4,
            fill_mode="next",
            clear_when_listened=True,
            clear_older_than="1_month",
            clear_method="replace",
            episodes=[
                PodcastEpisode(guid="p-1", title="Folge A", audio_url="https://example.invalid/a.mp3",
                               pub_date=1750000000.0, duration_seconds=1200, status=STATUS_DOWNLOADED,
                               downloaded_path="C:/cache/a.mp3", play_count=3, last_played=1750000100),
                PodcastEpisode(guid="p-2", title="Folge B", audio_url="https://example.invalid/b.mp3",
                               pub_date=1750000200.0, duration_seconds=60, status=STATUS_ON_IPOD,
                               ipod_db_track_id=42, listened_override=False),
                PodcastEpisode(guid="p-3", title="Folge C", audio_url="https://example.invalid/c.mp3",
                               status=STATUS_NOT_DOWNLOADED),
            ],
        )
        document = {"version": 1, "feeds": [python_feed.to_dict()]}
        store_path(root).parent.mkdir(parents=True, exist_ok=True)
        store_path(root).write_text(json.dumps(document, indent=2, ensure_ascii=False), encoding="utf-8")

        loaded = json.loads(run(executable, "--load", root))
        assert loaded["version"] == 1 and len(loaded["feeds"]) == 1, loaded
        native_feed = loaded["feeds"][0]
        # The stored subset holds only stateful episodes, in both directions.
        assert len(native_feed["episodes"]) == 2, native_feed["episodes"]
        for key in ("feed_url", "title", "author", "artwork_url", "artwork_path", "category", "language",
                    "last_refreshed", "episode_slots", "fill_mode", "clear_when_listened",
                    "clear_older_than", "clear_method"):
            assert native_feed[key] == python_feed.to_dict()[key], (key, native_feed.get(key))

        by_guid = {episode["guid"]: episode for episode in native_feed["episodes"]}
        assert by_guid["p-1"]["status"] == STATUS_DOWNLOADED, by_guid["p-1"]
        assert by_guid["p-1"]["downloaded_path"] == "C:/cache/a.mp3", by_guid["p-1"]
        assert by_guid["p-1"]["play_count"] == 3 and by_guid["p-1"]["last_played"] == 1750000100, by_guid["p-1"]
        assert by_guid["p-2"]["status"] == STATUS_ON_IPOD and by_guid["p-2"]["ipod_db_track_id"] == 42, by_guid["p-2"]
        assert by_guid["p-2"]["listened_override"] is False, by_guid["p-2"]

        # ── The native writer's document must load through the models ─────
        second = Path(folder) / "ipod2"
        assert json.loads(run(executable, "--save", second)) == {"ok": True}
        written = json.loads(store_path(second).read_text(encoding="utf-8"))
        assert written["version"] == 1 and len(written["feeds"]) == 1, written
        restored = PodcastFeed.from_dict(written["feeds"][0])
        assert restored.feed_url == "https://example.invalid/feed.xml", restored.feed_url
        assert restored.title == "Sendung" and restored.author == "Netzwerk", restored
        assert restored.artwork_url == "https://example.invalid/cover.jpg?jpg", restored.artwork_url
        assert restored.episode_slots == 5 and restored.fill_mode == "next", restored
        assert restored.clear_when_listened and restored.clear_older_than == "1_week", restored
        assert restored.clear_method == "replace", restored.clear_method
        assert [episode.guid for episode in restored.episodes] == ["ep-1", "ep-2"], restored.episodes
        assert restored.episodes[0].status == STATUS_DOWNLOADED and restored.episodes[0].play_count == 2
        assert restored.episodes[0].downloaded_path == "C:/cache/ep1.mp3"
        assert restored.episodes[1].status == STATUS_ON_IPOD and restored.episodes[1].ipod_db_track_id == 987654
        assert restored.episodes[1].listened_override is True

        # Re-serializing the native document must not change it. The port keeps two marks
        # the reference model does not know ("Zu Favoriten", "Gefällt mir nicht"), so the
        # comparison runs over the keys both sides share and the extra marks are checked
        # explicitly - a document the reference could not read would still fail above.
        shared = {key: value for key, value in written["feeds"][0].items() if key != "favorite"}
        shared["episodes"] = [
            {key: value for key, value in episode.items() if key != "disliked"}
            for episode in shared["episodes"]
        ]
        assert restored.to_dict() == shared, (restored.to_dict(), shared)
        assert isinstance(written["feeds"][0]["favorite"], bool), written["feeds"][0]
        assert all("disliked" in episode for episode in written["feeds"][0]["episodes"])

    print(json.dumps({"ok": True, "documents": 2, "reference": "SubscriptionStore/PodcastFeed",
                      "directions": ["python->native", "native->python"], "device_writes": False}))


if __name__ == "__main__":
    main()
