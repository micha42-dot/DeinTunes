"""Validated metadata backups; restoration runs before any library is opened."""
from __future__ import annotations

import json
import os
import sqlite3
import tempfile
import zipfile
from contextlib import closing
from datetime import datetime
from pathlib import Path

from iopenpod.infrastructure.settings_paths import default_data_dir, get_settings_dir, get_settings_path


def metadata_paths():
    data = Path(default_data_dir())
    return {
        "settings.json": Path(get_settings_path()),
        "sync-policies.sqlite3": Path(get_settings_dir()) / "sync-policies.sqlite3",
        "subscriptions.json": data / "library/podcasts/subscriptions.json",
        "podcast-listening.sqlite3": data / "library/podcasts/listening.sqlite3",
        "playlists.sqlite3": data / "library/playlists.sqlite3",
        "playback.sqlite3": data / "library/playback.sqlite3",
    }


def atomic_bytes(path, contents):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temporary = tempfile.mkstemp(prefix=".podsync-", dir=path.parent)
    try:
        with os.fdopen(descriptor, "wb") as stream:
            stream.write(contents)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def create_backup(destination=None):
    if destination is None:
        destination = Path(default_data_dir()) / "library-backups" / f"library-{datetime.now():%Y%m%d-%H%M%S-%f}.zip"
    destination = Path(destination)
    if destination.resolve() in {path.resolve() for path in metadata_paths().values()}:
        raise ValueError("Eine Sicherung darf keine Bibliotheksdatei ersetzen.")
    with tempfile.TemporaryDirectory(prefix="podsync-metadata-") as folder:
        stage = Path(folder)
        files = []
        for name, source in metadata_paths().items():
            if not source.is_file():
                continue
            target = stage / name
            if source.suffix == ".sqlite3":
                with closing(sqlite3.connect(source.resolve().as_uri() + "?mode=ro", uri=True)) as reader, closing(sqlite3.connect(target)) as writer:
                    reader.backup(writer)
            else:
                contents = source.read_bytes()
                target.write_bytes(contents)
            files.append(name)
        archive_path = stage / "backup.zip"
        with zipfile.ZipFile(archive_path, "w", zipfile.ZIP_DEFLATED) as archive:
            archive.writestr("manifest.json", json.dumps({"version": 1, "kind": "podsync-library-metadata", "files": files}))
            for name in files:
                archive.write(stage / name, name)
        atomic_bytes(destination, archive_path.read_bytes())
    return destination


def read_backup(path):
    with zipfile.ZipFile(path) as archive:
        entries = archive.infolist()
        if len({entry.filename for entry in entries}) != len(entries):
            raise ValueError("Doppelte Dateien in der Sicherung.")
        if sum(entry.file_size for entry in entries) > 128 * 1024 * 1024:
            raise ValueError("Die Metadaten-Sicherung ist zu groß.")
        manifest = json.loads(archive.read("manifest.json"))
        if manifest.get("version") != 1 or manifest.get("kind") != "podsync-library-metadata":
            raise ValueError("Keine unterstützte DeinTunes-Metadaten-Sicherung.")
        names = manifest["files"]
        if not isinstance(names, list) or not names or len(set(names)) != len(names) or set(names) - metadata_paths().keys():
            raise ValueError("Unbekannte oder fehlende Bibliotheksdateien.")
        if {entry.filename for entry in entries} != set(names) | {"manifest.json"}:
            raise ValueError("Unerwartete Dateien in der Sicherung.")
        result = {name: archive.read(name) for name in names}
    for name, content in result.items():
        if name.endswith(".json"):
            data = json.loads(content)
            if not isinstance(data, dict):
                raise ValueError(f"Ungültige Metadaten: {name}")
            if name == "subscriptions.json":
                from iopenpod.podcasts.models import PodcastFeed
                if data.get("version") != 1 or not isinstance(data.get("feeds"), list):
                    raise ValueError("Ungültiger Podcast-Katalog.")
                for feed in data["feeds"]:
                    PodcastFeed.from_dict(feed)
        else:
            with tempfile.TemporaryDirectory(prefix="podsync-validate-") as folder:
                candidate = Path(folder) / name
                candidate.write_bytes(content)
                with closing(sqlite3.connect(candidate.as_uri() + "?mode=ro", uri=True)) as connection:
                    if connection.execute("PRAGMA integrity_check").fetchone()[0] != "ok":
                        raise ValueError(f"Beschädigte Datenbank: {name}")
                    table, columns = {
                        "sync-policies.sqlite3": ("policies", "device,value"),
                        "playlists.sqlite3": ("playlists", "id,payload"),
                        "playback.sqlite3": ("playback", "path,position,duration,listened,plays,last_played"),
                        "podcast-listening.sqlite3": ("listening", "feed_url,episode_key,play_count,last_played,listened_override"),
                    }[name]
                    connection.execute(f"SELECT {columns} FROM {table} LIMIT 0")
                    if connection.execute("SELECT 1 FROM sqlite_master WHERE type IN ('trigger','view')").fetchone():
                        raise ValueError("Unerwartete Datenbankobjekte in der Sicherung.")
                    if name == "podcast-listening.sqlite3":
                        from iopenpod.podcasts.listening_store import read_states
                        read_states(candidate)
    if "podcast-listening.sqlite3" in result and "subscriptions.json" not in result:
        raise ValueError("Podcast-Hörstände benötigen den zugehörigen Katalog.")
    return result


def pending_path():
    return Path(default_data_dir()) / "pending-library-restore.zip"


def schedule_restore(source):
    read_backup(source)
    atomic_bytes(pending_path(), Path(source).read_bytes())


def apply_pending_restore():
    pending = pending_path()
    if not pending.exists():
        return None
    contents = read_backup(pending)
    paths = metadata_paths()
    # This runs under the application's instance lock, before SQLite or widgets
    # are opened. Never redirect settings to a path from an older installation.
    if "settings.json" in contents:
        settings = json.loads(contents["settings.json"])
        settings["settings_dir"] = str(Path(get_settings_dir()))
        contents["settings.json"] = json.dumps(settings).encode("utf-8")
    safety = create_backup()
    # Old backups predate the journal. Their catalog must not inherit newer edits.
    if "subscriptions.json" in contents and "podcast-listening.sqlite3" not in contents:
        contents["podcast-listening.sqlite3"] = None
    previous = {name: paths[name].read_bytes() if paths[name].exists() else None for name in contents}
    applied = []
    try:
        for name, content in contents.items():
            target = paths[name]
            # WAL files must not survive replacement of their database. Capture
            # a checkpoint first, even if the previous application crashed.
            if target.suffix == ".sqlite3" and target.exists():
                with closing(sqlite3.connect(target)) as connection:
                    busy, _, _ = connection.execute("PRAGMA wal_checkpoint(TRUNCATE)").fetchone()
                    if busy:
                        raise RuntimeError("Die lokale Datenbank wird noch verwendet.")
                previous[name] = target.read_bytes()
            if content is None:
                target.unlink(missing_ok=True)
            else:
                atomic_bytes(target, content)
            applied.append(name)
    except Exception:
        for name in reversed(applied):
            if previous[name] is None:
                paths[name].unlink(missing_ok=True)
            else:
                atomic_bytes(paths[name], previous[name])
        raise
    pending.unlink()
    return safety
