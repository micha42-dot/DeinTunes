"""Device-specific, opt-in sync policies and read-only session inventories."""
from __future__ import annotations

import json
import os
import sqlite3
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
from dataclasses import asdict, dataclass
from pathlib import Path

from iopenpod.infrastructure.media_folders import normalize_media_folder_entries
from iopenpod.sync._formats import AUDIO_EXTENSIONS
from iopenpod.sync.contracts import StorageSummary, SyncAction, SyncItem, SyncPlan

MODES = {"manual", "mirror", "session"}


@dataclass(frozen=True)
class DeviceSyncPolicy:
    music: str = "manual"
    podcasts: str = "manual"
    folders: tuple = ()

    def __post_init__(self):
        if self.music not in MODES or self.podcasts not in MODES | {"rules"}:
            raise ValueError("Unbekannter Sync-Modus; keine Übertragung gestartet.")


def policy_device_key(session) -> str:
    """Never associate destructive preferences with a reusable drive letter/model."""
    for attr in ("firewire_guid", "serial"):
        value = str(getattr(session.identity, attr, "") or "").strip().casefold()
        if value:
            return f"{attr}:{value}"
    value = str(getattr(session.storage, "volume_identity_key", "") or "")
    if value:
        return f"volume:{value}"
    raise ValueError("Dieser iPod hat noch keine verlässliche Gerätekennung. Bitte neu einlesen; bis dahin bleibt die Verwaltung manuell.")


class SyncPolicyStore:
    """Transactional host-side preferences; saving a policy never writes an iPod."""
    def __init__(self, path):
        self.path = Path(path)
        self.path.parent.mkdir(parents=True, exist_ok=True)
        with self._connect() as db:
            db.execute("CREATE TABLE IF NOT EXISTS policies (device TEXT PRIMARY KEY, value TEXT NOT NULL)")

    @contextmanager
    def _connect(self):
        db = sqlite3.connect(self.path)
        try:
            with db:
                yield db
        finally:
            db.close()

    def get(self, key):
        with self._connect() as db:
            row = db.execute("SELECT value FROM policies WHERE device = ?", (key,)).fetchone()
        if row is None:
            return DeviceSyncPolicy()
        value = json.loads(row[0])
        return DeviceSyncPolicy(value["music"], value["podcasts"], tuple(value["folders"]))

    def save(self, key, policy):
        with self._connect() as db:
            db.execute("INSERT INTO policies VALUES (?, ?) ON CONFLICT(device) DO UPDATE SET value=excluded.value",
                       (key, json.dumps(asdict(policy))))

    def all_folders(self):
        with self._connect() as db:
            rows = db.execute("SELECT value FROM policies").fetchall()
        return [folder for row in rows for folder in json.loads(row[0])["folders"]]


def path_key(path):
    return os.path.normcase(os.path.realpath(path))


def scan_audio(entries, *, missing_ok=False):
    """Complete filename inventory. An unreadable source must not become an empty mirror."""
    paths = set()
    def fail(error):
        raise error
    for entry in normalize_media_folder_entries(entries):
        root = Path(entry.directory)
        if not root.is_dir():
            if missing_ok and not root.exists():
                continue
            raise OSError(f"Quellordner nicht erreichbar: {root}")
        for directory, dirs, names in os.walk(root, onerror=fail, followlinks=False):
            # Links/junctions are not silently followed into another library.
            for name in dirs:
                candidate = Path(directory) / name
                if candidate.is_symlink() or getattr(candidate, "is_junction", lambda: False)():
                    raise OSError(f"Verknüpfter Quellordner muss separat gewählt werden: {candidate}")
            for name in names:
                file = Path(directory) / name
                if file.suffix.lower() in AUDIO_EXTENSIONS:
                    file.stat()
                    if file.is_symlink():
                        raise OSError(f"Verknüpfte Quelldatei muss separat importiert werden: {file}")
                    paths.add(path_key(file))
            if not entry.recurse:
                break
    return frozenset(paths)


class SessionInventory:
    """Baselines persist for this app run, across device switches and theme rebuilds."""
    def __init__(self):
        self._pool = ThreadPoolExecutor(max_workers=1, thread_name_prefix="podsync-inventory")
        self._baselines = {}

    def observe(self, entries, *, missing_ok=False):
        for entry in normalize_media_folder_entries(entries):
            key = (path_key(entry.directory), entry.recurse)
            if key not in self._baselines:
                self._baselines[key] = self._pool.submit(scan_audio, [entry], missing_ok=missing_ok)

    def additions(self, entries, *, missing_ok=False):
        baseline = set()
        for entry in normalize_media_folder_entries(entries):
            key = (path_key(entry.directory), entry.recurse)
            if key not in self._baselines:
                raise ValueError("Für diesen neuen Quellordner fehlt der Sitzungsbeginn. Einstellungen speichern und danach neue Dateien hinzufügen.")
            baseline.update(self._baselines[key].result())
        return scan_audio(entries, missing_ok=missing_ok) - baseline

    def close(self):
        self._pool.shutdown(wait=False, cancel_futures=True)


