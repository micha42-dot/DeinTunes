"""Host-owned playlist rules with the native evaluator and portable rule payloads."""
from __future__ import annotations

import base64
import copy
import json
import secrets
import sqlite3
from contextlib import closing
from pathlib import Path

from iopenpod.application.local_index import IndexedPCLibrary, MediaIndex
from iopenpod.infrastructure.settings_paths import default_data_dir
from iopenpod.sync.spl_evaluator import spl_update_from_parsed


def _encode_metadata(value):
    if isinstance(value, bytes):
        return {"_podsync_bytes": base64.b64encode(value).decode("ascii")}
    raise TypeError(f"Unsupported playlist metadata: {type(value).__name__}")


def _decode_metadata(value):
    if set(value) == {"_podsync_bytes"}:
        return base64.b64decode(value["_podsync_bytes"], validate=True)
    return value


class LocalPlaylistStore:
    def __init__(self, path=None):
        self.path = Path(path or Path(default_data_dir()) / "library/playlists.sqlite3")
        self.path.parent.mkdir(parents=True, exist_ok=True)
        with closing(sqlite3.connect(self.path)) as connection, connection:
            connection.execute("CREATE TABLE IF NOT EXISTS playlists (id INTEGER PRIMARY KEY, payload TEXT NOT NULL)")

    def all(self):
        with closing(sqlite3.connect(self.path)) as connection:
            return [json.loads(row[0], object_hook=_decode_metadata) for row in connection.execute("SELECT payload FROM playlists ORDER BY id")]

    def save(self, data, rows=None):
        data = copy.deepcopy(data)
        data.setdefault("playlist_id", secrets.randbits(61) | (1 << 61))
        if rows is not None and "smart_playlist_rules" in data:
            matches = evaluate(data, rows, self.all(), refresh=True)
            data["local_paths"] = [row["_path"] for row in matches]
        with closing(sqlite3.connect(self.path)) as connection, connection:
            connection.execute("INSERT OR REPLACE INTO playlists VALUES (?,?)", (data["playlist_id"], json.dumps(data, default=_encode_metadata)))
        return data

    def delete(self, playlist_id):
        with closing(sqlite3.connect(self.path)) as connection, connection:
            connection.execute("DELETE FROM playlists WHERE id=?", (playlist_id,))


