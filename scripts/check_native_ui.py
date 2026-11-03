"""Exercise real native widgets in a private, empty profile; never open a device."""
import os
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
(ROOT / "native/qa").mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(ROOT))
os.environ["QT_QPA_PLATFORM"] = "offscreen"
os.environ["PODSYNC_NATIVE_DATA_DIR"] = tempfile.mkdtemp(prefix="podsync-native-qa-")
from deintunes_native import configure
configure()
from PyQt6.QtCore import QTimer
from PyQt6.QtWidgets import QApplication, QMessageBox
from PyQt6.QtGui import QFontDatabase, QFont
from iopenpod.application.context import create_app_context
from iopenpod.gui.styles import apply_theme_selection, app_stylesheet, build_palette, install_desktop_style
from iopenpod.gui.app import MainWindow

app = QApplication([])
for font in ("segoeui.ttf", "segoeuib.ttf"):
    QFontDatabase.addApplicationFont(str(Path(os.environ["WINDIR"]) / "Fonts" / font))
app.setFont(QFont("Segoe UI", 10))
context = create_app_context()
context.settings.get_effective_snapshot()
apply_theme_selection("light", "podsync-light", "podsync-dark")
install_desktop_style(app)
app.setPalette(build_palette())
app.setStyleSheet(app_stylesheet())
window = MainWindow(context=context)
# Startup timers would check for updates or restore a saved device; neither is
# part of this offline UI check. No cache, database or device is fabricated.
window._startup_restore.cancel()
window.resize(1440, 900)
window.show()
app.processEvents()
assert window.mainLayout.itemAt(0).widget() is window.libraryPane
assert window.mainLayout.itemAt(2).widget() is window.devicePane
assert window.appShellLayout.indexOf(window.musicPlayer) > window.appShellLayout.indexOf(window.centralStack)
assert window.centralStack.count() == 6
assert list(window.sidebar.buttons) == ["Tracks", "Podcasts", "Audiobooks", "TV Shows", "Movies", "Videos", "Playlists"]
assert list(window.sidebar.device_shortcuts) == list(window.sidebar.buttons)
assert not hasattr(window.libraryPane, "source")
assert not window.device_manager.device_path
assert window._settingsPage is None
window.podsyncHeader.theme_actions["dark"].trigger()
assert window._settingsPage is None, "Changing appearance must not build hidden settings"
assert window.podsyncHeader.theme_actions["dark"].isChecked()
window.podsyncHeader.theme_actions["light"].trigger()
assert window.podsyncHeader.theme_actions["light"].isChecked()
assert not hasattr(window.podsyncHeader, "theme_button")
assert not hasattr(window.sidebar, "settingsButton")
assert not hasattr(window.sidebar, "scrobbleButton")
header = window.podsyncHeader
header.refresh_menu_actions()
assert [action.text() for action in header.menus.actions()] == ["Datei", "Bearbeiten", "Ansicht", "Steuerung", "iPod", "Hilfe"]
assert all(not action.isEnabled() for action in header.device_actions)
assert all(not action.isEnabled() for action in header.device_view_actions.values())
assert not header.playlist_transfer_action.isEnabled()
assert not header.playlist_rules_action.isEnabled()
assert not header.play_action.isEnabled()
assert not header.delete_action.isEnabled()
for menu in header._menu_objects:
    menu.show()
    app.processEvents()
    assert menu.grab().save(str(ROOT / "native/qa" / f"menu-{menu.title()}.png"))
    menu.close()