def is_music(item):
    track = item.pc_track
    if track is not None and any(getattr(track, key, False) for key in ("is_video", "is_podcast", "is_audiobook")):
        return False
    device_track = item.ipod_track
    return not device_track or int(device_track.get("media_type", 1) or 1) == 1


def clear_housekeeping(plan):
    """Syncing a selection is not permission to clean unrelated device content."""
    plan.integrity_report = None
    plan._integrity_removals = []
    plan._stale_mapping_entries = []
    plan._mapping_requires_persistence = False
    plan.photo_plan = None
    plan.rockbox_metadata_pass = False


def recalculate_storage(plan):
    plan.storage = StorageSummary(
        bytes_to_add=sum(i.planned_add_size for i in plan.to_add),
        bytes_to_remove=sum(i.planned_remove_size for i in plan.to_remove),
        bytes_to_update=sum(i.planned_update_growth for i in plan.to_update_file),
    )
    return plan


def scope_music_plan(plan, mode, new_paths=frozenset()):
    clear_housekeeping(plan)
    for name in ("to_add", "to_remove", "to_update_file", "to_update_metadata", "to_update_artwork"):
        items = [item for item in getattr(plan, name) if is_music(item)]
        if mode == "session":
            items = [item for item in items if name == "to_add" and path_key(item.source_path) in new_paths]
        setattr(plan, name, items if mode != "manual" else [])
    plan.to_sync_playcount = []
    plan.to_sync_rating = []
    plan.playlists_to_add = []
    plan.playlists_to_edit = []
    plan.playlists_to_remove = []
    return recalculate_storage(plan)


def protect_manual_selection(plan):
    """Manual imports cannot inherit folder-diff removals or podcast retention."""
    photos = plan.photo_plan
    clear_housekeeping(plan)
    # Selective photo imports are explicit user selections, not a mirror.
    plan.photo_plan = photos
    plan.to_remove = []
    plan.playlists_to_remove = []
    return recalculate_storage(plan)


def bind_review(plan, session, generation=None):
    plan.review_device_path = session.device_path or ""
    try:
        plan.review_device_key = policy_device_key(session)
    except ValueError:
        plan.review_device_key = ""
    plan.review_database_generation = generation


def validate_review_target(plan, session, generation=None):
    if plan.review_device_path and path_key(plan.review_device_path) != path_key(session.device_path or ""):
        raise ValueError("Der Ziel-iPod wurde gewechselt. Bitte eine neue Sync-Vorschau erstellen.")
    if plan.review_device_key and plan.review_device_key != policy_device_key(session):
        raise ValueError("Die Gerätekennung hat sich geändert. Bitte eine neue Sync-Vorschau erstellen.")
    if plan.review_database_generation is not None and plan.review_database_generation != generation:
        raise ValueError("Die iPod-Datenbank hat sich seit der Vorschau geändert. Bitte erneut vergleichen.")


def local_podcast_plan(feeds, ipod_tracks, store, mode, new_paths=frozenset()):
    from iopenpod.podcasts.podcast_sync import build_podcast_sync_plan
    if mode == "manual":
        return SyncPlan()
    local = []
    for feed in feeds:
        for episode in feed.episodes:
            if episode.status == "downloading":
                continue
            if episode.downloaded_path:
                path = Path(episode.downloaded_path)
                # A referenced missing file is an error, not consent to delete its iPod copy.
                if not path.is_file():
                    raise OSError(f"Podcast-Datei fehlt: {path}. Downloadzustand zuerst prüfen.")
                with path.open("rb"):
                    pass
                if mode == "mirror" or path_key(path) in new_paths:
                    local.append((episode, feed))
    plan = build_podcast_sync_plan(local, ipod_tracks, store)
    if mode == "mirror":
        urls = {ep.audio_url for ep, _ in local if ep.audio_url}
        titles = {(ep.title.casefold(), feed.title.casefold()) for ep, feed in local}
        for track in ipod_tracks:
            if not int(track.get("media_type", 0)) & 4:
                continue
            present = track.get("Podcast Enclosure URL", "") in urls or (str(track.get("Title", "")).casefold(), str(track.get("Album", "")).casefold()) in titles
            if not present:
                plan.to_remove.append(SyncItem(SyncAction.REMOVE_FROM_IPOD,
                    db_track_id=track.get("db_track_id", track.get("db_id")), ipod_track=track,
                    description=f"Nicht lokal vorhanden: {track.get('Title', 'Podcast')}"))
    return recalculate_storage(plan)
