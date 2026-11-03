"""Host-owned subscriptions, independent of device presence and device writes."""
from __future__ import annotations

import json
import math
import os
import tempfile
import threading
from functools import wraps
from pathlib import Path

import orjson

from iopenpod.device.durability import durable_unlink
from iopenpod.device.path_safety import UnsafeHostPathError, resolve_host_path
from iopenpod.device.write_guard import DeviceWriteSafetyError
from iopenpod.infrastructure.settings_paths import default_data_dir

from .subscription_store import SubscriptionStore


def _locked(operation):
    @wraps(operation)
    def call(self, *args, **kwargs):
        with self._lock:
            return operation(self, *args, **kwargs)
    return call


class LocalSubscriptionStore(SubscriptionStore):
    def __init__(self, download_cache_dir: str = "", *, root: Path | None = None):
        self._lock = threading.RLock()
        super().__init__("", download_cache_dir)
        self.root = root or Path(default_data_dir()) / "library" / "podcasts"
        self._podcast_dir = str(self.root)
        self._json_path = str(self.root / "subscriptions.json")
        self.download_directory = ""
        self.imported_devices = set()
        self._download_roots = {str(self.root / "downloads")}

    @_locked
    def load(self):
        try:
            feeds = super().load()
            self._apply_listening_state()
            return feeds
        except Exception:
            self._loaded = False
            raise

    def _listening_path(self):
        return resolve_host_path(self.root, (self.root / "listening.sqlite3").absolute())

    def _apply_listening_state(self):
        from .listening_store import read_states

        states = read_states(self._listening_path())
        if states:
            for feed in self._feeds:
                for episode in feed.episodes:
                    state = states.get((feed.feed_url, episode.guid))
                    if state is not None:
                        episode.play_count, episode.last_played, episode.listened_override = state

    @_locked
    def save_listening_state(self, episode_refs):
        """Persist only selected current episodes; never rewrite RSS descriptions."""
        from .listening_store import write_states

        self._ensure_loaded()
        refs = list(episode_refs)
        current = {feed.feed_url: feed for feed in self._feeds}
        selected_feeds = {feed.feed_url: feed for feed, _ in refs}
        members = {url: {id(ep) for ep in feed.episodes} for url, feed in selected_feeds.items()}
        rows = []
        for feed, episode in refs:
            if current.get(feed.feed_url) is not feed or id(episode) not in members[feed.feed_url]:
                raise ValueError("Podcast listening update no longer belongs to the current catalog.")
            rows.append((feed.feed_url, episode.guid, episode.play_count, episode.last_played, episode.listened_override))
        write_states(self._listening_path(), rows)

    def _load_extra_metadata(self, payload):
        roots = payload.get("download_roots", [])
        if not isinstance(roots, list) or any(not isinstance(root, str) or not root for root in roots):
            raise ValueError("Ungültige Podcast-Downloadordner.")
        self.download_directory = str(payload.get("download_directory") or "")
        self.imported_devices = set(payload.get("imported_devices") or [])
        self._download_roots = set(roots) | {str(self.root / "downloads"), str(self.download_cache_root)}

    @_locked
    def change_download_directory(self, directory):
        """Retain guarded access to previous roots; never move existing audio."""
        self._ensure_loaded()
        previous = self.download_directory, set(self._download_roots)
        self._download_roots.add(str(self.download_cache_root))
        self.download_directory = str(Path(directory).absolute())
        try:
            self.save()
        except Exception:
            self.download_directory, self._download_roots = previous
            raise

    @_locked
    def remove_episode_download(self, downloaded_path):
        self._ensure_loaded()
        roots = {str(self.download_cache_root), *self._download_roots}
        for root in roots:
            try:
                candidate = resolve_host_path(root, downloaded_path)
            except (OSError, TypeError, UnsafeHostPathError):
                continue
            durable_unlink(candidate, missing_ok=True)
            return
        raise DeviceWriteSafetyError("Podcast-Datei liegt außerhalb der bestätigten Downloadordner oder in einer Verknüpfung. Nicht entfernt.")

    @_locked
    def import_device_once(self, path: str, device_key: str) -> int:
        """Read legacy device subscriptions once; never write to the device."""
        self._ensure_loaded()
        if device_key in self.imported_devices:
            return 0
        device_store = SubscriptionStore(path)
        existing = {feed.feed_url for feed in self._feeds}
        additions = [feed for feed in device_store.load() if feed.feed_url not in existing]
        for feed in additions:
            if feed.artwork_path:
                try:
                    source = resolve_host_path(device_store.podcast_dir, Path(device_store.podcast_dir) / feed.artwork_path)
                    self._atomic_write(Path(feed.artwork_path), source.read_bytes())
                except (ValueError, OSError):
                    feed.artwork_path = ""
        previous = list(self._feeds)
        self._feeds.extend(additions)
        self.imported_devices.add(device_key)
        try:
            self.save()
        except Exception:
            self._feeds = previous
            self.imported_devices.discard(device_key)
            raise
        return len(additions)

    @_locked
    def add_feed(self, feed):
        return super().add_feed(feed)

    @_locked
    def add_feeds(self, feeds):
        """Import a batch with one atomic save, preserving existing subscriptions."""
        from .subscription_import import feed_key

        self._ensure_loaded()
        existing = {feed_key(feed.feed_url) for feed in self._feeds}
        additions = []
        for feed in feeds:
            key = feed_key(feed.feed_url)
            if key not in existing:
                existing.add(key)
                additions.append(feed)
        if not additions:
            return set()
        previous = self._feeds
        self._feeds = [*previous, *additions]
        try:
            self.save()
        except Exception:
            self._feeds = previous
            raise
        return {feed.feed_url for feed in additions}

    @_locked
    def update_feed(self, feed):
        # A stale background refresh may not undo an unsubscribe.
        if self.get_feed(feed.feed_url) is not None:
            super().update_feed(feed)

    @_locked
    def update_feeds(self, feeds):
        return super().update_feeds([feed for feed in feeds if self.get_feed(feed.feed_url) is not None])

    @property
    def download_cache_root(self) -> Path:
        # User-owned offline audio is separate from the expendable sync cache.
        return Path(self.download_directory) if self.download_directory else self.root / "downloads"

    def prune_download_cache(self, feeds=None) -> int:
        """Local downloads are retained until the user explicitly removes them."""
        return 0

    def _atomic_write(self, relative: Path, data: bytes) -> Path:
        self.root.mkdir(parents=True, exist_ok=True)
        target = resolve_host_path(self.root, self.root / relative)
        target.parent.mkdir(parents=True, exist_ok=True)
        if relative == Path("subscriptions.json") and target.exists():
            previous = target.read_bytes()
            try:
                existing = orjson.loads(previous)
            except orjson.JSONDecodeError:
                # Preserve the previous reader's accepted legacy number syntax.
                # Malformed data still raises before either catalog is replaced.
                existing = json.loads(previous)
            if not isinstance(existing, dict) or not isinstance(existing.get("feeds", []), list):
                raise DeviceWriteSafetyError("The existing podcast catalog is malformed. Both catalog files were left unchanged.")
            self._atomic_write(Path("subscriptions.previous.json"), previous)
        descriptor, temporary = tempfile.mkstemp(prefix=".podsync-", dir=target.parent)
        try:
            with os.fdopen(descriptor, "wb") as stream:
                stream.write(data)
                stream.flush()
                os.fsync(stream.fileno())
            os.replace(temporary, target)
        finally:
            if os.path.exists(temporary):
                os.unlink(temporary)
        return target

    @_locked
    def save(self) -> None:
        self._ensure_loaded()
        # Fresh RSS/background snapshots may not overwrite a later listening edit.
        self._apply_listening_state()
        self._download_roots.add(str(self.download_cache_root))
        feeds = []
        legacy_numbers = False
        for feed in self._feeds:
            data = feed.to_dict(include_episodes=False)
            data["description"] = feed.description
            legacy_numbers |= _has_nonfinite_number(data.values())
            # Keep the complete catalog for offline browsing. Device IDs/status
            # are transient and must never identify tracks on a different iPod.
            data["episodes"] = []
            for episode in feed.episodes:
                entry = episode.to_dict()
                legacy_numbers |= _has_nonfinite_number(entry.values())
                entry["ipod_db_track_id"] = 0
                if entry.get("status") in ("on_ipod", "downloading"):
                    entry["status"] = "downloaded" if episode.downloaded_path and Path(episode.downloaded_path).is_file() else "not_downloaded"
                data["episodes"].append(entry)
            feeds.append(data)
        payload = {"version": 1, "download_directory": self.download_directory, "download_roots": sorted(self._download_roots), "imported_devices": sorted(self.imported_devices), "feeds": feeds}
        encoded = None
        if not legacy_numbers:
            try:
                encoded = orjson.dumps(payload)
            except orjson.JSONEncodeError:
                # The standard encoder also supports integers beyond 64 bits.
                # Unsupported objects continue to fail without replacing files.
                pass
        if encoded is None:
            encoded = json.dumps(payload, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
        self._atomic_write(Path("subscriptions.json"), encoded)

    def _write_artwork_bytes(self, relative_path: Path, data: bytes) -> Path:
        return self._atomic_write(relative_path, data)

    def load_display_artwork(self, source):
        """Populate the disk cache on the artwork worker, independent of import."""
        from .artwork import load_artwork_bytes
        from .models import PodcastFeed

        with self._lock:
            matching = next((feed for feed in self.get_feeds() if feed.artwork_url == source), None)
            snapshot = PodcastFeed(feed_url=matching.feed_url, artwork_url=source) if matching else None
        if snapshot is not None:
            path = self.cache_feed_artwork(snapshot)
            return load_artwork_bytes(path) if path else None
        return load_artwork_bytes(source, self.podcast_dir)

    @_locked
    def remove_feed(self, feed_url: str):
        self._ensure_loaded()
        removed = self.get_feed(feed_url)
        self._feeds = [feed for feed in self._feeds if feed.feed_url != feed_url]
        self.save()
        # Unsubscribing is not permission to delete already downloaded audio.
        return removed


def _has_nonfinite_number(values):
    # orjson encodes NaN/Infinity as null. Never silently change old user data.
    return any(isinstance(value, float) and not math.isfinite(value) for value in values)