assert window.sidebar.device_card.eject_button.text() == "Auswerfen"
assert not window.sidebar.device_card.eject_button.isEnabled()
assert not window.sidebar.device_card.tech_toggle.isEnabled()
assert window.sidebar.deviceSelectLayout.indexOf(window.sidebar.device_card.eject_button) == 1
assert all(not button.isEnabled() for button in window.sidebar.device_shortcuts.values())
assert window.musicBrowser.podcastBrowser.feed_panel.parent() is not window.musicBrowser.podcastBrowser._main_page
out = ROOT / "native/qa"
out.mkdir(exist_ok=True)
assert window.grab().save(str(out / "native-light.png"))
# Test presentation navigation with the real, empty widgets, without claiming a device.
window.libraryPane.select_category("Podcasts")
assert window.libraryPane.pages.currentIndex() == 1
window.libraryPane.select_category("Albums")
assert window.libraryPane.pages.currentIndex() == 0
# Exercise the actual selection signals even while the source-list parent is
# hidden by the podcast pane. This is a widget test, not a fabricated device.
assert window.sidebar.buttons["Podcasts"].isEnabled()
window.sidebar.selectCategory("Podcasts")
assert window.libraryPane.pages.currentIndex() == 1
assert window.mainContentStack.currentWidget() is window.musicBrowser
assert window.musicBrowser.podcastBrowser._store is not None
assert not window.musicBrowser.podcastBrowser._sync_btn.isEnabled()
assert window.musicBrowser.podcastBrowser._add_btn.isHidden()
assert window.musicBrowser.podcastBrowser.subscribe_button.isVisible()
def cancel_subscription():
    dialog = app.activeModalWidget()
    assert dialog is not None
    assert dialog.grab().save(str(out / "native-subscribe-dialog.png"))
    dialog.reject()
QTimer.singleShot(0, cancel_subscription)
window.musicBrowser.podcastBrowser.subscribe_button.click()
from PyQt6.QtWidgets import QPushButton
from PyQt6.QtGui import QPalette
empty_subscribe = next(button for button in window.musicBrowser.podcastBrowser.findChildren(QPushButton)
                       if button.isVisible() and button.text() == "Podcast abonnieren")
assert empty_subscribe.palette().color(QPalette.ColorRole.Button).alpha() == 255
assert window.grab().save(str(out / "native-podcasts-empty.png"))
assert set(window.musicBrowser.podcastBrowser.presentation_buttons) == {"series", "latest"}
assert window.settingsPage.max_backups.combo.count() == 10
assert window.settingsPage._stack.count() == 6
assert [button.text() for button in window.settingsPage._nav_buttons] == [
    "Allgemein", "Synchronisation", "Konvertierung", "Medienwerkzeuge", "Speicher", "Backups"]
# Reading translated controls must preserve the user's disabled backup default.
from iopenpod.infrastructure.settings_schema import AppSettings
settings_snapshot = AppSettings()
window.settingsPage._read_controls_into_settings(settings_snapshot, include_global_only=True)
assert settings_snapshot.backup_before_sync_mode == "off"
assert not settings_snapshot.backup_before_sync
window.libraryPane.back.click()
assert window.sidebar.selectedCategory == "Tracks"
assert window.libraryPane.pages.currentIndex() == 0
window.sidebar.selectCategory("Playlists")
assert window.mainContentStack.currentWidget() is window.localMusicBrowser
playlist_view = window.localMusicBrowser.local_playlists
assert playlist_view.new_button.isVisible()
assert playlist_view.new_button.parentWidget() is playlist_view.header
def cancel_new_playlist():
    dialog = app.activeModalWidget()
    assert dialog.windowTitle() == "Neue Playlist"
    dialog.reject()
QTimer.singleShot(0, cancel_new_playlist)
playlist_view.new_button.menu().actions()[0].trigger()
assert not playlist_view.store.all()
window.sidebar.selectCategory("Albums")
assert window.libraryPane.pages.currentIndex() == 0
assert all(not button.isEnabled() for button in window.sidebar.device_shortcuts.values())

from iopenpod.gui.widgets.playlistEditor import SmartPlaylistEditor
from iopenpod.itunesdb_writer.mhod_spl_writer import prefs_from_parsed, write_mhod50
editor = SmartPlaylistEditor()
editor.new_playlist()
editor.name_input.setText("Meistgehört – Test im Editor")
editor.limit_check.setChecked(True)
editor.limit_value_spin.setValue(25)
playlist = editor.get_playlist_data()
assert playlist["smart_playlist_data"]["check_limits"]
assert playlist["smart_playlist_data"]["limit_value"] == 25
assert write_mhod50(prefs_from_parsed(playlist["smart_playlist_data"])).startswith(b"mhod")
editor.close()

from iopenpod.sync.contracts import SyncPlan
from iopenpod.gui.syncConfirmation import confirm_sync
def reject_confirmation():
    dialog = app.activeModalWidget()
    assert isinstance(dialog, QMessageBox)
    assert dialog.defaultButton().text() == "Abbrechen"
    dialog.reject()
