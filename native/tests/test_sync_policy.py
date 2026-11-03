"""Real temporary media/SQLite files; no writes to attached devices."""
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
import wave

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))

from iopenpod.application.policy_plan import PolicyPlanWorker
from iopenpod.application.sync_policy import (
    DeviceSyncPolicy, SessionInventory, SyncPolicyStore, bind_review,
    local_podcast_plan, path_key, policy_device_key, protect_manual_selection,
    scan_audio, scope_music_plan, validate_review_target,
)
from iopenpod.application.jobs import SyncDiffRequest
from iopenpod.application.sync_session import PodcastPlanningInput, SyncPlanningIntent, SyncSessionController
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed
from iopenpod.podcasts.podcast_sync import build_podcast_managed_plan
from iopenpod.sync.contracts import SyncAction, SyncItem, SyncPlan
from iopenpod.sync.pc_library import PCLibrary
from iopenpod.sync.review_selection import build_filtered_sync_plan


class PolicyTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def audio(self, name):
        path = self.root / name
        path.parent.mkdir(exist_ok=True, parents=True)
        with wave.open(str(path), "wb") as stream:
            stream.setnchannels(1)
            stream.setsampwidth(2)
            stream.setframerate(8000)
            stream.writeframes(b"\0\0" * 8000)
        return path

    def episode(self, name, *, local=True):
        return PodcastEpisode(name, title=name, audio_url=f"https://example.test/{name}.wav",
                              downloaded_path=str(self.audio(name + ".wav")) if local else "",
                              status="downloaded" if local else "not_downloaded")

    @staticmethod
    def track(ep, ident=1):
        return {"media_type": 4, "Title": ep.title, "Album": "Show", "db_track_id": ident,
                "Podcast Enclosure URL": ep.audio_url, "size": 16044, "play_count_1": 2}

    @staticmethod
    def session(serial="one", path="E:/"):
        return SimpleNamespace(identity=SimpleNamespace(serial=serial, firewire_guid=""), storage=None, device_path=path)

    def test_new_device_is_manual_and_preferences_are_isolated_and_durable(self):
        store = SyncPolicyStore(self.root / "settings.sqlite3")
        self.assertEqual(store.get("a"), DeviceSyncPolicy())
        policy = DeviceSyncPolicy("mirror", "session", ({"directory": str(self.root)},))
        store.save("a", policy)
        reopened = SyncPolicyStore(store.path)
        self.assertEqual(reopened.get("a"), policy)
        self.assertEqual(reopened.get("b"), DeviceSyncPolicy())
        with self.assertRaises(ValueError):
            DeviceSyncPolicy(music="typo")

    def test_device_identity_does_not_follow_a_drive_letter(self):
        self.assertNotEqual(policy_device_key(self.session("one")), policy_device_key(self.session("two")))
        self.assertEqual(policy_device_key(self.session("one", "E:/")), policy_device_key(self.session("one", "F:/")))
        with self.assertRaises(ValueError):
            policy_device_key(self.session(""))

    def test_session_tracks_new_files_not_modified_or_existing_files(self):
        old = self.audio("old.wav")
        inventory = SessionInventory()
        self.addCleanup(inventory.close)
        folders = [str(self.root)]
        inventory.observe(folders)
        self.assertEqual(inventory.additions(folders), set())
        os.utime(old, None)
        new = self.audio("new.wav")
        self.assertEqual(inventory.additions(folders), {path_key(new)})
        # Reopening the preferences does not reset the session boundary.
        inventory.observe(folders)
        self.assertEqual(inventory.additions(folders), {path_key(new)})

    def test_missing_music_source_is_not_an_empty_mirror(self):
        with self.assertRaises(OSError):
            scan_audio([str(self.root / "offline")])

    def test_new_podcast_cache_is_observed_before_first_download(self):
        cache = self.root / "podcasts"
        inventory = SessionInventory()
        self.addCleanup(inventory.close)
        inventory.observe([str(cache)], missing_ok=True)
        self.assertEqual(inventory.additions([str(cache)], missing_ok=True), set())
        downloaded = self.audio("podcasts/first.wav")
        self.assertEqual(inventory.additions([str(cache)], missing_ok=True), {path_key(downloaded)})

    def test_podcast_defaults_do_not_enable_listened_deletion(self):
        feed = PodcastFeed("https://example.test/feed")
        self.assertFalse(feed.clear_when_listened)
        self.assertFalse(PodcastFeed.from_dict({"feed_url": feed.feed_url}).clear_when_listened)

    def test_podcast_mirror_only_uses_local_downloads_and_only_removes_podcasts(self):
        keep, add, remote = self.episode("keep"), self.episode("add"), self.episode("remote", local=False)
        feed = PodcastFeed("https://example.test/feed", title="Show", episodes=[keep, add, remote])
        ipod = [self.track(keep), self.track(remote, 2), {"media_type": 1, "Title": "Music", "db_track_id": 3}]
        plan = local_podcast_plan([feed], ipod, None, "mirror")
        self.assertEqual([i.pc_track.title for i in plan.to_add], ["add"])
        self.assertEqual([i.db_track_id for i in plan.to_remove], [2])
        self.assertTrue(Path(keep.downloaded_path).exists())

    def test_session_podcast_plan_is_additive_even_when_heard_rules_are_enabled(self):
        old, new = self.episode("old"), self.episode("new")
        feed = PodcastFeed("https://example.test/feed", title="Show", episodes=[old, new], clear_when_listened=True)
        plan = local_podcast_plan([feed], [self.track(old)], None, "session", {path_key(new.downloaded_path)})
        self.assertEqual([i.pc_track.title for i in plan.to_add], ["new"])
        self.assertFalse(plan.to_remove)
        again = local_podcast_plan([feed], [self.track(old), self.track(new, 2)], None, "session", {path_key(new.downloaded_path)})
        self.assertFalse(again.has_changes)

    def test_missing_referenced_download_aborts_podcast_mirror(self):
        episode = self.episode("missing")
        Path(episode.downloaded_path).unlink()
        with self.assertRaises(OSError):
            local_podcast_plan([PodcastFeed("feed", episodes=[episode])], [], None, "mirror")

    def test_manual_podcasts_do_not_read_or_delete_downloads(self):
        episode = PodcastEpisode("missing", downloaded_path="missing.wav")
        plan = local_podcast_plan([PodcastFeed("feed", episodes=[episode], clear_when_listened=True)], [], None, "manual")
        self.assertFalse(plan.has_changes)

    def test_explicit_reihenregeln_propose_heard_deletion(self):
        episode = self.episode("played", local=False)
        episode.status = "on_ipod"
        episode.ipod_db_track_id = 1
        feed = PodcastFeed("feed", title="Show", episodes=[episode], fill_mode="next", clear_when_listened=True)
        plan = build_podcast_managed_plan([feed], [self.track(episode)])
        self.assertEqual([i.db_track_id for i in plan.to_remove], [1])

    def test_session_music_scope_excludes_removals_updates_and_other_media(self):
        self.audio("song.wav")
        source = next(PCLibrary([str(self.root)]).scan(include_video=False))
        added = SyncItem(SyncAction.ADD_TO_IPOD, pc_track=source)
        removed = SyncItem(SyncAction.REMOVE_FROM_IPOD, ipod_track={"media_type": 1, "size": 5})
        plan = SyncPlan(to_add=[added], to_remove=[removed], to_update_file=[added], _integrity_removals=[removed], playlists_to_remove=[{"Title": "Keep"}])
        scope_music_plan(plan, "session", {path_key(source.path)})
        self.assertEqual(plan.to_add, [added])
        self.assertFalse(plan.to_remove or plan.to_update_file or plan._integrity_removals or plan.playlists_to_remove)

    def test_music_mirror_preserves_audiobooks_and_video(self):
        music = SyncItem(SyncAction.REMOVE_FROM_IPOD, ipod_track={"media_type": 1})
        other = [SyncItem(SyncAction.REMOVE_FROM_IPOD, ipod_track={"media_type": kind}) for kind in (2, 4, 8, 32, 64)]
        plan = scope_music_plan(SyncPlan(to_remove=[music] + other), "mirror")
        self.assertEqual(plan.to_remove, [music])

    def test_manual_selection_preserves_selected_playlist_and_photo_actions(self):
        photo = SimpleNamespace(thumb_bytes_to_add=0)
        plan = SyncPlan(to_remove=[SyncItem(SyncAction.REMOVE_FROM_IPOD)], playlists_to_add=[{"Title": "Selected"}], playlists_to_remove=[{"Title": "Keep"}], photo_plan=photo)
        protect_manual_selection(plan)
        self.assertFalse(plan.to_remove or plan.playlists_to_remove)
        self.assertEqual(plan.playlists_to_add, [{"Title": "Selected"}])
        self.assertIs(plan.photo_plan, photo)

    def test_review_binding_survives_selection_and_rejects_stale_or_other_device(self):
        plan = SyncPlan()
        bind_review(plan, self.session(), "generation1")
        filtered = build_filtered_sync_plan(plan, [])
        validate_review_target(filtered, self.session(), "generation1")
        with self.assertRaises(ValueError):
            validate_review_target(filtered, self.session("two"), "generation1")
        with self.assertRaises(ValueError):
            validate_review_target(filtered, self.session(), "generation2")

    def test_policy_worker_builds_actual_download_plan_without_music_engine(self):
        episode = self.episode("local")
        feed = PodcastFeed("feed", title="Show", episodes=[episode])
        intent = SyncPlanningIntent("policy", (), policy=DeviceSyncPolicy(podcasts="mirror"))
        source = PodcastPlanningInput((feed,), SimpleNamespace(download_cache_root=self.root))
        worker = PolicyPlanWorker(SyncDiffRequest("", []), intent, source)
        plan = worker.build()
        self.assertEqual(plan.to_add[0].pc_track.path, episode.downloaded_path)
        self.assertGreater(plan.storage.bytes_to_add, 0)
        self.assertFalse(plan.to_remove)

    def test_manual_planning_never_enters_managed_podcast_planner(self):
        session = self.session()
        controller = SyncSessionController(SimpleNamespace(device_path=session.device_path),
            SimpleNamespace(get_database_generation=lambda: None), None,
            SimpleNamespace(current_session=lambda: session), None,
            podcast_input_provider=lambda: self.fail("manual flow accessed managed podcasts"))
        worker = object()
        controller._planning_worker = worker
        controller._planning_intent = SyncPlanningIntent("selective", ())
        controller._planning_review = SyncPlan()
        bind_review(controller._planning_review, session)
        results = []
        controller.plan_ready.connect(results.append)
        controller._on_planning_finished(SyncPlan(to_remove=[SyncItem(SyncAction.REMOVE_FROM_IPOD)]), worker)
        self.assertEqual(len(results), 1)
        self.assertFalse(results[0].to_remove)


if __name__ == "__main__":
    unittest.main()
