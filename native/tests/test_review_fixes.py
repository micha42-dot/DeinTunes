"""Regression cases found during the October review; isolated widgets and files."""
from types import SimpleNamespace
from unittest.mock import patch

import pytest
from PyQt6.QtCore import QPointF
from PyQt6.QtWidgets import QHBoxLayout, QMessageBox, QPushButton, QWidget

from iopenpod.device.write_guard import DeviceWriteSafetyError
from iopenpod.gui.podcastDrag import MIME, episode_selection_mime, resolve_episode_selection_drop
from iopenpod.gui.syncConfirmation import confirm_sync
from iopenpod.gui.widgets.mediaActions import confirm_delete
from iopenpod.gui.widgets.nativeMenu import NativeMenu
from iopenpod.gui.widgets.podcastTree import PodcastTree
from iopenpod.infrastructure.i18n import language, set_language
from iopenpod.infrastructure.version import get_version
from iopenpod.podcasts.local_store import LocalSubscriptionStore
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed
from iopenpod.sync.contracts import SyncAction, SyncItem, SyncPlan


@pytest.fixture(autouse=True)
def restore_language():
    before = language()
    set_language("de")
    yield
    set_language(before)


def test_mixed_selection_requires_whole_show_confirmation(qtbot):
    parent = QWidget()
    parent._ipod_path = "test-only-no-device"
    qtbot.addWidget(parent)
    tree = PodcastTree(parent, local=True)
    tree.resize(800, 400)
    rows = [{"Album": "A", "Title": "A1", "_ep_key": "a1"},
            {"Album": "B", "Title": "B1", "_ep_key": "b1"},
            {"Album": "B", "Title": "B2", "_ep_key": "b2"}]
    tree.set_rows(rows)
    parent.show()
    tree.show()
    first, second = tree.topLevelItem(0), tree.topLevelItem(1)
    first.setExpanded(True)
    first.child(0).setSelected(True)
    second.setSelected(True)
    requests = []
    tree.transfer_requested.connect(lambda selection, whole: requests.append((selection, whole)))
    def choose_transfer(menu, *args):
        next(action for action in menu.actions() if action.text() == "Auf den iPod").trigger()
    with patch.object(NativeMenu, "exec", choose_transfer):
        tree._show_context_menu(tree.visualItemRect(first.child(0)).center())
    assert len(requests) == 1 and requests[0][1] is True
    assert {row["_ep_key"] for row in requests[0][0]} == {"a1", "b1", "b2"}


def test_selected_episode_survives_refresh_while_show_stays_collapsed(qtbot):
    tree = PodcastTree()
    qtbot.addWidget(tree)
    rows = [{"Album": "Show", "Title": str(i), "db_id": i} for i in range(1, 4)]
    tree.set_rows(rows)
    show = tree.topLevelItem(0)
    show.setExpanded(True)
    show.child(1).setSelected(True)
    show.setExpanded(False)
    tree.set_rows(rows)
    assert not tree.topLevelItem(0).isExpanded()
    assert tree.selected_rows() == [rows[1]]


def test_previous_download_roots_survive_restart_and_keep_path_guards(tmp_path):
    store = LocalSubscriptionStore(root=tmp_path / "library")
    store.change_download_directory(tmp_path / "first")
    old = store.download_cache_root / "show" / "episode.mp3"
    old.parent.mkdir(parents=True)
    old.write_bytes(b"temporary download fixture")
    store.add_feed(PodcastFeed("https://example.invalid/feed", episodes=[PodcastEpisode("one", downloaded_path=str(old))]))
    store.change_download_directory(tmp_path / "second")
    reopened = LocalSubscriptionStore(root=store.root)
    reopened.load()
    assert old.is_file()
    unrelated = tmp_path / "unrelated.mp3"
    unrelated.write_bytes(b"unrelated file must be retained")
    with pytest.raises(DeviceWriteSafetyError):
        reopened.remove_episode_download(unrelated)
    assert unrelated.is_file()
    reopened.remove_episode_download(old)
    assert not old.exists()
    assert reopened.download_cache_root == tmp_path / "second"