QTimer.singleShot(0, reject_confirmation)
assert not confirm_sync(window, SyncPlan(), "No device: UI cancellation test")
plan = SyncPlan(playlists_to_remove=[{"Title": "Test fixture; no device"}])
def reject_destructive_confirmation():
    dialog = app.activeModalWidget()
    assert isinstance(dialog, QMessageBox)
    accept = next(button for button in dialog.buttons() if button.text() == "Jetzt übertragen")
    assert not accept.isEnabled()
    assert not dialog.checkBox().isChecked()
    dialog.checkBox().setChecked(True)
    assert accept.isEnabled()
    dialog.reject()
QTimer.singleShot(0, reject_destructive_confirmation)
assert not confirm_sync(window, plan, "No device: destructive cancellation test")

# Optional visual QA with an actually fetched RSS snapshot. It is only read
# into the view: no invented device, subscription write or downloaded status.
feed_path = out / "real-feed.json"
if "--feed-preview" in sys.argv and feed_path.exists():
    import json
    from iopenpod.podcasts.models import PodcastFeed
    from PyQt6.QtTest import QTest
    window.sidebar.selectCategory("Podcasts", force_emit=True)
    QTest.qWait(500)
    browser = window.musicBrowser.podcastBrowser
    feed = PodcastFeed.from_dict(json.loads(feed_path.read_text(encoding="utf-8")))
    assert feed.episodes, "Preview snapshot must include full RSS episodes, not just device-persisted state"
    browser._store.add_feed(feed)
    browser._session_refreshed.add(feed.feed_url)
    browser._refresh_feed_list()
    browser._feed_list.setCurrentRow(1)
    assert browser._selected_feed and browser._selected_feed.feed_url == feed.feed_url
    assert len(browser._episode_dicts) == len(feed.episodes)
    from iopenpod.gui.widgets.podcastBrowser import _artwork_cache
    for _ in range(120):
        QTest.qWait(100)
        if browser._feed_artwork_source(feed) in _artwork_cache:
            break
    assert browser._feed_artwork_source(feed) in _artwork_cache, "Real podcast artwork failed to load"
    assert not window.device_manager.device_path
    assert not window.musicBrowser.devicePodcastTree.isVisible()
    assert browser._episode_stack.currentWidget() is browser.podcast_tree
    assert browser.podcast_tree.topLevelItemCount() == 1
    assert browser.podcast_tree.topLevelItem(0).childCount() == len(feed.episodes)
    assert window.grab().save(str(out / "native-podcasts.png"))
    browser.show_presentation("latest")
    app.processEvents()
    assert browser._episode_list._tracks
    assert all(row["_latest_feed"] for row in browser._episode_list._tracks)
    assert browser._episode_list._collapsed_height_for_row(browser._episode_list._tracks[0]) == 104
    assert window.grab().save(str(out / "native-latest-podcasts.png"))

theme_widgets = (window.musicBrowser, window.sidebar, window.settingsPage, window.syncReview,
                 window.musicBrowser.podcastBrowser, window.podsyncHeader)
theme_page = window.centralStack.currentWidget()
theme_content = window.mainContentStack.currentWidget()
theme_category = window.sidebar.selectedCategory
apply_theme_selection("dark", "podsync-light", "podsync-dark")
window._rebuild_themed_ui()
app.processEvents()
assert theme_widgets == (window.musicBrowser, window.sidebar, window.settingsPage, window.syncReview,
                         window.musicBrowser.podcastBrowser, window.podsyncHeader)