def library_rows(tracks, podcast_store=None, *, extra_paths=(), is_cancelled=None):
    index = MediaIndex()
    tracks = list(tracks)
    known = {MediaIndex.key(track.path) for track in tracks}
    try:
        library = None
        for raw in extra_paths:
            if is_cancelled and is_cancelled():
                return []
            path = Path(raw)
            if path.is_file() and MediaIndex.key(path) not in known:
                if library is None:
                    library = IndexedPCLibrary([str(path.parent)], index)
                track = library._read_track(path, library_root=path.parent)
                if track is not None:
                    tracks.append(track)
                    known.add(MediaIndex.key(path))
        if podcast_store:
            for feed in podcast_store.get_feeds():
                for episode in feed.episodes:
                    if is_cancelled and is_cancelled():
                        return []
                    path = Path(episode.downloaded_path) if episode.downloaded_path else None
                    if path is not None and path.is_file() and MediaIndex.key(path) not in known:
                        if library is None:
                            library = IndexedPCLibrary([str(path.parent)], index)
                        track = library._read_track(path, library_root=path.parent)
                        if track is not None:
                            tracks.append(track)
                            known.add(MediaIndex.key(path))
        index.connection.commit()
        facts = index.facts()
    finally:
        index.close()
    rows = []
    for number, track in enumerate(tracks, 1):
        fact = facts.get(MediaIndex.key(track.path), {})
        rows.append({"track_id": number, "Title": track.title, "Artist": track.artist,
                     "Album": track.album, "Album Artist": track.album_artist or "", "Genre": track.genre or "",
                     "length": track.duration_ms, "size": track.size, "rating": track.rating or 0,
                     "play_count_1": track.play_count + fact.get("local_plays", 0),
                     "date_added": int(fact.get("date_added_unix", track.mtime)), "last_modified": int(track.mtime),
                     "year": track.year or 0, "bitrate": track.bitrate or 0, "sample_rate_1": track.sample_rate or 0,
                     "media_type": 2 if track.is_video else 8 if track.is_audiobook else 4 if track.is_podcast else 1,
                     "podcast_flag": int(track.is_podcast), "checked_flag": 0, "_path": track.path})
        row = rows[-1]
        for key, attr in {"Composer": "composer", "Comment": "comment", "Grouping": "grouping",
                          "Description Text": "description", "Category": "category", "Show": "show_name",
                          "Sort Title": "sort_name", "Sort Artist": "sort_artist", "Sort Album": "sort_album",
                          "Sort Album Artist": "sort_album_artist", "Sort Composer": "sort_composer", "Sort Show": "sort_show"}.items():
            row[key] = getattr(track, attr, "") or ""
        for key in ("track_number", "disc_number", "bpm", "season_number", "date_released"):
            row[key] = getattr(track, key, 0) or 0
        row.update(compilation_flag=int(bool(track.compilation)), has_artwork=int(bool(track.art_hash)),
                   last_played=int(fact.get("last_played", 0)), location_kind=1,
                   checked_flag=int(fact.get("unchecked", 0)), filetype=Path(track.path).suffix.lstrip(".").upper())
        if track.is_video:
            row["media_type"] = {"tv_show": 64, "music_video": 32}.get(track.video_kind, 2)
    by_path = {MediaIndex.key(row["_path"]): row for row in rows}
    if podcast_store:
        for feed in podcast_store.get_feeds():
            for episode in feed.episodes:
                path = Path(episode.downloaded_path) if episode.downloaded_path else None
                if path is None or not path.is_file():
                    continue
                previous = by_path.get(MediaIndex.key(path))
                row = previous if previous is not None else {"track_id": len(rows) + 1}
                row.update(Title=episode.title, Artist=feed.author, Album=feed.title, length=episode.duration_seconds * 1000,
                           size=path.stat().st_size, play_count_1=max(episode.play_count, row.get("play_count_1", 0)),
                           date_added=int(path.stat().st_mtime), date_released=episode.pub_date,
                           last_played=episode.last_played or row.get("last_played", 0),
                           media_type=4, podcast_flag=1, _path=str(path), checked_flag=row.get("checked_flag", 0))
                row.update({"Description Text": episode.description, "Category": feed.category or "",
                            "has_artwork": int(bool(feed.artwork_path or feed.artwork_url))})
                if previous is None:
                    rows.append(row)
                    by_path[MediaIndex.key(path)] = row
    return rows


def playlist_dependencies(playlist):
    """IDs used by active rules, including nested all/any groups."""
    if not playlist.get("smart_playlist_data", {}).get("check_rules", True):
        return set()
    def walk(group):
        for rule in group.get("rules", []):
            if "group" in rule:
                yield from walk(rule["group"])
            elif rule.get("field_id") == 0x28:
                yield int(rule.get("from_value", 0))
    return set(walk(playlist.get("smart_playlist_rules", {})))


