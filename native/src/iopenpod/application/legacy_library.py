"""Read-only import planning for the retired web library, applied on restart."""
import hashlib
import json
import sqlite3
import tempfile
import zipfile
from contextlib import closing
from datetime import datetime
from pathlib import Path

from iopenpod.application.library_backup import apply_pending_restore, atomic_bytes, metadata_paths, pending_path, schedule_restore
from iopenpod.application.local_playlists import LocalPlaylistStore
from iopenpod.infrastructure.media_folders import media_folder_entries_to_settings
from iopenpod.infrastructure.settings_paths import default_data_dir
from iopenpod.podcasts.models import PodcastEpisode, PodcastFeed


def migration_path():
    return Path(default_data_dir()) / "pending-legacy-import.json"


def inspect_legacy(database):
    database = Path(database).resolve()
    with closing(sqlite3.connect(database.as_uri() + "?mode=ro", uri=True)) as connection:
        connection.row_factory = sqlite3.Row
        connection.execute("BEGIN")
        tables = {row[0] for row in connection.execute("SELECT name FROM sqlite_master WHERE type='table'")}
        if not {"podcasts", "episodes", "music_tracks"} <= tables:
            raise ValueError("Keine Datenbank der bisherigen PodSync-Webversion.")
        rows = {table: [dict(row) for row in connection.execute(f"SELECT * FROM {table}")] if table in tables else [] for table in ("podcasts", "episodes", "music_tracks", "playlists", "playlist_items", "sync_queue")}

    def media_path(value):
        if not value:
            return ""
        path = Path(value)
        return str(path if path.is_absolute() else database.parent / path)

    media = {("music", row["id"]): media_path(row["file_path"]) for row in rows["music_tracks"]}
    episodes = {}
    for row in rows["episodes"]:
        path = media_path(row.get("download_path"))
        media[("episode", row["id"])] = path
        raw_date = row.get("pub_date") or row.get("published") or ""
        try:
            date = datetime.fromisoformat(str(raw_date).replace("Z", "+00:00")).timestamp()
        except ValueError:
            date = 0
        episode = PodcastEpisode(
            guid=row.get("audio_url") or f"legacy-{row['id']}", title=row.get("title") or "",
            audio_url=row.get("audio_url") or "", description=row.get("notes") or "",
            pub_date=date, duration_seconds=int(row.get("duration_sec") or 0),
            downloaded_path=path if path and Path(path).is_file() else "",
            listened_override=bool(row.get("played")),
        )
        episode.status = "downloaded" if episode.downloaded_path else "not_downloaded"
        episodes.setdefault(row["podcast_id"], []).append(episode.to_dict())
    feeds = []
    for row in rows["podcasts"]:
        if not row.get("feed_url"):
            continue
        feed = PodcastFeed(feed_url=row["feed_url"], title=row.get("title") or "", author=row.get("author") or "", artwork_url=row.get("image_url") or "").to_dict()
        feed["episodes"] = episodes.get(row["id"], [])
        feeds.append(feed)
    playlists = []
    for row in rows["playlists"]:
        identifier = int.from_bytes(hashlib.sha256(f"{database}:{row['id']}".encode()).digest()[:8], "big") & ((1 << 62) - 1)
        paths = [media.get((item["kind"], item["media_id"]), "") for item in rows["playlist_items"] if item["playlist_id"] == row["id"]]
        playlists.append({"playlist_id": identifier, "Title": row["name"], "local_paths": [path for path in paths if path]})
    roots = sorted({str(Path(path).parent) for (kind, _), path in media.items() if kind == "music" and path and Path(path).is_file()})
    return {"source": str(database), "feeds": feeds, "music_folders": roots, "playlists": playlists,
            "queue_history": rows["sync_queue"], "missing_files": sum(bool(path) and not Path(path).is_file() for path in media.values())}


def schedule_migration(plan):
    if pending_path().exists():
        raise ValueError("Eine Wiederherstellung ist bereits vorgemerkt. Bitte zuerst DeinTunes neu starten.")
    atomic_bytes(migration_path(), json.dumps(plan, ensure_ascii=False).encode("utf-8"))


def apply_pending_migration():
    pending = migration_path()
    if not pending.exists():
        return None
    plan = json.loads(pending.read_bytes())
    paths = metadata_paths()
    settings = json.loads(paths["settings.json"].read_bytes()) if paths["settings.json"].exists() else {}
    entries = settings.get("media_folders") or ([settings["media_folder"]] if settings.get("media_folder") else [])
    settings["media_folders"] = media_folder_entries_to_settings([*entries, *plan["music_folders"]])
    catalog = json.loads(paths["subscriptions.json"].read_bytes()) if paths["subscriptions.json"].exists() else {"version": 1, "feeds": []}
    by_url = {feed["feed_url"]: feed for feed in catalog["feeds"]}
    for feed in plan["feeds"]:
        current = by_url.get(feed["feed_url"])
        if current is None:
            catalog["feeds"].append(feed)
            by_url[feed["feed_url"]] = feed
        else:
            known = {episode.get("audio_url") or episode["guid"] for episode in current.get("episodes", [])}
            current.setdefault("episodes", []).extend(episode for episode in feed["episodes"] if (episode.get("audio_url") or episode["guid"]) not in known)
    with tempfile.TemporaryDirectory(prefix="podsync-legacy-") as folder:
        stage = Path(folder)
        playlist_path = stage / "playlists.sqlite3"
        if paths["playlists.sqlite3"].exists():
            with closing(sqlite3.connect(paths["playlists.sqlite3"].as_uri() + "?mode=ro", uri=True)) as source, closing(sqlite3.connect(playlist_path)) as target:
                source.backup(target)
        store = LocalPlaylistStore(playlist_path)
        known_ids = {item["playlist_id"] for item in store.all()}
        for playlist in plan["playlists"]:
            if playlist["playlist_id"] not in known_ids:
                store.save(playlist)
        archive_path = stage / "import.zip"
        with zipfile.ZipFile(archive_path, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("manifest.json", json.dumps({"version": 1, "kind": "podsync-library-metadata", "files": ["settings.json", "subscriptions.json", "playlists.sqlite3"]}))
            archive.writestr("settings.json", json.dumps(settings))
            archive.writestr("subscriptions.json", json.dumps(catalog))
            archive.write(playlist_path, "playlists.sqlite3")
        schedule_restore(archive_path)
        safety = apply_pending_restore()
    history = Path(default_data_dir()) / "legacy-import-history.json"
    atomic_bytes(history, json.dumps(plan, ensure_ascii=False, indent=2).encode("utf-8"))
    pending.unlink()
    return safety
