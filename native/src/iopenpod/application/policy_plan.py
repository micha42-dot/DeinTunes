"""Background planning for explicitly enabled per-device sync modes."""
from PyQt6.QtCore import QThread, pyqtSignal

from iopenpod.application.sync_policy import (
    local_podcast_plan,
    recalculate_storage,
    scan_audio,
    scope_music_plan,
)
from iopenpod.sync.contracts import SyncPlan


class PolicyPlanWorker(QThread):
    progress = pyqtSignal(str, int, int, str)
    finished = pyqtSignal(object)
    error = pyqtSignal(str)

    def __init__(self, request, intent, podcast_input):
        super().__init__()
        self.request = request
        self.intent = intent
        self.podcast_input = podcast_input

    def run(self):
        try:
            plan = self.build()
            if not self.isInterruptionRequested():
                self.finished.emit(plan)
        except Exception as exc:
            if not self.isInterruptionRequested():
                self.error.emit(str(exc))

    def build(self):
        from iopenpod.infrastructure.media_folders import normalize_media_folder_entries
        from iopenpod.sync.core import EngineOperation, EngineOptions, EngineRequest, SyncEngine

        policy = self.intent.policy
        request = self.request
        plan = SyncPlan()
        if policy.music != "manual":
            folders = [{"directory": e.directory, "recurse": e.recurse, "media_types": ["music"]}
                       for e in normalize_media_folder_entries(policy.folders)]
            if not folders:
                raise ValueError("Bitte zuerst die lokalen Musikordner für diesen iPod wählen.")
            before = scan_audio(folders)
            new_paths = self.intent.inventory.additions(folders) if policy.music == "session" else frozenset()
            self.progress.emit("scan", 0, 0, "Lokale Musik mit dem iPod vergleichen…")
            if policy.music == "mirror":
                from iopenpod.application.sync_policy import path_key
                from iopenpod.sync.pc_library import PCLibrary
                parsed = {path_key(track.path) for track in PCLibrary(folders).scan(
                    include_video=False, is_cancelled=self.isInterruptionRequested)}
                if self.isInterruptionRequested():
                    return SyncPlan()
                if parsed != before:
                    raise ValueError("Spiegelung angehalten: Nicht alle lokalen Audiodateien konnten gelesen werden. Es wird nichts gelöscht.")
            def progress(event):
                legacy = event.legacy_event
                if isinstance(legacy, tuple) and len(legacy) == 4:
                    self.progress.emit(*legacy)
            plan = SyncEngine().compute_plan(EngineRequest(
                operation=EngineOperation.PLAN, ipod_path=request.ipod_path,
                pc_folders=tuple(folders), ipod_tracks=tuple(request.ipod_tracks),
                options=EngineOptions(supports_video=False, supports_podcast=False, supports_photo=False,
                    sync_workers=request.sync_workers, fpcalc_path=request.fpcalc_path,
                    transcode_options=request.transcode_options,
                    allowed_paths=new_paths if policy.music == "session" else None,
                    selected_playlist_paths=frozenset()),
                progress_callback=progress, is_cancelled=self.isInterruptionRequested,
            ))
            if self.isInterruptionRequested():
                return SyncPlan()
            if policy.music == "mirror" and (plan.fingerprint_errors or plan.unresolved_collisions):
                raise ValueError("Musik-Spiegelung angehalten: Dateien konnten nicht eindeutig zugeordnet werden. Bitte zunächst die Mediendateien prüfen.")
            if scan_audio(folders) != before:
                raise ValueError("Die lokale Mediathek hat sich beim Vergleich geändert. Bitte die Vorschau erneut erstellen.")
            plan = scope_music_plan(plan, policy.music, new_paths)
        if self.isInterruptionRequested():
            return SyncPlan()
        if policy.podcasts != "manual":
            source = self.podcast_input
            if source is None:
                raise ValueError("Podcast-Mediathek ist noch nicht geladen. Bitte zuerst Podcasts öffnen und erneut versuchen.")
            self.progress.emit("podcast_sync", 0, 0, "Podcast-Änderungen vorbereiten…")
            if policy.podcasts == "rules":
                from iopenpod.podcasts.podcast_sync import build_podcast_managed_plan
                podcasts = build_podcast_managed_plan(list(source.feeds), request.ipod_tracks, source.store)
            else:
                new_paths = frozenset()
                if policy.podcasts == "mirror":
                    # An unplugged/moved host cache is not an intentionally empty library.
                    scan_audio([str(source.store.download_cache_root)])
                if policy.podcasts == "session":
                    new_paths = self.intent.inventory.additions([str(source.store.download_cache_root)], missing_ok=True)
                podcasts = local_podcast_plan(source.feeds, request.ipod_tracks, source.store, policy.podcasts, new_paths)
            plan.to_add.extend(podcasts.to_add)
            plan.to_remove.extend(podcasts.to_remove)
        # Retention applies only to explicitly enabled podcast rules; no maintenance side effects.
        return recalculate_storage(plan)
