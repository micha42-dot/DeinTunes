"""Drop dispatch and safety boundaries; no device execution in these tests."""
from pathlib import Path
import sys
from types import SimpleNamespace
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from iopenpod.application.manual_import import can_transfer_drop_immediately
from iopenpod.application.sync_session import SyncExecutionIntent, SyncSessionController
from iopenpod.gui.app import MainWindow
from iopenpod.gui.widgets.podcastBrowser import PodcastBrowser
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed
from iopenpod.sync.contracts import SyncAction, SyncItem, SyncPlan


class ManualImportTests(unittest.TestCase):
    def addition(self):
        return SyncItem(SyncAction.ADD_TO_IPOD, pc_track=SimpleNamespace(is_video=False))

    def window(self):
        self.executed, self.reviewed, self.errors = [], [], []
        session = SimpleNamespace(device_path="E:/", identity=SimpleNamespace(firewire_guid="", serial="one"), storage=None)
        return SimpleNamespace(
            device_manager=SimpleNamespace(device_path="E:/"),
            device_session_service=SimpleNamespace(current_session=lambda: session),
            library_cache=SimpleNamespace(get_database_generation=lambda: "g1"),
            settings_service=SimpleNamespace(get_effective_settings=lambda: SimpleNamespace(backup_before_sync_mode="auto")),
            _is_sync_running=lambda: False,
            _sync_session=SimpleNamespace(start_execution=self.executed.append),
            _show_sync_plan=self.reviewed.append, _onSyncError=self.errors.append,
            _confirm_sync_until_full_if_needed=lambda *_: False,
            syncReview=SimpleNamespace(), centralStack=SimpleNamespace(setCurrentIndex=lambda _: None),
            statusBar=lambda: SimpleNamespace(showMessage=lambda *_: None), _show_default_page=lambda: None,
            _plan=SyncPlan(to_remove=[SyncItem(SyncAction.REMOVE_FROM_IPOD)]),
        )

    def test_only_additive_audio_is_eligible(self):
        self.assertTrue(can_transfer_drop_immediately(SyncPlan(to_add=[self.addition()])))
        self.assertFalse(can_transfer_drop_immediately(SyncPlan()))
        self.assertFalse(can_transfer_drop_immediately(SyncPlan(to_add=[SyncItem(SyncAction.ADD_TO_IPOD, pc_track=SimpleNamespace(is_video=True))])))

    def test_every_non_additive_action_requires_review(self):
        for field in ("to_remove", "to_update_file", "to_update_metadata", "to_update_artwork", "to_sync_playcount",
                      "to_sync_rating", "playlists_to_add", "playlists_to_edit", "playlists_to_remove", "_integrity_removals",
                      "_refreshed_podcast_feeds", "_stale_mapping_entries", "fingerprint_errors", "unresolved_collisions"):
            with self.subTest(field=field):
                plan = SyncPlan(to_add=[self.addition()])
                setattr(plan, field, [object()])
                self.assertFalse(can_transfer_drop_immediately(plan))
        for field in ("integrity_report", "photo_plan", "rockbox_metadata_pass", "_mapping_requires_persistence"):
            plan = SyncPlan(to_add=[self.addition()])
            setattr(plan, field, True)
            self.assertFalse(can_transfer_drop_immediately(plan))

    def test_drop_starts_only_its_own_additions_without_review(self):
        window = self.window()
        drop = SyncPlan(to_add=[self.addition()])
        MainWindow._on_manual_drop_plan(window, drop)
        self.assertEqual(len(self.executed), 1)
        self.assertIs(self.executed[0].plan, drop)
        self.assertTrue(self.executed[0].manual_add_only)
        self.assertFalse(self.executed[0].skip_backup)
        self.assertFalse(self.executed[0].plan.to_remove)
        self.assertFalse(self.reviewed)

    def test_destructive_drop_opens_review_without_execution(self):
        window = self.window()
        drop = SyncPlan(to_add=[self.addition()], to_remove=[SyncItem(SyncAction.REMOVE_FROM_IPOD)])
        MainWindow._on_manual_drop_plan(window, drop)
        self.assertEqual(self.reviewed, [drop])
        self.assertFalse(self.executed)

    def test_device_change_and_busy_state_prevent_direct_transfer(self):
        window = self.window()
        drop = SyncPlan(to_add=[self.addition()], review_device_path="F:/")
        MainWindow._on_manual_drop_plan(window, drop)
        self.assertTrue(self.errors)
        self.assertFalse(self.executed)
        window._is_sync_running = lambda: True
        MainWindow._on_manual_drop_plan(window, SyncPlan(to_add=[self.addition()]))
        self.assertFalse(self.executed)

    def test_explicit_backup_question_preference_is_preserved(self):
        window = self.window()
        window.settings_service.get_effective_settings = lambda: SimpleNamespace(backup_before_sync_mode="ask")
        drop = SyncPlan(to_add=[self.addition()])
        MainWindow._on_manual_drop_plan(window, drop)
        self.assertEqual(self.reviewed, [drop])
        self.assertFalse(self.executed)

    def test_execution_rechecks_instant_safety_before_starting_a_worker(self):
        controller = SyncSessionController(SimpleNamespace(device_path="E:/"), None, None, None, None)
        failures = []
        controller.execution_failed.connect(failures.append)
        drop = SyncPlan(to_add=[self.addition()], to_remove=[SyncItem(SyncAction.REMOVE_FROM_IPOD)])
        controller.start_execution(SyncExecutionIntent(drop, manual_add_only=True))
        self.assertEqual(len(failures), 1)
        self.assertIsNone(controller._execute_worker)

    def test_podcast_drop_and_toolbar_use_separate_routes(self):
        drops, reviews = [], []
        browser = SimpleNamespace(
            _current_ipod_tracks=lambda: [], _store=None, _set_action_status=lambda _: None,
            podcast_drop_requested=SimpleNamespace(emit=drops.append),
            podcast_sync_requested=SimpleNamespace(emit=reviews.append),
        )
        episode = PodcastEpisode("episode", title="Selected", audio_url="https://example.test/episode.mp3")
        feed = PodcastFeed("https://example.test/feed", title="Show", episodes=[episode])
        PodcastBrowser._build_and_emit_refs(browser, [(0, episode, feed)], immediate=True)
        self.assertEqual(len(drops), 1)
        self.assertTrue(can_transfer_drop_immediately(drops[0]))
        self.assertFalse(reviews)
        PodcastBrowser._build_and_emit_refs(browser, [(0, episode, feed)])
        self.assertEqual(len(reviews), 1)
        self.assertEqual(len(drops), 1)


if __name__ == "__main__":
    unittest.main()
