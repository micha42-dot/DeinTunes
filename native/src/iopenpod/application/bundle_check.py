"""Non-destructive frozen-runtime check, using a disposable host profile."""
import json
import logging
import os
import tempfile
import traceback
from contextlib import ExitStack
from pathlib import Path


def _delete_qt_object(obj):
    from PyQt6 import sip

    if not sip.isdeleted(obj):
        sip.delete(obj)


def _close_qt_application(app, window):
    from PyQt6 import sip
    from PyQt6.QtCore import QCoreApplication, QEvent

    if not sip.isdeleted(window):
        window.close()
        sip.delete(window)
    QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
    app.quit()
    sip.delete(app)


def check_local_playback(window, profile):
    """Decode a real silent WAV through the actual player, with isolated state."""
    import wave

    from PyQt6.QtMultimedia import QMediaPlayer
    from PyQt6.QtTest import QTest

    from iopenpod.application.local_index import MediaIndex
    from iopenpod.podcasts.models import STATUS_DOWNLOADED, PodcastEpisode, PodcastFeed

    audio = Path(profile) / "playback-check.wav"
    with wave.open(str(audio), "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(8000)
        output.writeframes(b"\0\0" * 8000 * 3)
    index = MediaIndex()
    index.save_playback(str(audio), 1500, 3000, 1500)
    index.close()
    browser = window.musicBrowser.podcastBrowser
    feed = PodcastFeed(feed_url="https://example.invalid/local-playback-check", title="Lokale Wiedergabeprüfung",
                       episodes=[PodcastEpisode(guid="local-check", title="Wiedergabeprüfung",
                                                downloaded_path=str(audio), status=STATUS_DOWNLOADED)])
    browser._store.add_feed(feed)
    browser.show_presentation("series")  # A previous latest-only filter excludes the undated local WAV.
    browser._show_combined_feed()
    assert window._ensureMediaPlayer()
    window._audio_output.setVolume(0)
    row = next(row for row in browser._episode_dicts if row["_ep_guid"] == "local-check")
    browser.play_episode_row(row)
    for _ in range(100):
        QTest.qWait(20)
        if window._media_player.position() >= 1500:
            break
    assert MediaIndex.key(window._media_player.source().toLocalFile()) == MediaIndex.key(audio)
    assert window._media_player.position() >= 1500, "Podcast resume position was not applied"
    assert not window.musicPlayer.rating_control.isEnabled()
    for _ in range(250):
        QTest.qWait(20)
        if window._media_player.mediaStatus() == QMediaPlayer.MediaStatus.EndOfMedia:
            break
    assert window._media_player.mediaStatus() == QMediaPlayer.MediaStatus.EndOfMedia
    index = MediaIndex()
    try:
        assert index.facts()[MediaIndex.key(audio)]["local_plays"] == 1
        assert index.playback_state(audio)["position"] == 0
    finally:
        index.close()
    assert feed.episodes[0].play_count == 1
    assert feed.episodes[0].last_played > 0
    assert audio.is_file()
    assert not window.device_manager.device_path
    window._onPlayerPlayPauseRequested(True)
    for _ in range(300):
        QTest.qWait(20)
        if feed.episodes[0].play_count == 2:
            break
    assert feed.episodes[0].play_count == 2, "Replay must start a new listening session"
    window._stopPlayback()
    from iopenpod.podcasts.local_store import LocalSubscriptionStore

    reopened = LocalSubscriptionStore(root=browser._store.root)
    assert reopened.get_feed(feed.feed_url).episodes[0].play_count == 2, "Podcast listening journal did not survive reopening"


def check_bundle(report: Path) -> int:
    import faulthandler
    diagnostic = report.with_suffix(".trace.log").open("w", encoding="utf-8")
    faulthandler.enable(file=diagnostic)
    faulthandler.dump_traceback_later(25, repeat=True, file=diagnostic)
    os.environ["QT_QPA_PLATFORM"] = "offscreen"
    result = {"ok": False}
    try:
        with tempfile.TemporaryDirectory(prefix="podsync-bundle-check-") as profile, ExitStack() as cleanup:
            # The real bootstrap opens a log file in this disposable profile.
            # Close its handler before Windows removes the profile directory.
            cleanup.callback(logging.shutdown)
            os.environ["PODSYNC_NATIVE_DATA_DIR"] = profile
            from iopenpod.application.bootstrap import create_qt_application
            from iopenpod.application.context import create_app_context
            from iopenpod.itunesdb_writer.hashab import compute_hashab
            from iopenpod.resources import resource_path

            context = create_app_context()
            settings = context.settings.get_global_settings()
            settings.theme_mode = "light"
            context.settings.save_global_settings(settings)
            app, window = create_qt_application(context)
            # Run teardown on failed assertions as well as on success, while
            # QApplication's Python-owned styles and event filters still live.
            cleanup.callback(_close_qt_application, app, window)
            window._startup_restore.cancel()
            assert window._settingsPage is None
            assert not app._deintunes_translator.isEmpty()
            window.show()
            app.processEvents()
            assert not window.device_manager.device_path
            assert window.mainContentStack.currentWidget() is window.localMusicBrowser
            window.sidebar.selectCategory("Podcasts")
            app.processEvents()
            assert window.libraryPane.pages.currentIndex() == 1
            assert window.musicBrowser.podcastBrowser._store is not None
            assert window.musicBrowser.podcastBrowser.subscribe_button.isVisible()
            assert not hasattr(window.sidebar, "scrobbleButton")
            window.sidebar.selectCategory("Playlists")
            assert window.libraryPane.pages.currentIndex() == 2
            playlists = window.localMusicBrowser.local_playlists
            assert playlists.new_button.isVisible()
            assert not hasattr(window.sidebar, "settingsButton")
            assert not window.sidebar.device_card.eject_button.isEnabled()
            from PyQt6.QtTest import QTest

            from iopenpod.application.local_playlists import preset
            playlists.selected = playlists.store.save(preset("Meistgehörte Titel"))
            playlists.refresh()
            for _ in range(200):
                if playlists._evaluation.worker is None:
                    break
                QTest.qWait(10)
            assert playlists._evaluation.worker is None
            assert playlists.model.rowCount() == 0
            assert playlists.empty_state.title.text() == "Keine passenden Titel"
            assert playlists.empty_state.panel.isVisible()
            window.podsyncHeader.toggle_theme()
            app.processEvents()
            assert window._settingsPage is None
            assert window.podsyncHeader.theme_actions["dark"].isChecked()
            assert resource_path("themes", "podsync-light.json").is_file()
            from iopenpod.gui.widgets.aboutPodSync import AboutPodSync
            about = AboutPodSync(window)
            cleanup.callback(_delete_qt_object, about)
            assert "Michael Förtsch" in about.author.text()
            assert "John Gibbons" in about.license_text.toPlainText()
            assert any(item["name"] == "PyQt6" for item in about.catalog["components"])
            about.close()
            from iopenpod.gui.widgets.toggleSwitch import ToggleSwitch
            switch = ToggleSwitch("Schalterprüfung")
            cleanup.callback(_delete_qt_object, switch)
            switch.setChecked(True)
            switch.show()
            app.processEvents()
            picture = switch.grab().toImage()
            ratio = picture.devicePixelRatio()
            assert picture.pixelColor(round(33 * ratio), round(14 * ratio)).name() == "#ffffff"
            assert picture.pixelColor(round(12 * ratio), round(14 * ratio)).green() > 170
            switch.close()
            from iopenpod.gui.widgets.nativeMenu import NativeMenu
            menu = NativeMenu(window)
            cleanup.callback(_delete_qt_object, menu)
            assert not menu.styleSheet()
            assert menu.parentWidget() is None
            menu.addAction("Folgen laden")
            menu.show()
            app.processEvents()
            assert menu.grab().toImage().pixelColor(10, 10).lightness() > 150
            menu.close()
            # Exercise the bundled WASM engine; no device data is involved.
            assert len(compute_hashab(bytes(20), bytes(8))) == 57
            import ctypes

            import libusb_package
            ctypes.CDLL(libusb_package.get_library_path())
            from PyQt6.QtMultimedia import QMediaPlayer
            player = QMediaPlayer()
            cleanup.callback(_delete_qt_object, player)
            assert player is not None
            check_local_playback(window, profile)
            assert window.close(), "Application shutdown was blocked"
            from iopenpod.infrastructure.version import get_version
            result = {"ok": True, "application_version": get_version(), "checks": [
                "application bootstrap", "PC library", "offline podcasts and subscribe button", "playlist sidebar and background evaluation",
                "dark mode", "themes", "About and licenses", "white switch thumb", "platform menus",
                "HASHAB/wasmtime", "libusb", "multimedia decode, resume and local play count", "scrobbling removed"]}
    except Exception:
        result["ok"] = False
        result["error"] = traceback.format_exc()
    finally:
        faulthandler.cancel_dump_traceback_later()
        faulthandler.disable()
        diagnostic.close()
    report.write_text(json.dumps(result, indent=2), encoding="utf-8")
    return 0 if result["ok"] else 1
