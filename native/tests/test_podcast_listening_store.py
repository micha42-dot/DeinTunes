"""Real journal transactions, catalog refreshes and backup compatibility."""
import copy
import sqlite3
from concurrent.futures import ThreadPoolExecutor
from threading import Barrier
from types import SimpleNamespace

import pytest

from iopenpod.application.library_backup import apply_pending_restore, create_backup, metadata_paths, read_backup, schedule_restore
from iopenpod.podcasts.local_store import LocalSubscriptionStore
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed


def catalog(tmp_path):
    store = LocalSubscriptionStore(root=tmp_path)
    feed = PodcastFeed("https://example.invalid/a", episodes=[PodcastEpisode("one"), PodcastEpisode("two")])
    other = PodcastFeed("https://example.invalid/b", episodes=[PodcastEpisode("one")])
    store.add_feeds([feed, other])
    return store, feed, other


def test_listening_edits_survive_reload_without_rewriting_catalog(tmp_path):
    store, feed, other = catalog(tmp_path)
    original = (tmp_path / "subscriptions.json").read_bytes()
    episode = feed.episodes[0]
    episode.play_count, episode.last_played, episode.listened_override = 2, 1234, True
    store.save_listening_state([(feed, episode)])
    assert (tmp_path / "subscriptions.json").read_bytes() == original
    reopened = LocalSubscriptionStore(root=tmp_path)
    saved, saved_other = reopened.load()
    assert (saved.episodes[0].play_count, saved.episodes[0].last_played, saved.episodes[0].listened_override) == (2, 1234, True)
    assert saved.episodes[1].play_count == saved_other.episodes[0].play_count == 0
    episode.play_count, episode.last_played, episode.listened_override = 0, 0, None
    store.save_listening_state([(feed, episode)])
    assert reopened.load()[0].episodes[0].listened_override is None
    assert reopened.load()[0].episodes[0].play_count == 0
    assert other.episodes[0].play_count == 0


def test_late_full_snapshot_cannot_undo_listening_edit(tmp_path):
    store, feed, _ = catalog(tmp_path)
    fetched = copy.deepcopy(feed)
    fetched.title = "Refreshed from RSS"
    episode = feed.episodes[0]
    episode.play_count, episode.listened_override = 1, True
    store.save_listening_state([(feed, episode)])
    store.update_feed(fetched)
    reopened = LocalSubscriptionStore(root=tmp_path)
    saved = reopened.load()[0]
    assert saved.title == "Refreshed from RSS"
    assert saved.episodes[0].play_count == 1
    assert saved.episodes[0].listened_override is True


def test_transaction_failure_retains_entire_previous_selection(tmp_path):
    store, feed, _ = catalog(tmp_path)
    first, second = feed.episodes
    first.play_count, first.listened_override = 1, True
    store.save_listening_state([(feed, first)])
    first.play_count, second.play_count = 4, -1
    with pytest.raises(sqlite3.IntegrityError):
        store.save_listening_state([(feed, first), (feed, second)])
    reopened = store.load()[0]
    assert [ep.play_count for ep in reopened.episodes] == [1, 0]


def test_two_store_instances_can_commit_first_updates_concurrently(tmp_path):
    first, feed, _ = catalog(tmp_path)
    second = LocalSubscriptionStore(root=tmp_path)
    other_feed = second.load()[0]
    feed.episodes[0].play_count = 3
    other_feed.episodes[1].play_count = 5
    barrier = Barrier(2)
    def write(store, current_feed, episode):
        barrier.wait(timeout=5)
        store.save_listening_state([(current_feed, episode)])
    with ThreadPoolExecutor(max_workers=2) as executor:
        jobs = [executor.submit(write, first, feed, feed.episodes[0]),
                executor.submit(write, second, other_feed, other_feed.episodes[1])]
        for job in jobs:
            job.result(timeout=10)
    assert [ep.play_count for ep in first.load()[0].episodes] == [3, 5]


def test_stale_episode_is_rejected_and_corrupt_journal_is_retained(tmp_path):
    store, feed, _ = catalog(tmp_path)
    stale = copy.deepcopy(feed)
    with pytest.raises(ValueError):
        store.save_listening_state([(stale, stale.episodes[0])])
    assert not (tmp_path / "listening.sqlite3").exists()
    path = tmp_path / "listening.sqlite3"
    path.write_bytes(b"corrupt journal must not be reset")
    with pytest.raises(sqlite3.DatabaseError):
        store.load()
    with pytest.raises(sqlite3.DatabaseError):
        store.get_feeds()
    assert path.read_bytes() == b"corrupt journal must not be reset"