assert theme_page is window.centralStack.currentWidget()
assert theme_category == window.sidebar.selectedCategory
assert window.centralStack.count() == 6
assert window.mainContentStack.currentWidget() is theme_content
assert all(not button.isEnabled() for button in window.sidebar.device_shortcuts.values())
assert window.grab().save(str(out / "native-dark.png"))
window.podsyncHeader.set_quick_actions(True)
assert context.settings.get_global_settings().podsync_quick_actions
window.podsyncHeader.set_quick_actions(False)
from iopenpod.application.sync_policy import DeviceSyncPolicy
from iopenpod.gui.widgets.syncPolicyDialog import SyncPolicyDialog
policy_dialog = SyncPolicyDialog(DeviceSyncPolicy(), "Oberflächenprüfung – kein angeschlossener iPod", window)
assert policy_dialog.music.currentData() == "manual"
assert policy_dialog.podcasts.currentData() == "manual"
assert not policy_dialog.preview_requested
policy_dialog.show()
app.processEvents()
assert policy_dialog.grab().save(str(out / "native-sync-settings.png"))
policy_dialog.music.setCurrentIndex(policy_dialog.music.findData("session"))
policy_dialog.podcasts.setCurrentIndex(policy_dialog.podcasts.findData("rules"))
assert policy_dialog.policy() == DeviceSyncPolicy("session", "rules")
policy_dialog.reject()
assert policy_dialog.result() == policy_dialog.DialogCode.Rejected
assert not policy_dialog.preview_requested
policy_dialog._preview()
assert policy_dialog.preview_requested
assert policy_dialog.result() == policy_dialog.DialogCode.Accepted
unsupported = SyncPolicyDialog(DeviceSyncPolicy(podcasts="mirror"), "Capability check", supports_podcast=False)
assert unsupported.policy().podcasts == "manual"
assert not unsupported.podcasts.isEnabled()
unsupported.close()
window.podsyncHeader.toggle_theme()
assert context.settings.get_global_settings().theme_mode == "light"
assert window.mainContentStack.currentWidget() is theme_content
window.setPlayerActive(True)
app.processEvents()
assert window.musicPlayer.height() <= 64
assert window.grab().save(str(out / "native-player-bottom.png"))
window.showSettings()
app.processEvents()
def assert_readable_settings_combo():
    from PyQt6.QtGui import QPalette
    combo = window.settingsPage.theme_mode_combo.combo
    assert combo.palette().color(QPalette.ColorRole.Base).alpha() == 255
    frame = combo.grab().toImage()
    fill = frame.pixelColor(frame.width() // 2, frame.height() // 2)
    assert max(fill.red(), fill.green(), fill.blue()) > 25, "Settings field rendered black"

assert_readable_settings_combo()
assert window.grab().save(str(out / "native-settings-light.png"))
window.podsyncHeader.toggle_theme()
app.processEvents()
assert_readable_settings_combo()
assert window.centralStack.currentWidget() is theme_widgets[2]
assert window.settingsPage.theme_mode_combo.value == "Dark"
assert window.grab().save(str(out / "native-settings-dark.png"))
window.settingsPage._select_page(5)
app.processEvents()
assert window.grab().save(str(out / "native-backup-settings.png"))
# Open the shipped About dialog through its real menu action, including offline licenses.
from iopenpod.gui.widgets.aboutPodSync import AboutPodSync
from PyQt6.QtCore import Qt

def inspect_about():
    dialog = app.activeModalWidget()
    assert isinstance(dialog, AboutPodSync)
    assert "Michael Förtsch" in dialog.author.text()
    assert "John Gibbons" in dialog.project.toPlainText()
    assert dialog.grab().save(str(out / "native-about-dark.png"))
    dialog.tabs.setCurrentIndex(1)
    for i in range(dialog.components.count()):
        dialog.components.setCurrentRow(i)
        assert dialog.license_text.toPlainText().strip()
        entry = dialog.components.item(i).data(Qt.ItemDataRole.UserRole)
        if entry["name"] == "PyQt6":
            assert "GNU GENERAL PUBLIC LICENSE" in dialog.license_text.toPlainText()
    dialog.components.setCurrentRow(0)
    assert "Permission is hereby granted" in dialog.license_text.toPlainText()
    app.processEvents()
    assert dialog.grab().save(str(out / "native-licenses-dark.png"))
    dialog.reject()
QTimer.singleShot(0, inspect_about)
window.podsyncHeader.about_action.trigger()
window.podsyncHeader.toggle_theme()
about = AboutPodSync(window)
about.show()
app.processEvents()
assert about.grab().save(str(out / "native-about-light.png"))
about.close()
from iopenpod.gui.widgets.nativeMenu import NativeMenu
menu = NativeMenu(window.musicBrowser.podcastBrowser)
menu.addAction("Folgen laden")
menu.addAction("Als gehört markieren")
menu.addSeparator()
menu.addAction("Download entfernen…")
menu.show()
app.processEvents()
assert menu.grab().save(str(out / "native-context-menu-light.png"))
menu.close()
window.podsyncHeader.toggle_theme()
menu.show()
app.processEvents()
assert menu.grab().save(str(out / "native-context-menu-dark.png"))
menu.close()
window.podsyncHeader.toggle_theme()
window.sidebar.selectCategory("Playlists")
from iopenpod.gui.widgets.mediaActions import confirm_delete
for mode in ("light", "dark"):
    if mode == "dark":
        window.podsyncHeader.toggle_theme()
    def cancel_delete():
        dialog = app.activeModalWidget()
        assert dialog.objectName() == "podsyncMessage"
        assert dialog.defaultButton().text() == "Nein"
        assert dialog.escapeButton().text() == "Nein"
        assert {button.height() for button in dialog.buttons()} == {32}
        assert dialog.grab().save(str(out / f"native-delete-{mode}.png"))
        dialog.defaultButton().click()
    QTimer.singleShot(0, cancel_delete)
    assert not confirm_delete(window, ["Ausgewählte Podcastfolge"], "Diese Folge wird vom iPod entfernt.")
window.podsyncHeader.toggle_theme()
from iopenpod.application.local_playlists import preset

def inspect_local_editor():
    dialog = app.activeModalWidget()
    editor = dialog.findChild(SmartPlaylistEditor)
    assert editor is not None
    editor.limit_type_combo.setCurrentIndex(editor.limit_type_combo.findData(1))
    editor.limit_value_spin.setValue(90)
    editor._add_group()
    app.processEvents()
    from PyQt6.QtWidgets import QComboBox
    from PyQt6.QtGui import QPalette
    def check_rule_controls():
        for combo in editor.findChildren(QComboBox):
            if combo.isVisible():
                assert combo.palette().color(QPalette.ColorRole.Base).alpha() == 255
                pixels = combo.grab().toImage()
                fill = pixels.pixelColor(pixels.width() // 2, pixels.height() // 2)
                assert max(fill.red(), fill.green(), fill.blue()) > 25, "Rule field rendered black"
    check_rule_controls()
    assert dialog.grab().save(str(out / "native-smart-playlist-light.png"))
    window.podsyncHeader.toggle_theme()
    app.processEvents()
    check_rule_controls()
    assert dialog.grab().save(str(out / "native-smart-playlist-dark.png"))
    window.podsyncHeader.toggle_theme()
    app.processEvents()
    editor.live_update_check.setChecked(False)
    from PyQt6.QtTest import QTest
    for _ in range(200):
        if editor.save_btn.isEnabled():
            break
        QTest.qWait(10)
    assert editor.save_btn.isEnabled(), "Background playlist preview did not complete"
    editor.save_btn.click()
QTimer.singleShot(0, inspect_local_editor)
window.localMusicBrowser.local_playlists.open_editor(preset("Meistgehörte Titel"))
saved = window.localMusicBrowser.local_playlists.store.all()
assert len(saved) == 1 and saved[0]["local_paths"] == []
header.refresh_menu_actions()
assert header.playlist_rules_action.isEnabled()
assert header.playlist_delete_action.isEnabled()
assert not header.playlist_transfer_action.isEnabled()
assert not saved[0]["smart_playlist_data"]["live_update"]
from PyQt6.QtTest import QTest
for _ in range(200):
    if window.localMusicBrowser.local_playlists._evaluation.worker is None:
        break
    QTest.qWait(10)
assert window.libraryPane.pages.currentIndex() == 2
assert not window.localMusicBrowser.toolbar.isVisible()
assert window.localMusicBrowser.local_playlists.navigation.parentWidget() is window.libraryPane.pages.widget(2)
assert window.grab().save(str(out / "native-playlists-light.png"))
window.podsyncHeader.toggle_theme()
app.processEvents()
assert window.grab().save(str(out / "native-playlists-dark.png"))
from iopenpod.application.bundle_check import check_local_playback
check_local_playback(window, os.environ["PODSYNC_NATIVE_DATA_DIR"])
window.close()
app.processEvents()
# Unlike the real application this harness never enters app.exec(); drain
# deferred widget destruction before Python tears down Qt-owned callbacks.
from PyQt6 import sip
from PyQt6.QtCore import QCoreApplication, QEvent
QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
sip.delete(window)
sip.delete(app)
print("Native Qt checks passed: pane order, capability guards, navigation, cancellation, in-place themes.")