def test_download_folder_failure_rolls_back_previous_root(tmp_path, monkeypatch):
    store = LocalSubscriptionStore(root=tmp_path / "library")
    store.load()
    original = store.download_cache_root
    monkeypatch.setattr(store, "save", lambda: (_ for _ in ()).throw(OSError("disk full")))
    with pytest.raises(OSError):
        store.change_download_directory(tmp_path / "not-saved")
    assert store.download_cache_root == original
    assert str(tmp_path / "not-saved") not in store._download_roots


def test_release_identity_is_deintunes_not_upstream_metadata():
    assert get_version() == "2026.10.27"


def test_multiple_episode_drop_is_owned_and_requires_exact_category(qtbot):
    window = QWidget()
    qtbot.addWidget(window)
    layout = QHBoxLayout(window)
    music, podcasts = QPushButton("Music"), QPushButton("Podcasts")
    layout.addWidget(music)
    layout.addWidget(podcasts)
    source = QWidget(window)
    source.hide()
    window.sidebar = SimpleNamespace(device_shortcuts={"Tracks": music, "Podcasts": podcasts})
    window.device_manager = SimpleNamespace(device_path="test-only-no-device")
    window._is_sync_running = lambda: False
    window.library_cache = SimpleNamespace(is_loading=lambda: False)
    episodes = {"one": object(), "two": object()}
    feed = object()
    browser = SimpleNamespace(_episode_by_guid=episodes, _episode_feed_by_key={key: feed for key in episodes})
    window.musicBrowser = SimpleNamespace(podcastBrowser=browser)
    window.show()
    mime = episode_selection_mime(source, [{"_ep_key": key} for key in episodes], whole_show=True)
    def event(button):
        point = button.mapTo(window, button.rect().center())
        return SimpleNamespace(source=lambda: source, mimeData=lambda: mime, position=lambda: QPointF(point))
    assert resolve_episode_selection_drop(window, event(music)) is None
    refs, whole = resolve_episode_selection_drop(window, event(podcasts))
    assert whole is True and [ref[1] for ref in refs] == list(episodes.values())
    mime.setData(MIME, b'["unowned"]')
    assert resolve_episode_selection_drop(window, event(podcasts)) is None
    mime = episode_selection_mime(source, [{"_ep_key": key} for key in episodes])
    del episodes["two"]
    assert resolve_episode_selection_drop(window, event(podcasts)) is None


@pytest.mark.parametrize("code, transfer, cancel, yes, no", [("de", "Jetzt übertragen", "Abbrechen", "Ja", "Nein"), ("en", "Transfer now", "Cancel", "Yes", "No")])
def test_confirmation_buttons_and_deletion_consent_follow_language(qtbot, code, transfer, cancel, yes, no):
    set_language(code)
    parent = QWidget()
    qtbot.addWidget(parent)
    item = SyncItem(action=SyncAction.REMOVE_FROM_IPOD, ipod_track={"Title": "User media name"})
    plan = SyncPlan(to_remove=[item])
    def check_sync(dialog):
        buttons = {button.text(): button for button in dialog.buttons() if dialog.buttonRole(button) in (QMessageBox.ButtonRole.AcceptRole, QMessageBox.ButtonRole.RejectRole)}
        assert set(buttons) == {transfer, cancel}
        assert dialog.defaultButton() is buttons[cancel]
        assert not buttons[transfer].isEnabled()
        assert "User media name" in dialog.detailedText()
        assert ("Delete tracks" if code == "en" else "Titel löschen") in dialog.informativeText()
        dialog.checkBox().setChecked(True)
        assert buttons[transfer].isEnabled()
    with patch.object(QMessageBox, "exec", check_sync):
        assert not confirm_sync(parent, plan, "test-only-no-device")
    def check_delete(dialog):
        buttons = {button.text(): button for button in dialog.buttons() if dialog.buttonRole(button) in (QMessageBox.ButtonRole.AcceptRole, QMessageBox.ButtonRole.RejectRole)}
        assert set(buttons) == {yes, no}
        assert dialog.defaultButton() is buttons[no]
        assert "selected items" in dialog.text() if code == "en" else "ausgewählte Einträge" in dialog.text()
    with patch.object(QMessageBox, "exec", check_delete):
        assert not confirm_delete(parent, ["One", "Two"], "Nur diese Playlist löschen. Mediendateien und iPod bleiben erhalten.")
