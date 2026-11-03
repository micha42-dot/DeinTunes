"""Optional real-network subscribe/download/reload check in a disposable profile."""
import os
from pathlib import Path
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
os.environ["QT_QPA_PLATFORM"] = "offscreen"
profile = tempfile.TemporaryDirectory(prefix="podsync-online-qa-")
os.environ["PODSYNC_NATIVE_DATA_DIR"] = profile.name
from deintunes_native import configure
configure()
from PyQt6.QtTest import QTest
from PyQt6.QtWidgets import QApplication
from iopenpod.application.context import create_app_context
from iopenpod.application.runtime import ThreadPoolSingleton
from iopenpod.gui.widgets.localPodcastBrowser import LocalPodcastBrowser
from iopenpod.podcasts.local_store import LocalSubscriptionStore

app = QApplication([])
context = create_app_context()
browser = LocalPodcastBrowser(context.settings, context.device_sessions, context.libraries)
url = "https://www.tagesschau.de/tagesschau_in_100_sekunden/podcast-ts100-audio-100~podcast.xml"


def wait_for(predicate, seconds=45):
    deadline = time.monotonic() + seconds
    while not predicate():
        if time.monotonic() > deadline:
            raise TimeoutError(browser._status_label.text() + " / " + browser._action_status_label.text())
        QTest.qWait(25)


try:
    assert not browser._ipod_path
    browser._subscribe_to_feed(url)
    wait_for(lambda: browser._store.get_feed(url) is not None)
    feed = browser._store.get_feed(url)
    browser._selected_feed = feed
    browser._show_episodes(feed)
    row = next(i for i in range(len(browser._episode_dicts)) if 0 < browser._episode_ref_at_row(i)[1].size_bytes < 15_000_000)
    episode = browser._episode_ref_at_row(row)[1]
    browser.download_episode_row(row)
    wait_for(lambda: bool(episode.downloaded_path) and not browser._downloads)
    downloaded = Path(episode.downloaded_path)
    assert downloaded.is_file() and downloaded.stat().st_size > 0
    import mutagen
    media = mutagen.File(downloaded)
    assert media and media.info.length > 0
    reopened = LocalSubscriptionStore(root=browser._store.root)
    stored = next(item for item in reopened.load()[0].episodes if item.guid == episode.guid)
    assert stored.downloaded_path == str(downloaded)
    assert stored.status == "downloaded"
    print(f"REAL NETWORK OK: {feed.title}; {downloaded.stat().st_size} bytes; {media.info.length:.1f} s; subscription and download survived reload; no iPod.")
finally:
    browser.cancel_downloads()
    browser._download_pool.waitForDone(35000)
    ThreadPoolSingleton.get_instance().waitForDone(5000)
    browser.close()
    profile.cleanup()
