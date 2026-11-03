import time
from types import SimpleNamespace
from unittest.mock import patch

import pytest
from PyQt6.QtCore import QMimeData, QPointF, Qt
from PyQt6.QtTest import QTest
from PyQt6.QtWidgets import QPushButton, QVBoxLayout, QWidget

from iopenpod.application.context import create_app_context
from iopenpod.gui.podcastDrag import MIME, resolve_episode_drop, target_category
from iopenpod.gui.widgets.localPodcastBrowser import LocalPodcastBrowser
from iopenpod.gui.widgets.podcastTree import PodcastTree
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed


@pytest.fixture
def app(qapp):
    return qapp


def test_latest_is_chronological_not_a_listened_filter_and_tree_is_expandable(app, tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path))
    context = create_app_context()
    browser = LocalPodcastBrowser(context.settings, context.device_sessions, context.libraries)
    now = time.time()
    feed = PodcastFeed("https://example.invalid/feed", title="Series", episodes=[
        PodcastEpisode("older", pub_date=now - 20 * 86400),
        PodcastEpisode("new-heard", pub_date=now - 100, listened_override=True),
        PodcastEpisode("new-unplayed", pub_date=now - 200),
    ])
    browser._store.add_feed(feed)
    browser._session_refreshed.add(feed.feed_url)
    browser._refresh_feed_list()
    from iopenpod.gui.widgets.podcastShowDelegate import SHOW_ROLE
    assert browser._feed_list.item(0).isHidden()
    assert browser._feed_list.item(1).data(SHOW_ROLE)["count"] == 2
    assert browser._feed_list.item(1).data(SHOW_ROLE)["published"] == now - 100
    with patch.object(browser, "_ep_to_dict", wraps=browser._ep_to_dict) as convert, patch.object(browser.podcast_tree, "set_rows", wraps=browser.podcast_tree.set_rows) as rebuild:
        browser.show_presentation("latest")
        assert convert.call_count == 2
        rebuild.assert_not_called()
    assert [row["_ep_guid"] for row in browser._episode_dicts] == ["new-heard", "new-unplayed"]
    assert browser._episode_stack.currentWidget() is browser._episode_list
    browser.latest_period.setCurrentIndex(browser.latest_period.findData(0))
    assert [row["_ep_guid"] for row in browser._episode_dicts] == ["new-heard", "new-unplayed", "older"]
    browser.show_presentation("series")
    assert browser.podcast_tree.topLevelItemCount() == 1
    parent = browser.podcast_tree.topLevelItem(0)
    assert not parent.icon(0).isNull()
    assert parent.childCount() == 0
    parent.setExpanded(True)
    assert not parent.child(0).icon(0).isNull()
    assert parent.childCount() == 3
    parent.setExpanded(True)
    parent.child(0).setSelected(True)
    with patch("iopenpod.gui.widgets.mediaActions.confirm_delete", return_value=False):
        parent.setSelected(True)
        browser.delete_selected()
    assert browser._store.get_feed(feed.feed_url) is not None
    feed.episodes[0].description = "<p>Actual RSS contents.</p>"
    browser._show_episodes(feed)
    parent = browser.podcast_tree.topLevelItem(0)
    assert parent.isExpanded()
    assert all(not parent.child(index).isExpanded() for index in range(parent.childCount()))
    browser.close()


def test_delete_key_emits_only_selected_device_episode(app):
    tree = PodcastTree()
    tree.set_rows([{"Title": "one", "Album": "Show", "db_id": 1}, {"Title": "two", "Album": "Show", "db_id": 2}])
    tree.show()
    parent = tree.topLevelItem(0)
    parent.setExpanded(True)
    tree.setCurrentItem(parent.child(1))
    requests = []
    tree.delete_requested.connect(requests.append)
    QTest.keyClick(tree, Qt.Key.Key_Delete)
    assert [[row["db_id"] for row in rows] for rows in requests] == [[2]]
    tree.close()


def test_collapsed_show_selection_keeps_all_episodes_without_creating_items(app):
    rows = [{"Title": str(i), "Album": "Show", "db_id": i + 1} for i in range(1000)]
    tree = PodcastTree()
    tree.set_rows(rows)
    group = tree.topLevelItem(0)
    assert group.childCount() == 0
    group.setSelected(True)
    assert tree.selected_rows() == rows
    group.setExpanded(True)
    assert group.childCount() == 1000
    group.setExpanded(False)
    tree.set_rows(rows)
    assert tree.topLevelItem(0).childCount() == 0
    assert tree.selected_rows() == rows
    tree.close()


