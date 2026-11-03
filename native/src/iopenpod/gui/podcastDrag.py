"""Internal native podcast drags resolve actual model objects, never paths from JSON."""
import json

from PyQt6.QtCore import QMimeData, Qt
from PyQt6.QtGui import QDrag
from PyQt6.QtWidgets import QWidget

MIME = "application/x-podsync-podcast-episode"


def target_category(window, event):
    if event is None:
        return None
    point = window.mapToGlobal(event.position().toPoint())
    for category, button in window.sidebar.device_shortcuts.items():
        if button.isEnabled() and button.isVisible() and button.rect().contains(button.mapFromGlobal(point)):
            return category
    return None


def track_category(track):
    if track.is_podcast:
        return "Podcasts"
    if track.is_audiobook:
        return "Audiobooks"
    if track.is_video:
        return {"movie": "Movies", "tv_show": "TV Shows"}.get(track.video_kind, "Videos")
    return "Tracks"


def set_drop_indicator(window, active):
    for category, button in window.sidebar.device_shortcuts.items():
        enabled = category == active
        if button.property("podsyncDropActive") != enabled:
            button.setProperty("podsyncDropActive", enabled)
            button._apply_navigation_appearance()


def begin_episode_drag(card):
    if not card._row_key:
        return
    drag = QDrag(card)
    data = QMimeData()
    data.setData(MIME, card._row_key.encode("utf-8"))
    drag.setMimeData(data)
    card.setCursor(Qt.CursorShape.ClosedHandCursor)
    try:
        drag.exec(Qt.DropAction.CopyAction)
    finally:
        card.setCursor(Qt.CursorShape.ArrowCursor)


def episode_selection_mime(source, rows, *, whole_show=False):
    keys = tuple(row.get("_ep_key") for row in rows)
    if not keys or any(not isinstance(key, str) or not key for key in keys):
        return None
    source._drag_keys = keys
    source._drag_whole_show = bool(whole_show)
    mime = QMimeData()
    mime.setData(MIME, json.dumps(keys, ensure_ascii=False).encode("utf-8"))
    return mime


def resolve_episode_selection_drop(window, event, *, require_target=True):
    """Resolve an owned selection; no external drag may invent model objects."""
    source = event.source()
    data = event.mimeData()
    if not isinstance(source, QWidget) or source.window() is not window or not data.hasFormat(MIME):
        return None
    if not window.device_manager.device_path or window._is_sync_running() or window.library_cache.is_loading():
        return None
    if require_target and target_category(window, event) != "Podcasts":
        return None
    try:
        value = bytes(data.data(MIME)).decode("utf-8", errors="strict")
        owned_keys = getattr(source, "_drag_keys", ())
        if owned_keys:
            keys = json.loads(value)
            if not isinstance(keys, list) or keys != list(owned_keys):
                return None
            whole_show = bool(getattr(source, "_drag_whole_show", False))
        else:
            if value != getattr(source, "_row_key", None):
                return None
            keys, whole_show = [value], False
    except (UnicodeError, ValueError):
        return None
    browser = window.musicBrowser.podcastBrowser
    refs = []
    for key in keys:
        episode = browser._episode_by_guid.get(key)
        feed = browser._episode_feed_by_key.get(key)
        if episode is None or feed is None:
            return None
        refs.append((0, episode, feed))
    return refs, whole_show


def resolve_episode_drop(window, event, *, require_target=True):
    """Compatibility for callers expecting exactly one episode."""
    selection = resolve_episode_selection_drop(window, event, require_target=require_target)
    return selection[0][0] if selection is not None and len(selection[0]) == 1 else None
