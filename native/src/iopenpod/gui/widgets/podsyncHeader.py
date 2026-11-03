"""Compact application chrome; every menu entry invokes a native operation."""

from dataclasses import replace

from PyQt6.QtCore import QSignalBlocker, Qt
from PyQt6.QtGui import QActionGroup, QFont
from PyQt6.QtWidgets import QFrame, QHBoxLayout, QLabel, QMenuBar

from iopenpod.gui.styles import FONT_FAMILY, Design, Metrics, apply_theme_selection, current_theme, paint_css, resolve_accent_color
from iopenpod.gui.widgets.nativeMenu import NativeMenu
from iopenpod.infrastructure.i18n import tr


class PodSyncHeader(QFrame):
    def __init__(self, window):
        super().__init__(window)
        self.window = window
        self.setObjectName("podsyncHeader")
        self.setFixedHeight(48)
        self.setStyleSheet(f"QFrame#podsyncHeader {{ background: {paint_css('canvas.default')}; border-bottom: 1px solid {paint_css('border.subtle')}; }}")
        layout = QHBoxLayout(self)
        layout.setContentsMargins(16, 6, 16, 6)
        layout.setSpacing(12)
        from .ipodIllustration import ipod_placeholder
        logo = QLabel()
        logo.setPixmap(ipod_placeholder().scaled(24, 34, Qt.AspectRatioMode.KeepAspectRatio, Qt.TransformationMode.SmoothTransformation))
        layout.addWidget(logo)
        brand = QLabel(tr('DeinTunes'))
        brand.setFont(QFont(FONT_FAMILY, Metrics.FONT_XL, QFont.Weight.Bold))
        layout.addWidget(brand)
        self.menus = QMenuBar(self)
        self.menus.setNativeMenuBar(False)
        self.menus.setStyleSheet(f"QMenuBar {{ background: transparent; color: {paint_css('text.primary')}; }} QMenuBar::item {{ padding: 8px 12px; border-radius: {Design.CONTROL_RADIUS}px; }} QMenuBar::item:selected {{ background: {paint_css('surface.hover')}; }}")
        self._menu_objects = []
        self._connected = False
        file_menu = self._add_menu(tr('Datei'))
        self.file_menu = file_menu
        new = file_menu.addMenu(tr('Neu'))
        new.addAction(tr('Playlist…'), lambda: self.playlist_command("create_regular"))
        new.addAction(tr('Intelligente Playlist…'), lambda: self.playlist_command("create"))
        self.podcast_menu = file_menu.addMenu(tr('Podcasts'))
        file_menu.addSeparator()
        file_menu.addAction(tr('Dateien zur Mediathek hinzufügen…'), lambda: self.add_library_sources(False))
        file_menu.addAction(tr('Ordner zur Mediathek hinzufügen…'), lambda: self.add_library_sources(True))
        file_menu.addAction(tr('Musikordner festlegen…'), self.choose_music_folders)
        file_menu.addAction(tr('Lokale Mediathek sichern / übernehmen…'), self.library_maintenance)
        file_menu.addSeparator()
        file_menu.addAction(tr('Beenden'), window.close)
        edit = self._add_menu(tr('Bearbeiten'))
        self.delete_action = edit.addAction(tr('Auswahl löschen…'), self.delete_selection)
        playlist_menu = edit.addMenu(tr('Playlist'))
        self.playlist_rules_action = playlist_menu.addAction(tr('Regeln bearbeiten…'), lambda: self.playlist_command("edit"))
        self.playlist_delete_action = playlist_menu.addAction(tr('Playlist löschen…'), lambda: self.playlist_command("remove"))
        self.podcast_settings_action = edit.addAction(tr('Podcast-Reiheneinstellungen'))
        self.podcast_settings_action.setCheckable(True)
        marked = edit.addMenu(tr('Lokale Titel für intelligente Playlists'))
        marked.addAction(tr('Auswahl markieren'), lambda: self.set_local_checked(True))
        marked.addAction(tr('Markierung der Auswahl aufheben'), lambda: self.set_local_checked(False))
        self.marked_menu_action = marked.menuAction()
        edit.addSeparator()
        edit.addAction(tr('Einstellungen…'), window.showSettings)
        view = self._add_menu(tr('Ansicht'))
        view.addAction(tr('Bibliotheksübersicht'), lambda: self.navigate("Tracks"))
        categories = (("Musik", "Tracks"), ("Podcasts", "Podcasts"), ("Hörbücher", "Audiobooks"),
                      ("Serien", "TV Shows"), ("Filme", "Movies"), ("Videos", "Videos"), ("Playlists", "Playlists"))
        library = view.addMenu(tr('Auf diesem PC'))
        device_views = view.addMenu(tr('Auf diesem iPod'))
        self.device_view_actions = {}
        for title, category in categories:
            library.addAction(tr(title), lambda checked=False, value=category: self.navigate(value))
            self.device_view_actions[category] = device_views.addAction(tr(title), lambda checked=False, value=category: window._open_device_category(value))
        self.podcast_view_menu = view.addMenu(tr('Podcastdarstellung'))
        self.view_menu = view
        view.addSeparator()
        actions = view.addAction(tr('Schnell-Buttons in Zeilen'))
        actions.setCheckable(True)
        actions.setChecked(window.settings_service.get_global_settings().podsync_quick_actions)
        actions.toggled.connect(self.set_quick_actions)
        view.addSeparator()
        appearance = view.addMenu(tr('Erscheinungsbild'))
        languages = view.addMenu("Sprache / Language")
        language_group = QActionGroup(self)
        language_group.setExclusive(True)
        selected_language = window.settings_service.get_global_settings().ui_language
        for code, title in (("de", "Deutsch"), ("en", "English")):
            action = languages.addAction(title)
            action.setCheckable(True)
            action.setChecked(code == selected_language)
            language_group.addAction(action)
            action.triggered.connect(lambda checked=False, value=code: self.change_language(value))
        self.theme_group = QActionGroup(self)
        self.theme_group.setExclusive(True)
        self.theme_actions = {}
        for title, mode in (("Hell", "light"), ("Dunkel", "dark")):
            action = appearance.addAction(tr(title))
            action.setCheckable(True)
            self.theme_group.addAction(action)
            action.triggered.connect(lambda checked=False, value=mode: self.set_theme(value))
            self.theme_actions[mode] = action
        self.refresh_theme_actions()
        playback = self._add_menu(tr('Steuerung'))
        self.play_action = playback.addAction(tr('Wiedergabe / Pause'), window.musicPlayer._toggle_playing)
        self.previous_action = playback.addAction(tr('Voriger Titel'), window._playPreviousTrack)
        self.next_action = playback.addAction(tr('Nächster Titel'), window._playNextTrack)
        device = self._add_menu(tr('iPod'))
        device.addAction(tr('iPod auswählen…'), window.selectDevice)
        self.device_actions = []
        self.device_actions.append(device.addAction(tr('Neu einlesen'), window.resyncDevice))
        device.addSeparator()
        self.device_actions.append(device.addAction(tr('Medien manuell auswählen und übertragen…'), window.startPCSync))
        self.playlist_transfer_action = device.addAction(tr('Ausgewählte Playlist übertragen…'), lambda: self.playlist_command("transfer"))
        self.device_actions.append(device.addAction(tr('Sync-Einstellungen und Vorschau…'), window.showSyncPolicy))
        device.addSeparator()
        self.device_actions.append(device.addAction(tr('Geräte-Backups…'), window.showBackupBrowser))
        tools = device.addMenu(tr('Verwaltung'))
        self.device_actions.append(tools.addAction(tr('Speicherverwaltung…'), window.showDatabaseStorage))
        self.device_actions.append(tools.addAction(tr('Tags normalisieren…'), window._onIpodTagFixesRequested))
        self.photos_action = tools.addAction(tr('Fotos…'), lambda: window._open_device_category("Photos"))
        device.addSeparator()
        self.device_actions.append(device.addAction(tr('Sicher auswerfen'), window._onEjectDevice))
        help_menu = self._add_menu(tr('Hilfe'))
        help_menu.addAction(tr('Protokollordner öffnen'), self.open_logs)
        help_menu.addSeparator()
        self.about_action = help_menu.addAction(tr('Über DeinTunes…'), self.show_about)
        for menu in (edit, playlist_menu, marked, view, device_views, playback, device, tools, self.podcast_menu):
            menu.aboutToShow.connect(self.refresh_menu_actions)
        layout.addWidget(self.menus)
        layout.addStretch(1)
        self.connection = QLabel()
        self.connection.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.connection)
        self.set_connected(False)

    def _add_menu(self, title):
        menu = NativeMenu(title, self)
        self._menu_objects.append(menu)
        self.menus.addMenu(menu)
        return menu

    def change_language(self, code):
        from PyQt6.QtWidgets import QMessageBox
        settings = replace(self.window.settings_service.get_global_settings())
        if settings.ui_language == code:
            return
        settings.ui_language = code
        try:
            self.window.settings_service.save_global_settings(settings)
        except Exception as exc:
            QMessageBox.critical(self, tr("Sprache nicht gespeichert"), str(exc))
            return
        QMessageBox.information(self, "Sprache / Language",
                                "Bitte DeinTunes neu starten, um Deutsch zu verwenden." if code == "de"
                                else "Please restart DeinTunes to use English.")

    def playlist_command(self, command):
        self.navigate("Playlists")
        getattr(self.window.localMusicBrowser.local_playlists, command)()

    def choose_music_folders(self):
        self.navigate("Tracks")
        self.window._choose_local_media_folders()

    def add_library_sources(self, folder):
        self.navigate("Tracks")
        self.window.localMusicBrowser.add_sources(folder=folder)

    def set_local_checked(self, checked):
        browser = self.window.localMusicBrowser
        if browser is None or self.window._library_source != "pc" or browser.stack.currentWidget() is not browser.table:
            return
        from iopenpod.application.local_index import MediaIndex
        index = MediaIndex()
        try:
            tracks = browser.selected_tracks()
            index.set_checked([track.path for track in tracks], checked)
            self.window.statusBar().showMessage(f"{len(tracks)} lokale Titel " + ("markiert" if checked else "nicht mehr markiert"), 5000)
        finally:
            index.close()

    def show_about(self):
        from .aboutPodSync import AboutPodSync
        AboutPodSync(self.window).exec()

    def connect_podcast_menu(self):
        podcasts = self.podcast_menu
        browser = self.window.musicBrowser.podcastBrowser
        podcasts.addAction(tr('Podcast abonnieren…'), browser._on_search)
        import_action = self.file_menu.addAction(tr('Podcast-Abos importieren…'), browser.import_subscriptions)
        self.file_menu.insertAction(self.file_menu.actions()[0], import_action)
        podcasts.addAction(tr('Ausgewählte Abonnements beenden…'), browser.unsubscribe_selected)
        self.podcast_refresh_action = podcasts.addAction(tr('Alle Feeds aktualisieren'), browser._on_refresh_all)
        self.podcast_refresh_action.setShortcut("F5")
        browser.feed_refresh_state_changed.connect(lambda busy: self.podcast_refresh_action.setEnabled(not busy))
        podcasts.addSeparator()
        self.podcast_download_action = podcasts.addAction(tr('Ausgewählte Folgen laden'), browser.download_selected)
        podcasts.addAction(tr('Downloads…'), browser.downloads_dialog.show)
        podcasts.addAction(browser.download_folder)
        podcast_settings = self.podcast_settings_action
        podcast_settings.toggled.connect(browser._feed_settings_button.setChecked)
        browser._feed_settings_button.toggled.connect(podcast_settings.setChecked)
        self.podcast_view_menu.addAction(tr('Podcastreihen'), lambda: self.show_podcasts("series"))
        self.podcast_view_menu.addAction(tr('Neueste Podcasts'), lambda: self.show_podcasts("latest"))
        self.podcast_view_menu.addSeparator()
        unplayed = self.podcast_view_menu.addAction(tr('Nur ungespielte Folgen'))
        unplayed.setCheckable(True)
        unplayed.setChecked(browser.unplayed.isChecked())
        unplayed.toggled.connect(browser.unplayed.setChecked)
        browser.unplayed.toggled.connect(unplayed.setChecked)
        badges = self.podcast_view_menu.addMenu(tr('Zähler bei Podcastreihen'))
        group = QActionGroup(self)
        group.setExclusive(True)
        for value, title in (("unplayed", "Ungehört"), ("not_transferred", "Noch nicht auf diesem iPod")):
            action = badges.addAction(tr(title))
            action.setCheckable(True)
            action.setChecked(self.window.settings_service.get_global_settings().podsync_podcast_badge == value)
            group.addAction(action)
            action.triggered.connect(lambda checked, mode=value: self.set_podcast_badge(mode))

    def show_podcasts(self, mode):
        self.navigate("Podcasts")
        self.window.musicBrowser.podcastBrowser.show_presentation(mode)

    def open_logs(self):
        from pathlib import Path

        from PyQt6.QtCore import QUrl
        from PyQt6.QtGui import QDesktopServices

        from iopenpod.infrastructure.settings_paths import default_data_dir
        custom = self.window.settings_service.get_global_settings().log_dir
        path = Path(custom) if custom else Path(default_data_dir()) / "logs"
        path.mkdir(parents=True, exist_ok=True)
        QDesktopServices.openUrl(QUrl.fromLocalFile(str(path)))

    def refresh_menu_actions(self):
        window = self.window
        local = window._library_source == "pc" and window.centralStack.currentIndex() == 0
        browser = window.localMusicBrowser
        playlists = browser.local_playlists if browser is not None else None
        selected_playlist = playlists.selected if local and window.sidebar.selectedCategory == "Playlists" and playlists else None
        self.playlist_rules_action.setEnabled(bool(selected_playlist and "smart_playlist_rules" in selected_playlist))
        self.playlist_delete_action.setEnabled(bool(selected_playlist))
        self.playlist_transfer_action.setEnabled(bool(selected_playlist) and self._connected)
        self.marked_menu_action.setEnabled(bool(local and browser and browser.stack.currentWidget() is browser.table and browser.selected_tracks()))
        podcast = window.musicBrowser.podcastBrowser
        podcast_active = local and window.sidebar.selectedCategory == "Podcasts"
        if hasattr(self, "podcast_refresh_action"):
            self.podcast_refresh_action.setEnabled(podcast._store is not None and not podcast._refreshing)
        self.podcast_settings_action.setEnabled(bool(podcast_active and podcast._selected_feed))
        if hasattr(self, "podcast_download_action"):
            self.podcast_download_action.setEnabled(bool(podcast_active and podcast.selected_episode_rows()))
        can_delete = False
        if local and podcast_active:
            can_delete = bool(podcast.selected_episode_rows())
        elif local and selected_playlist:
            can_delete = True
        elif local and browser and browser.stack.currentWidget() is browser.table:
            can_delete = bool(browser.selected_tracks())
        elif window._library_source == "ipod" and window.centralStack.currentIndex() == 0:
            device_browser = window.musicBrowser
            category = device_browser._current_category
            if category == "Device Podcasts":
                can_delete = bool(device_browser.devicePodcastTree.selected_rows())
            elif category == "Playlists":
                can_delete = bool(device_browser.playlistBrowser.trackList._get_selected_tracks() or device_browser.playlistBrowser._current_playlist)
            elif category not in ("Photos", "Podcasts"):
                can_delete = bool(device_browser.browserTrack._get_selected_tracks())
        self.delete_action.setEnabled(can_delete)
        for action in self.device_actions:
            action.setEnabled(self._connected)
        for category, action in self.device_view_actions.items():
            action.setEnabled(window.sidebar.device_shortcuts[category].isEnabled())
        caps = window.device_session_service.current_session().capabilities
        self.photos_action.setEnabled(self._connected and bool(caps and caps.supports_photo))
        index, tracks = window._playback_index, window._playback_tracks
        self.play_action.setEnabled(0 <= index < len(tracks))
        self.previous_action.setEnabled(index > 0)
        self.next_action.setEnabled(0 <= index < len(tracks) - 1)

    def set_podcast_badge(self, mode):
        settings = replace(self.window.settings_service.get_global_settings())
        settings.podsync_podcast_badge = mode
        self.window.settings_service.save_global_settings(settings)
        browser = self.window.musicBrowser.podcastBrowser
        browser._refresh_feed_list()
        browser._refresh_filter()

    def navigate(self, category):
        self.window._show_default_page()
        self.window.sidebar.selectCategory(category, force_emit=True)

    def library_maintenance(self):
        from .libraryMaintenance import LibraryMaintenance
        LibraryMaintenance(self.window).exec()

    def delete_selection(self):
        window = self.window
        if window.centralStack.currentIndex() != 0:
            return
        if window._library_source == "ipod":
            window.musicBrowser.delete_selected()
        elif window.sidebar.selectedCategory == "Podcasts":
            window.musicBrowser.podcastBrowser.delete_selected()
        elif window.sidebar.selectedCategory == "Playlists" and window.localMusicBrowser is not None:
            playlists = window.localMusicBrowser.local_playlists
            if playlists._selected_result_rows():
                playlists.remove_tracks()
            else:
                playlists.remove()
        elif window.localMusicBrowser is not None:
            window.localMusicBrowser.delete_selected()

    def set_connected(self, connected):
        self._connected = bool(connected)
        self.connection.setText(tr('● VERBUNDEN') if connected else tr('● GETRENNT'))
        color = paint_css("status.success.text") if connected else paint_css("text.tertiary")
        self.connection.setStyleSheet(f"font-size: {Metrics.FONT_XS}pt; font-weight: 600; color: {color}; padding: 5px 10px;")

    def toggle_theme(self):
        self.set_theme("light" if current_theme().is_dark else "dark")

    def refresh_theme_actions(self):
        self.theme_actions["dark" if current_theme().is_dark else "light"].setChecked(True)

    def set_theme(self, mode):
        settings = replace(self.window.settings_service.get_global_settings())
        settings.theme_mode = mode
        self.window.settings_service.save_global_settings(settings)
        # Keep the open settings form in sync without reloading its other fields
        # or emitting the auto-save signal a second time.
        if self.window._settingsPage is not None:
            combo = self.window._settingsPage.theme_mode_combo.combo
            with QSignalBlocker(combo):
                combo.setCurrentText("Light" if settings.theme_mode == "light" else "Dark")
        apply_theme_selection(settings.theme_mode, settings.light_theme, settings.dark_theme,
                              settings.high_contrast, resolve_accent_color(settings.accent_color))
        self.window._refresh_theme_colors()

    def set_quick_actions(self, enabled):
        settings = replace(self.window.settings_service.get_global_settings())
        settings.podsync_quick_actions = enabled
        self.window.settings_service.save_global_settings(settings)
        self.window.musicBrowser.podcastBrowser._episode_list.schedule_viewport_refresh(force=True)
