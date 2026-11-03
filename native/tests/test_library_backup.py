import json
import sqlite3
import zipfile
from contextlib import closing
from unittest.mock import patch

import pytest

from iopenpod.application.library_backup import apply_pending_restore, atomic_bytes, create_backup, metadata_paths, pending_path, read_backup, schedule_restore
from iopenpod.application.legacy_library import apply_pending_migration, inspect_legacy, schedule_migration
from iopenpod.application.local_playlists import LocalPlaylistStore, preset
from iopenpod.podcasts.local_store import LocalSubscriptionStore
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed


def test_backup_restore_preserves_media_and_takes_safety_copy(tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    media = tmp_path / "episode.mp3"
    media.write_bytes(b"existing media must remain untouched")
    store = LocalSubscriptionStore()
    store.add_feed(PodcastFeed("https://example.invalid/feed", title="Original", episodes=[PodcastEpisode("id", downloaded_path=str(media), listened_override=True)]))
    playlists = LocalPlaylistStore()
    playlists.save(preset("Meistgehörte Titel"))
    backup = create_backup(tmp_path / "backup.zip")
    assert set(read_backup(backup)) == {"subscriptions.json", "playlists.sqlite3"}
    with zipfile.ZipFile(backup) as archive:
        assert not any(name.endswith(".mp3") for name in archive.namelist())
    store.remove_feed("https://example.invalid/feed")
    schedule_restore(backup)
    assert store.load() == []
    safety = apply_pending_restore()
    assert safety.is_file()
    assert store.load()[0].title == "Original"
    assert store.load()[0].episodes[0].listened_override
    assert media.read_bytes() == b"existing media must remain untouched"
    assert not pending_path().exists()


def test_restore_rejects_unexpected_paths_and_rolls_back_on_write_failure(tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    malicious = tmp_path / "bad.zip"
    with zipfile.ZipFile(malicious, "w") as archive:
        archive.writestr("manifest.json", json.dumps({"version": 1, "kind": "podsync-library-metadata", "files": ["../outside.json"]}))
        archive.writestr("../outside.json", "{}")
    with pytest.raises(ValueError):
        schedule_restore(malicious)
    assert not pending_path().exists()
    paths = metadata_paths()
    atomic_bytes(paths["settings.json"], b'{"window_width": 800}')
    store = LocalSubscriptionStore()
    store.add_feed(PodcastFeed("https://example.invalid/feed", title="Before"))
    backup = create_backup(tmp_path / "backup.zip")
    atomic_bytes(paths["settings.json"], b'{"window_width": 900}')
    store.remove_feed("https://example.invalid/feed")
    schedule_restore(backup)

    def fail_subscription(path, contents):
        if path == paths["subscriptions.json"]:
            raise OSError("Test write failure")
        return atomic_bytes(path, contents)

    with patch("iopenpod.application.library_backup.atomic_bytes", side_effect=fail_subscription):
        with pytest.raises(OSError):
            apply_pending_restore()
    assert json.loads(paths["settings.json"].read_bytes())["window_width"] == 900
    assert store.load() == []
    assert pending_path().exists()


def test_legacy_import_is_additive_idempotent_and_never_replays_queue(tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    database = tmp_path / "old.db"
    media = tmp_path / "song.wav"
    media.write_bytes(b"retained audio fixture")
    with closing(sqlite3.connect(database)) as connection, connection:
        connection.executescript("""
            CREATE TABLE podcasts(id INTEGER, title TEXT, feed_url TEXT);
            CREATE TABLE episodes(id INTEGER, podcast_id INTEGER, audio_url TEXT, played INTEGER);
            CREATE TABLE music_tracks(id INTEGER, file_path TEXT);
            CREATE TABLE playlists(id INTEGER, name TEXT);
            CREATE TABLE playlist_items(playlist_id INTEGER, kind TEXT, media_id INTEGER);
            CREATE TABLE sync_queue(id INTEGER, title TEXT, status TEXT);
            INSERT INTO podcasts VALUES(1,'Imported','https://example.invalid/feed');
            INSERT INTO episodes VALUES(2,1,'https://example.invalid/episode.mp3',1);
            INSERT INTO playlists VALUES(3,'Mix');
            INSERT INTO playlist_items VALUES(3,'music',4);
            INSERT INTO sync_queue VALUES(5,'Must not run','pending');
        """)
        connection.execute("INSERT INTO music_tracks VALUES(4,?)", (str(media),))
    original = database.read_bytes()
    store = LocalSubscriptionStore()
    store.add_feed(PodcastFeed("https://example.invalid/feed", title="Keep edited title"))
    plan = inspect_legacy(database)
    assert len(plan["queue_history"]) == 1
    for _ in range(2):
        schedule_migration(plan)
        apply_pending_migration()
    feeds = store.load()
    assert len(feeds) == 1 and feeds[0].title == "Keep edited title"
    assert len(feeds[0].episodes) == 1 and feeds[0].episodes[0].listened_override
    assert len(LocalPlaylistStore().all()) == 1
    assert database.read_bytes() == original
    assert media.read_bytes() == b"retained audio fixture"
    history = tmp_path / "profile/data/legacy-import-history.json"
    assert json.loads(history.read_bytes())["queue_history"][0]["status"] == "pending"
