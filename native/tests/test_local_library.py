"""Host library persistence and actual native widgets, without device writes."""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from iopenpod.podcasts.local_store import LocalSubscriptionStore
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed


class LocalStoreTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.store = LocalSubscriptionStore(root=self.root / "library")
        self.feed = PodcastFeed("https://example.invalid/feed", title="Test feed", description="Full description", episodes=[
            PodcastEpisode("new", title="New", audio_url="https://example.invalid/new.mp3", description="Full episode", pub_date=20),
            PodcastEpisode("heard", title="Heard", listened_override=True, pub_date=10),
        ])

    def tearDown(self):
        self.temp.cleanup()

    def test_complete_catalog_survives_reload_without_device(self):
        self.store.add_feed(self.feed)
        reopened = LocalSubscriptionStore(root=self.store.root)
        feed = reopened.load()[0]
        self.assertEqual(feed.description, "Full description")
        self.assertEqual(len(feed.episodes), 2)
        self.assertEqual(feed.episodes[0].description, "Full episode")
        self.assertTrue(feed.episodes[1].listened_override)
        self.assertFalse((self.root / "iPod_Control").exists())

    def test_unsubscribe_and_cache_prune_never_delete_local_audio(self):
        audio = self.root / "episode.mp3"
        audio.write_bytes(b"fixture for file retention, not playback")
        self.feed.episodes[0].downloaded_path = str(audio)
        self.store.add_feed(self.feed)
        self.store.remove_feed(self.feed.feed_url)
        self.assertEqual(self.store.prune_download_cache(), 0)
        self.store.update_feed(self.feed)
        self.store.update_feeds([self.feed])
        self.assertTrue(audio.is_file())
        self.assertEqual(self.store.load(), [])

    def test_device_status_is_not_persisted_as_host_state(self):
        episode = self.feed.episodes[0]
        episode.status = "on_ipod"
        episode.ipod_db_track_id = 123
        self.store.add_feed(self.feed)
        saved = self.store.load()[0].episodes[0]
        self.assertEqual(saved.ipod_db_track_id, 0)
        self.assertEqual(saved.status, "not_downloaded")

    def test_download_directory_persists_without_moving_old_files(self):
        old = self.root / "old.mp3"
        old.write_bytes(b"retained")
        self.feed.episodes[0].downloaded_path = str(old)
        self.store.download_directory = str(self.root / "chosen")
        self.store.add_feed(self.feed)
        reopened = LocalSubscriptionStore(root=self.store.root)
        reopened.load()
        self.assertEqual(reopened.download_cache_root, self.root / "chosen")
        self.assertTrue(old.is_file())

    def test_malformed_catalog_is_preserved(self):
        self.store.root.mkdir()
        catalog = self.store.root / "subscriptions.json"
        catalog.write_text("broken", encoding="utf-8")
        with self.assertRaises(Exception):
            self.store.add_feed(self.feed)
        self.assertEqual(catalog.read_text(), "broken")

    def test_device_migration_reads_once_and_never_readds_unsubscribed(self):
        device = self.root / "test-device-layout"
        catalog = device / "iPod_Control/iOpenPodPodcasts/subscriptions.json"
        catalog.parent.mkdir(parents=True)
        catalog.write_text(json.dumps({"feeds": [self.feed.to_dict()]}), encoding="utf-8")
        original = catalog.read_bytes()
        self.assertEqual(self.store.import_device_once(str(device), "serial-test"), 1)
        self.store.remove_feed(self.feed.feed_url)
        reopened = LocalSubscriptionStore(root=self.store.root)
        self.assertEqual(reopened.import_device_once(str(device), "serial-test"), 0)
        self.assertEqual(reopened.get_feeds(), [])
        self.assertEqual(catalog.read_bytes(), original)


class LocalWidgetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from PyQt6.QtWidgets import QApplication
        cls.app = QApplication.instance() or QApplication([])

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.previous_profile = os.environ.get("PODSYNC_NATIVE_DATA_DIR")
        os.environ["PODSYNC_NATIVE_DATA_DIR"] = self.temp.name
        from iopenpod.application.context import create_app_context
        self.context = create_app_context()

    def tearDown(self):
        if self.previous_profile is None:
            os.environ.pop("PODSYNC_NATIVE_DATA_DIR", None)
        else:
            os.environ["PODSYNC_NATIVE_DATA_DIR"] = self.previous_profile
        self.temp.cleanup()

    def test_filtered_rows_keep_identity_and_disconnect_keeps_subscriptions(self):
        from iopenpod.gui.widgets.localPodcastBrowser import LocalPodcastBrowser
        widget = LocalPodcastBrowser(self.context.settings, self.context.device_sessions, self.context.libraries)
        try:
            feed = PodcastFeed("https://example.invalid/feed", title="Show", episodes=[
                PodcastEpisode("heard", pub_date=30, listened_override=True),
                PodcastEpisode("new", pub_date=20, audio_url="https://example.invalid/episode.mp3"),
            ])
            widget._store.add_feed(feed)
            widget._session_refreshed.add(feed.feed_url)
            widget._refresh_feed_list()
            widget._feed_list.setCurrentRow(0)
            self.assertEqual([row["_ep_guid"] for row in widget._episode_dicts], ["heard", "new"])
            widget.unplayed.setChecked(True)
            self.assertEqual([row["_ep_guid"] for row in widget._episode_dicts], ["new"])
            self.assertEqual(widget._episode_ref_at_row(0)[1].guid, "new")
            self.assertFalse(widget._episode_dicts[0]["_can_add_to_ipod"])
            self.assertTrue(widget._episode_dicts[0]["_can_download"])
            widget.unplayed.setChecked(False)
            widget.open_episode_show(1)
            self.assertEqual(widget._selected_feed.feed_url, feed.feed_url)
            self.assertEqual(len(widget._episode_dicts), 2)
            widget.unplayed.setChecked(True)
            self.assertEqual(widget._episode_ref_at_row(0)[1].guid, "new")
            widget.clear()
            self.assertEqual(len(widget._store.get_feeds()), 1)
            self.assertFalse(widget._sync_btn.isEnabled())
        finally:
            widget.close()

    def test_pc_scan_reads_real_audio_and_exposes_file_drag(self):
        from PyQt6.QtTest import QTest
        from iopenpod.gui.widgets.localMusicBrowser import LocalMusicBrowser
        media = Path(self.temp.name) / "music"
        media.mkdir()
        audio = media / "test.wav"
        playlist = media / "mix.m3u8"
        playlist.write_text("#EXTM3U\ntest.wav\n", encoding="utf-8")
        with wave.open(str(audio), "wb") as stream:
            stream.setnchannels(1)
            stream.setsampwidth(2)
            stream.setframerate(8000)
            stream.writeframes(b"\0\0" * 8000)
        settings = self.context.settings.get_global_settings()
        settings.media_folders = [str(media)]
        self.context.settings.save_global_settings(settings)
        widget = LocalMusicBrowser(self.context.settings, self.context.device_sessions)
        try:
            widget.ensure_loaded()
            for _ in range(250):
                if widget.worker is None:
                    break
                QTest.qWait(20)
            self.assertIsNone(widget.worker, widget.status.text())
            widget.set_category("Tracks")
            self.assertEqual(widget.model.rowCount(), 1, widget.status.text())
            mime = widget.model.mimeData([widget.model.index(0, 0)])
            self.assertEqual(Path(mime.urls()[0].toLocalFile()), audio)
            widget.set_category("Albums")
            self.assertEqual(sum(len(group["tracks"]) for group in widget.groups.values()), 1)
            widget.set_category("Playlists")
            self.assertEqual(widget.local_playlists.list.count(), 1)
            self.assertEqual(Path(widget.local_playlists.selected["source_path"]), playlist)
            for _ in range(250):
                if widget.local_playlists._evaluation.worker is None:
                    break
                QTest.qWait(20)
            self.assertEqual(len(widget.local_playlists.matches), 1)
            widget.entries = []
            widget.rescan()
            widget.set_category("Tracks")
            self.assertEqual(widget.model.rowCount(), 0)
        finally:
            self.assertTrue(widget.shutdown())
            from iopenpod.application.runtime import ThreadPoolSingleton
            ThreadPoolSingleton.get_instance().waitForDone(3000)
            self.app.processEvents()
            widget.close()