def test_expanded_episode_selection_and_download_progress_survive_refresh(app):
    row = {"Title": "Episode", "Album": "Show", "db_id": 10, "_download_progress": (50, 100)}
    tree = PodcastTree()
    tree.set_rows([row])
    group = tree.topLevelItem(0)
    group.setExpanded(True)
    child = group.child(0)
    child.setSelected(True)
    assert tree.itemWidget(child, 3).value() == 500
    tree.set_rows([row])
    group = tree.topLevelItem(0)
    assert group.isExpanded()
    assert tree.selected_rows() == [row]
    assert tree.itemWidget(group.child(0), 3).value() == 500
    tree.close()


def test_device_context_menu_selects_clicked_episode_and_requests_removal(app):
    from PyQt6.QtCore import QTimer
    from PyQt6.QtWidgets import QMenu
    tree = PodcastTree()
    tree.resize(700, 350)
    tree.set_rows([{"Title": "one", "Album": "Show", "db_id": 1}, {"Title": "two", "Album": "Show", "db_id": 2}])
    tree.show()
    parent = tree.topLevelItem(0)
    parent.setExpanded(True)
    tree.setCurrentItem(parent.child(0))
    app.processEvents()
    requested = []
    tree.delete_requested.connect(requested.append)
    def choose_remove():
        menu = app.activePopupWidget()
        assert isinstance(menu, QMenu)
        action = next(action for action in menu.actions() if action.text() == "Vom iPod entfernen…")
        action.trigger()
        menu.close()
    QTimer.singleShot(0, choose_remove)
    tree._show_context_menu(tree.visualItemRect(parent.child(1)).center())
    assert [[row["db_id"] for row in group] for group in requested] == [[2]]
    tree.close()


def test_publication_labels_use_calendar_days():
    from datetime import date, datetime

    from iopenpod.gui.widgets.podcastShowDelegate import publication_label
    today = date(2026, 9, 27)
    assert publication_label(datetime(2026, 9, 27, 0, 1).timestamp(), today) == "Heute"
    assert publication_label(datetime(2026, 9, 26, 23, 59).timestamp(), today) == "Gestern"
    assert publication_label(datetime(2026, 9, 25).timestamp(), today) == "Vorgestern"
    assert publication_label(datetime(2026, 9, 24).timestamp(), today) == "24.09.2026"


def test_right_double_click_does_not_play_device_episode(app):
    tree = PodcastTree()
    tree.resize(700, 300)
    tree.set_rows([{"Title": "Episode", "Album": "Show", "db_id": 1}])
    tree.show()
    parent = tree.topLevelItem(0)
    parent.setExpanded(True)
    app.processEvents()
    played = []
    tree.play_requested.connect(played.append)
    point = tree.visualItemRect(parent.child(0)).center()
    QTest.mouseClick(tree.viewport(), Qt.MouseButton.RightButton, pos=point)
    QTest.mouseDClick(tree.viewport(), Qt.MouseButton.RightButton, pos=point)
    assert not played
    QTest.mouseClick(tree.viewport(), Qt.MouseButton.LeftButton, pos=point)
    QTest.mouseDClick(tree.viewport(), Qt.MouseButton.LeftButton, pos=point)
    assert len(played) == 1
    tree.close()


def test_podcast_drop_requires_exact_podcast_button(app):
    window = QWidget()
    layout = QVBoxLayout(window)
    music, podcasts = QPushButton("Musik"), QPushButton("Podcasts")
    layout.addWidget(music)
    layout.addWidget(podcasts)
    source = QWidget(window)
    source._row_key = "episode-key"
    source.hide()
    window.sidebar = SimpleNamespace(device_shortcuts={"Tracks": music, "Podcasts": podcasts})
    window.device_manager = SimpleNamespace(device_path="test-only-device")
    window._is_sync_running = lambda: False
    window.library_cache = SimpleNamespace(is_loading=lambda: False)
    episode, feed = object(), object()
    window.musicBrowser = SimpleNamespace(podcastBrowser=SimpleNamespace(_episode_by_guid={source._row_key: episode}, _episode_feed_by_key={source._row_key: feed}))
    window.show()
    app.processEvents()
    mime = QMimeData()
    mime.setData(MIME, source._row_key.encode())

    def event(button):
        point = button.mapTo(window, button.rect().center())
        return SimpleNamespace(source=lambda: source, mimeData=lambda: mime, position=lambda: QPointF(point))

    assert target_category(window, event(music)) == "Tracks"
    assert resolve_episode_drop(window, event(music)) is None
    assert resolve_episode_drop(window, event(podcasts)) == (0, episode, feed)
    podcasts.setEnabled(False)
    assert resolve_episode_drop(window, event(podcasts)) is None
    window.close()
