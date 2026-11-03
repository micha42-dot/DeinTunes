from PyQt6.QtCore import Qt
from test_subscription_import_flow import feed_server as feed_server

from iopenpod.application.context import create_app_context
from iopenpod.gui.app import MainWindow
from iopenpod.gui.widgets.localPodcastBrowser import LocalPodcastBrowser
from iopenpod.podcasts.local_store import LocalSubscriptionStore
from iopenpod.podcasts.models import STATUS_DOWNLOADED, PodcastEpisode, PodcastFeed


def test_all_feeds_refresh_preserves_latest_local_state_and_unsubscribe(qtbot, tmp_path, monkeypatch, feed_server):
    base, gate, state = feed_server
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    context = create_app_context()
    browser = LocalPodcastBrowser(context.settings, context.device_sessions, context.libraries)
    qtbot.addWidget(browser)
    audio = tmp_path / "download.mp3"
    audio.write_bytes(b"existing downloaded audio")
    old = PodcastEpisode(guid="episode", title="Old episode", downloaded_path=str(audio),
                         status=STATUS_DOWNLOADED, play_count=1)
    feeds = [PodcastFeed(feed_url=f"{base}/feed/{i}", title=f"Original {i}") for i in range(8)]
    feeds[0].episodes = [old]
    feeds[0].episode_slots = 10
    feeds[0].fill_mode = "next"
    browser._store.add_feeds(feeds)
    browser._refresh_feed_list()
    browser.show()
    browser._on_refresh_all()
    try:
        qtbot.waitUntil(lambda: state["active"] == 4, timeout=10000)
        assert browser._refreshing and browser._episode_stack.isEnabled()
        browser._on_refresh_all()  # Repeated clicks must not duplicate the batch.
        old.play_count = 6
        old.listened_override = True
        browser._store.remove_feed(feeds[1].feed_url)
    finally:
        gate.set()
    qtbot.waitUntil(lambda: not browser._refreshing, timeout=15000)
    assert len(state["paths"]) == 8 and state["peak"] == 4
    assert browser._feed_refresh_added == 6
    assert len(browser._feed_refresh_errors) == 1
    assert browser._store.get_feed(feeds[1].feed_url) is None
    updated = browser._store.get_feed(feeds[0].feed_url)
    assert updated.title == "Show /feed/0"
    assert updated.episodes[0].play_count == 6
    assert updated.episodes[0].listened_override is True
    assert updated.episodes[0].downloaded_path == str(audio)
    assert updated.episode_slots == 10 and updated.fill_mode == "next"
    assert audio.read_bytes() == b"existing downloaded audio"
    restored = LocalSubscriptionStore(root=browser._store.root).load()
    assert next(feed for feed in restored if feed.feed_url == updated.feed_url).episodes[0].play_count == 6
    assert browser._store.get_feed(feeds[3].feed_url).title == "Original 3"


def test_refresh_menu_and_f5_work_without_device(qtbot, tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    window = MainWindow(create_app_context())
    window._startup_restore.cancel()
    qtbot.addWidget(window)
    browser = window.musicBrowser.podcastBrowser
    calls = []
    monkeypatch.setattr(browser, "_pump_feed_refresh", lambda: calls.append("refresh"))
    window.podsyncHeader.refresh_menu_actions()
    action = window.podsyncHeader.podcast_refresh_action
    assert action.isEnabled()
    browser._store.add_feed(PodcastFeed(feed_url="https://example.test/rss", title="Show"))
    assert action.text() == "Alle Feeds aktualisieren"
    assert action.shortcut().toString() == "F5"
    window.show()
    window.activateWindow()
    window.setFocus()
    qtbot.wait(30)
    qtbot.keyClick(window, Qt.Key.Key_F5)
    assert calls == ["refresh"]
    assert not action.isEnabled()
    assert not window.device_manager.device_path
    browser._refreshing = False
    browser.feed_refresh_state_changed.emit(False)


def test_refresh_merge_retains_downloads_missing_from_current_rss():
    from iopenpod.podcasts.feed_parser import merge_fetched_feed

    archived = PodcastEpisode(guid="archived", downloaded_path="offline.mp3", play_count=2)
    original = PodcastFeed(feed_url="https://example.test/rss", episodes=[archived])
    fresh = PodcastFeed(feed_url=original.feed_url, title="New title",
                        episodes=[PodcastEpisode(guid="new", title="New episode")])
    merged = merge_fetched_feed(original, fresh)
    assert [episode.guid for episode in merged.episodes] == ["new", "archived"]
    assert original.episodes == [archived] and original.title == ""
