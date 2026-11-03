"""PC/device navigation and creation of the lazy local media browser."""

def refresh_browsing_state(window):
    has_device = bool(window.device_manager.device_path)
    window.podsyncHeader.set_connected(has_device)
    if not has_device:
        window._library_source = "pc"
    local = window._library_source == "pc"
    window.sidebar.setVideoVisible(True)
    window.sidebar.setPodcastVisible(True)
    window.sidebar.setPhotoVisible(False)
    window.sidebar.setLibraryTabsVisible(True)
    window.sidebar.syncButton.setEnabled(has_device)
    window.sidebar.rescanButton.setEnabled(has_device)
    window.sidebar.setTagFixesAvailable(has_device and window.library_cache.is_ready())
    caps = window.device_session_service.current_session().capabilities
    for category, button in window.sidebar.device_shortcuts.items():
        supported = category not in {"Movies", "TV Shows", "Videos"} or bool(caps and caps.supports_video)
        supported = supported and (category != "Podcasts" or bool(caps and caps.supports_podcast))
        button.setEnabled(has_device and supported)
    if local:
        window._display_library_category(window.sidebar.selectedCategory, True)
    elif has_device:
        ready = window.library_cache.is_ready()
        if ready:
            window._display_library_category(window._device_category, False)
        else:
            window.mainContentStack.setCurrentIndex(2)
    else:
        window.mainContentStack.setCurrentIndex(1)


def open_device_category(window, category):
    if not window.device_manager.device_path:
        return
    window._library_source = "ipod"
    window._device_category = category
    window.centralStack.setCurrentIndex(0)
    window._display_library_category(category, False)


def select_pc_category(window, category):
    window._library_source = "pc"
    if hasattr(window, "libraryPane"):
        window.centralStack.setCurrentIndex(0)
    window._display_library_category(category, True)


def display_category(window, category, local):
    if not hasattr(window, "libraryPane"):
        return
    if hasattr(window, "locationBar"):
        window.locationBar.set_location(category, local)
    if category == "Podcasts" and local:
        window.musicBrowser._ensure_podcast_device()
        window.musicBrowser.updateCategory(category)
        window.musicBrowser.stack.setCurrentIndex(2)
        window.mainContentStack.setCurrentWidget(window.musicBrowser)
    elif local:
        if window.localMusicBrowser is None:
            from iopenpod.gui.widgets.localMusicBrowser import LocalMusicBrowser
            window.localMusicBrowser = LocalMusicBrowser(window.settings_service, window.device_session_service)
            window.localMusicBrowser.folders_requested.connect(window._choose_local_media_folders)
            window.localMusicBrowser.playlist_requested.connect(window._on_local_playlist_transfer)
            window.mainContentStack.addWidget(window.localMusicBrowser)
            window.libraryPane.set_local_playlists(window.localMusicBrowser.local_playlists)
        window.localMusicBrowser.ensure_loaded()
        window.localMusicBrowser.set_category(category)
        window.mainContentStack.setCurrentWidget(window.localMusicBrowser)
    elif window.device_manager.device_path:
        window.musicBrowser.updateCategory("Device Podcasts" if category == "Podcasts" else category)
        window.mainContentStack.setCurrentIndex(0 if window.library_cache.is_ready() else 2)
    else:
        window.mainContentStack.setCurrentIndex(1)
    for key, button in window.sidebar.device_shortcuts.items():
        button.setSelected(not local and key == category)