def evaluate(playlist, rows, playlists=(), *, refresh=False, _stack=(), is_cancelled=None):
    playlist_id = playlist.get("playlist_id")
    if playlist_id is not None and playlist_id in _stack:
        raise ValueError("Die Playlist-Regeln enthalten einen Zirkelbezug.")
    prefs = playlist.get("smart_playlist_data", {})
    if "smart_playlist_rules" not in playlist or (not refresh and not prefs.get("live_update", True) and "local_paths" in playlist):
        lookup = {MediaIndex.key(row["_path"]): row for row in rows}
        return [lookup[MediaIndex.key(path)] for path in playlist.get("local_paths", []) if MediaIndex.key(path) in lookup]
    by_id = {item.get("playlist_id"): item for item in playlists}
    membership = {}
    for key in playlist_dependencies(playlist):
        if key not in by_id:
            raise ValueError(f"Eine verwendete Playlist fehlt (ID {key}). Bitte die Regel ändern.")
        membership[key] = {row["track_id"] for row in evaluate(by_id[key], rows, playlists, _stack=(*_stack, playlist_id), is_cancelled=is_cancelled)}
    evaluation_prefs = dict(prefs)
    if playlist.get("local_order") == "longest":
        evaluation_prefs["check_limits"] = False
    ids = spl_update_from_parsed(evaluation_prefs, playlist["smart_playlist_rules"], rows, membership, is_cancelled=is_cancelled)
    lookup = {row["track_id"]: row for row in rows}
    result = [lookup[key] for key in ids if key in lookup]
    if playlist.get("local_order") == "longest":
        result.sort(key=lambda row: row.get("length", 0), reverse=True)
        if prefs.get("check_limits"):
            from iopenpod.sync.spl_evaluator import _track_limit_capacity, _track_limit_value
            total, limited = 0, []
            capacity = _track_limit_capacity(prefs.get("limit_type", 3), prefs.get("limit_value", 25))
            for row in result:
                contribution = _track_limit_value(row, prefs.get("limit_type", 3))
                if total + contribution <= capacity:
                    total += contribution
                    limited.append(row)
            result = limited
    if playlist.get("local_order") != "longest":
        from iopenpod.sync._playlist_builder import sort_tracks_by_order
        result = sort_tracks_by_order(result, playlist.get("sort_order", 1))
    return result


def transfer_payloads(playlist, rows, playlists):
    """Include referenced playlists in dependency order, preserving their IDs."""
    by_id = {item.get("playlist_id"): item for item in playlists}
    result, visited, active = [], set(), set()
    def visit(item):
        key = item.get("playlist_id")
        if key in active:
            raise ValueError("Die Playlist-Regeln enthalten einen Zirkelbezug.")
        if key in visited:
            return
        active.add(key)
        for dependency in sorted(playlist_dependencies(item)):
            if dependency not in by_id:
                raise ValueError("Eine verwendete Playlist fehlt. Bitte die Regel ändern.")
            visit(by_id[dependency])
        result.append(device_payload(item, evaluate(item, rows, playlists)))
        active.remove(key)
        visited.add(key)
    visit(playlist)
    return result


def device_payload(playlist, matches):
    payload = copy.deepcopy(playlist)
    payload.update(_source="regular", _isNew=True, items=[{"source_path": row["_path"]} for row in matches])
    payload.pop("local_paths", None)
    # Duration ordering is represented by explicit membership order, while
    # keeping the actual native selection rules available in the iTunesDB.
    if payload.pop("local_order", None) == "longest":
        payload["smart_playlist_data"]["live_update"] = False
        payload["sort_order"] = 1
    return payload


def preset(name):
    prefs = {"live_update": True, "check_rules": False, "check_limits": True, "limit_type": 3, "limit_sort": 0x14, "limit_value": 25, "match_checked_only": False}
    data = {"Title": name, "smart_playlist_data": prefs, "smart_playlist_rules": {"conjunction": "AND", "rules": []}, "sort_order": 1}
    if name == "Meistgehörte Titel":
        prefs.update(check_rules=True)
        data["smart_playlist_rules"]["rules"] = [{"field_id": 0x16, "action_id": 0x10, "from_value": 0, "to_value": 0}]
    elif name == "Zuletzt geladene Podcasts":
        prefs.update(check_rules=True, limit_sort=0x10)
        data["smart_playlist_rules"]["rules"] = [{"field_id": 0x3C, "action_id": 1, "from_value": 4, "to_value": 4}]
    elif name == "Längste Titel":
        prefs.update(check_limits=False)
        data["local_order"] = "longest"
    return data
