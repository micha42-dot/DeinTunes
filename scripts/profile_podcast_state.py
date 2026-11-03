"""Compare real durable catalog and incremental listening writes in private data.

The generated catalog is test input, never a substitute for production feeds.
"""
import json
import statistics
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "native/src"))

def measure(store, feed, operation):
    timings = []
    for value in range(1, 4):
        feed.episodes[0].play_count = value
        start = time.perf_counter()
        operation()
        timings.append(round((time.perf_counter() - start) * 1000, 2))
    assert type(store)(root=store.root).load()[0].episodes[0].play_count == 3
    return timings


def main():
    from iopenpod.podcasts.local_store import LocalSubscriptionStore
    from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed

    with tempfile.TemporaryDirectory(prefix="deintunes-listening-perf-") as directory:
        stores = []
        for name in ("catalog", "journal"):
            store = LocalSubscriptionStore(root=Path(directory) / name)
            feeds = [PodcastFeed(f"https://example.invalid/{show}", title=f"Show {show}", episodes=[
                PodcastEpisode(str(index), title=f"Episode {index}", description="RSS description " * 64)
                for index in range(400)]) for show in range(60)]
            store.add_feeds(feeds)
            stores.append((store, feeds[0]))
        store, feed = stores[0]
        catalog = measure(store, feed, store.save)
        store, feed = stores[1]
        catalog_path = store.root / "subscriptions.json"
        previous = catalog_path.read_bytes()
        journal = measure(store, feed, lambda: store.save_listening_state([(feed, feed.episodes[0])]))
        assert catalog_path.read_bytes() == previous
        result = {"episodes": 24000, "catalog_bytes": len(previous),
                  "catalog_ms": catalog, "journal_ms": journal,
                  "catalog_median_ms": statistics.median(catalog),
                  "journal_median_ms": statistics.median(journal)}
        report = ROOT / "native/qa/perf-podcast-state.json"
        report.parent.mkdir(exist_ok=True)
        report.write_text(json.dumps(result, indent=2), encoding="utf-8")
        print(json.dumps(result))


if __name__ == "__main__":
    main()
