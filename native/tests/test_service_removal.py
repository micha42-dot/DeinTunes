"""Retired accounts must not affect settings, plans or ordinary device counts."""
import json
from dataclasses import fields
from types import SimpleNamespace

import pytest

from iopenpod.infrastructure.settings_persistence import load_app_settings, save_app_settings
from iopenpod.infrastructure.settings_schema import AppSettings
from iopenpod.itunesdb_parser.playcounts import PlayCountEntry, merge_playcounts
from iopenpod.sync.contracts import SyncPlan, SyncRequest
from iopenpod.sync.core.models import EngineOptions
from iopenpod.sync.fingerprint_diff_engine import FingerprintDiffEngine
from iopenpod.sync.mapping import TrackMapping


def test_upstream_update_engine_and_dialog_are_not_available():
    from importlib.util import find_spec

    from iopenpod.application import controllers

    assert find_spec("iopenpod.gui.auto_updater") is None
    assert find_spec("iopenpod.gui.widgets.updateDialog") is None
    assert not hasattr(controllers, "StartupUpdateController")


def test_settings_still_open_after_removing_upstream_update_controls(qtbot, tmp_path, monkeypatch):
    from iopenpod.application.context import create_app_context
    from iopenpod.gui.widgets.settingsPage import SettingsPage

    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path))
    context = create_app_context()
    page = SettingsPage(context.settings, context.device_sessions)
    qtbot.addWidget(page)
    page.load_from_settings()
    page.set_settings_scope("global")
    page.show()
    assert page.theme_mode_combo.isVisible()
    assert not hasattr(page, "version_row")


def test_old_account_settings_are_removed_without_losing_preferences(tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path))
    settings = AppSettings(max_backups=7, backup_reminder_enabled=False)
    settings.media_folder = str(tmp_path / "Music")
    save_app_settings(settings)
    path = tmp_path / "settings/settings.json"
    data = json.loads(path.read_text())
    data.update(scrobble_on_sync=True, listenbrainz_token="retired-test-token", lastfm_session_key="retired-test-key")
    path.write_text(json.dumps(data), encoding="utf-8")
    loaded = load_app_settings()
    assert loaded.max_backups == 7
    assert not loaded.backup_reminder_enabled
    assert loaded.media_folder == settings.media_folder
    cleaned = json.loads(path.read_text())
    assert not any(name.startswith(("scrobble", "listenbrainz", "lastfm")) for name in cleaned)
    for model in (AppSettings, SyncRequest, EngineOptions):
        assert not any(name.startswith(("scrobble", "listenbrainz", "lastfm")) for name in (field.name for field in fields(model)))


@pytest.mark.parametrize("fresh_plays", [0, 2])
def test_legacy_counter_cannot_create_perpetual_sync_actions(fresh_plays):
    # Matched metadata fixture: no file operations or device access are involved.
    engine = object.__new__(FingerprintDiffEngine)
    pc = SimpleNamespace(title="Song", artist="Artist", filename="song.mp3", size=100, mtime=1, rating=0, duration_ms=0, is_video=False)
    mapping = TrackMapping(1, "mp3", "mp3", 100, 1, "", False)
    device_track = {"Title": "Song", "Artist": "Artist", "play_count_1": 8,
                    "play_count_2": 40, "recent_playcount": fresh_plays}
    plan = SyncPlan()
    engine._plan_matched_track_changes(plan, fingerprint="fixture", pc_track=pc,
                                      matched_entry=mapping, db_track_id=1,
                                      ipod_track=device_track, rating_strategy="highest")
    assert len(plan.to_sync_playcount) == bool(fresh_plays)
    if fresh_plays:
        assert plan.to_sync_playcount[0].play_count_delta == fresh_plays
    assert device_track["play_count_1"] == 8
    assert device_track["play_count_2"] == 40


def test_device_count_merge_preserves_rating_bookmark_and_secondary_counter():
    tracks = [{"play_count_1": 9, "play_count_2": 40, "skip_count": 2, "rating": 20}]
    merge_playcounts(tracks, [PlayCountEntry(play_count=3, skip_count=1, rating=80, bookmark_time=42000)])
    assert tracks[0]["play_count_1"] == 12
    assert tracks[0]["play_count_2"] == 43
    assert tracks[0]["recent_playcount"] == 3
    assert tracks[0]["skip_count"] == 3
    assert tracks[0]["rating"] == 80
    assert tracks[0]["bookmark_time"] == 42000