def test_old_and_new_backups_restore_their_own_listening_state(tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    root = metadata_paths()["subscriptions.json"].parent
    store, feed, _ = catalog(root)
    old_backup = create_backup(tmp_path / "old.zip")
    episode = feed.episodes[0]
    episode.play_count, episode.last_played, episode.listened_override = 3, 123, True
    store.save_listening_state([(feed, episode)])
    new_backup = create_backup(tmp_path / "new.zip")
    assert "podcast-listening.sqlite3" in read_backup(new_backup)
    schedule_restore(old_backup)
    apply_pending_restore()
    assert not metadata_paths()["podcast-listening.sqlite3"].exists()
    assert store.load()[0].episodes[0].play_count == 0
    schedule_restore(new_backup)
    apply_pending_restore()
    assert store.load()[0].episodes[0].play_count == 3
    assert store.load()[0].episodes[0].listened_override is True


def test_gui_listened_action_and_completed_play_use_journal(qtbot, tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    from iopenpod.application.context import create_app_context
    from iopenpod.gui.widgets.localPodcastBrowser import LocalPodcastBrowser
    context = create_app_context()
    widget = LocalPodcastBrowser(context.settings, context.device_sessions, context.libraries)
    qtbot.addWidget(widget)
    feed = PodcastFeed("https://example.invalid/a", episodes=[PodcastEpisode("one", downloaded_path=str(tmp_path / "episode.mp3"))])
    widget._store.add_feed(feed)
    widget._session_refreshed.add(feed.feed_url)
    path = widget._store.root / "subscriptions.json"
    original = path.read_bytes()
    widget._set_listened_refs([(0, feed.episodes[0], feed)], True)
    assert feed.episodes[0].play_count == 1
    widget.record_completed_play(feed.episodes[0].downloaded_path)
    assert path.read_bytes() == original
    assert widget._store.load()[0].episodes[0].play_count == 2


def test_smart_playlist_stamp_and_rows_include_journal_edits(tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    from iopenpod.gui.widgets.localPlaylists import LocalPlaylists, _load_rows
    store, feed, _ = catalog(tmp_path / "podcasts")
    audio = tmp_path / "episode.mp3"
    audio.write_bytes(b"file used for playlist metadata only")
    feed.episodes[0].downloaded_path = str(audio)
    store.save()
    owner = SimpleNamespace(musicBrowser=SimpleNamespace(podcastBrowser=SimpleNamespace(_store=store)))
    page = SimpleNamespace(library=SimpleNamespace(window=lambda: owner, tracks=[]),
                           store=SimpleNamespace(path=tmp_path / "playlists.sqlite3"))
    before = LocalPlaylists._source_stamp(page)
    feed.episodes[0].play_count = 7
    store.save_listening_state([(feed, feed.episodes[0])])
    assert LocalPlaylists._source_stamp(page) != before
    rows = _load_rows(((), str(store.root), []), lambda: False)
    assert rows[0]["play_count_1"] == 7


def test_gui_failed_write_restores_saved_models_and_reports_failure(qtbot, tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    from PyQt6.QtWidgets import QMessageBox

    from iopenpod.application.context import create_app_context
    from iopenpod.gui.widgets.localPodcastBrowser import LocalPodcastBrowser
    context = create_app_context()
    widget = LocalPodcastBrowser(context.settings, context.device_sessions, context.libraries)
    qtbot.addWidget(widget)
    feed = PodcastFeed("https://example.invalid/a", episodes=[PodcastEpisode("one")])
    widget._store.add_feed(feed)
    widget._session_refreshed.add(feed.feed_url)
    widget._refresh_feed_list()
    widget._feed_list.setCurrentRow(1)
    assert widget._selected_feed is feed
    original = (widget._store.root / "subscriptions.json").read_bytes()
    def refused(*_):
        raise OSError("disk full")
    monkeypatch.setattr("iopenpod.podcasts.listening_store.write_states", refused)
    errors = []
    monkeypatch.setattr(QMessageBox, "critical", lambda *args: errors.append(args))
    widget._set_listened_refs([(0, feed.episodes[0], feed)], True)
    assert errors and "disk full" in errors[0][-1]
    assert widget.isEnabled()
    assert widget._selected_feed.episodes[0].play_count == 0
    assert list(widget._episode_by_guid.values())[0].play_count == 0
    assert (widget._store.root / "subscriptions.json").read_bytes() == original
