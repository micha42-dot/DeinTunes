import json

from PyQt6.QtCore import Qt
from PyQt6.QtTest import QTest
from PyQt6.QtWidgets import QApplication

from iopenpod.gui.widgets.toggleSwitch import ToggleSwitch
from iopenpod.infrastructure.backup_reminders import INTERVAL, record_backup, reminder_due
from iopenpod.infrastructure.settings_persistence import load_app_settings, save_app_settings
from iopenpod.infrastructure.settings_schema import AppSettings, normalize_max_backups


def test_defaults_and_saved_preferences(tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path))
    defaults = load_app_settings()
    assert defaults.backup_before_sync_mode == "off"
    assert not defaults.backup_before_sync
    assert defaults.player_position == "bottom"
    assert defaults.backup_reminder_enabled
    assert defaults.max_backups == 5
    for count in range(1, 11):
        defaults.max_backups = count
        defaults.backup_reminder_enabled = False
        save_app_settings(defaults)
        loaded = load_app_settings()
        assert loaded.max_backups == count
        assert not loaded.backup_reminder_enabled
    assert normalize_max_backups(20) == 10
    assert normalize_max_backups(0) == 10
    assert normalize_max_backups("bad") == 5


def test_upgrade_moves_player_once_and_keeps_explicit_backup_mode(tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path))
    settings = tmp_path / "settings" / "settings.json"
    settings.parent.mkdir()
    settings.write_text(json.dumps({"player_position": "top", "backup_before_sync_mode": "auto", "max_backups": 0}))
    loaded = load_app_settings()
    assert loaded.player_position == "bottom"
    assert loaded.backup_before_sync_mode == "auto"
    assert loaded.backup_before_sync
    assert loaded.max_backups == 10
    loaded.player_position = "top"
    save_app_settings(loaded)
    assert load_app_settings().player_position == "top"
    assert AppSettings().backup_before_sync_mode == "off"


def test_reminder_persists_per_device_and_successful_backup_restarts_clock(tmp_path):
    path = tmp_path / "reminders.sqlite3"
    assert not reminder_due("A", now=100, path=path)
    assert not reminder_due("A", now=100 + INTERVAL - 1, path=path)
    assert reminder_due("A", now=100 + INTERVAL, path=path)
    assert not reminder_due("A", now=101 + INTERVAL, path=path)
    assert not reminder_due("B", now=101 + INTERVAL, path=path)
    record_backup("A", now=200 + INTERVAL, path=path)
    assert not reminder_due("A", now=199 + 2 * INTERVAL, path=path)
    assert reminder_due("A", now=200 + 2 * INTERVAL, path=path)
    assert reminder_due("B", now=101 + 2 * INTERVAL, path=path)


def test_switch_keyboard_and_animation_match_state():
    app = QApplication.instance() or QApplication([])
    switch = ToggleSwitch("An Backups erinnern")
    switch.show()
    app.processEvents()
    QTest.keyClick(switch, Qt.Key.Key_Space)
    QTest.qWait(200)
    assert switch.isChecked()
    assert switch._position == 1.0
    image = switch.grab().toImage()
    ratio = image.devicePixelRatio()
    knob = image.pixelColor(round(33 * ratio), round(14 * ratio))
    track = image.pixelColor(round(12 * ratio), round(14 * ratio))
    assert min(knob.red(), knob.green(), knob.blue()) > 240
    assert track.green() > track.red() + 60
    QTest.mouseClick(switch, Qt.MouseButton.LeftButton)
    QTest.qWait(200)
    assert not switch.isChecked()
    assert switch._position == 0.0
    assert switch.accessibleName() == "An Backups erinnern"
    switch.close()
