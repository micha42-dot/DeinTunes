"""Construction of the window hierarchy, separate from device and sync workflows."""
from PyQt6.QtCore import Qt
from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import QHBoxLayout, QLabel, QPushButton, QStackedWidget, QVBoxLayout, QWidget

from iopenpod.gui.styles import FONT_FAMILY, Metrics, accent_btn_css, paint_css
from iopenpod.gui.widgets.musicBrowser import MusicBrowser
from iopenpod.gui.widgets.sidebar import Sidebar
from iopenpod.infrastructure.i18n import tr


def build_window_layout(window):
    window._ui_metrics = window._theme_geometry_signature()
    from iopenpod.gui.widgets.podsyncHeader import PodSyncHeader
    window.podsyncHeader = PodSyncHeader(window)
    window.setMenuWidget(window.podsyncHeader)
    s = window.settings_service.get_effective_settings()
    Metrics.apply_grid_item_scale(getattr(s, "grid_item_size", "large"))

    # Main browsing page
    window.mainWidget = QWidget()
    window.mainLayout = QHBoxLayout(window.mainWidget)
    window.mainLayout.setContentsMargins(0, 0, 0, 0)
    window.mainLayout.setSpacing(0)

    window.musicBrowser = MusicBrowser(
        settings_service=window.settings_service,
        device_sessions=window.device_session_service,
        libraries=window.library_service,
    )
    window.musicBrowser.podcastBrowser.podcast_sync_requested.connect(window._onPodcastSyncRequested)
    window.musicBrowser.podcastBrowser.podcast_drop_requested.connect(window._on_manual_drop_plan)
    window.musicBrowser.podcastBrowser.policy_sync_requested.connect(window.showSyncPolicy)
    window.musicBrowser.album_conversion_requested.connect(window._onAlbumConversionRequested)
    window.musicBrowser.playback_requested.connect(window._onTrackPlaybackRequested)
    window.musicBrowser.browserTrack.split_chapters_requested.connect(window._onChapterSplitRequested)
    window.musicBrowser.browserTrack.remove_from_ipod_requested.connect(window._onRemoveFromIpod)
    window.musicBrowser.devicePodcastTree.delete_requested.connect(window._onRemoveFromIpod)
    window.musicBrowser.playlistBrowser.trackList.split_chapters_requested.connect(window._onChapterSplitRequested)
    window.musicBrowser.playlistBrowser.trackList.remove_from_ipod_requested.connect(window._onRemoveFromIpod)

    window.podsyncHeader.connect_podcast_menu()
    window.sidebar = Sidebar()
    window.sidebar.category_changed.connect(window._select_library_category)
    window.sidebar.device_renamed.connect(window._onDeviceRenamed)
    window.sidebar.eject_requested.connect(window._onEjectDevice)
    window.sidebar.deviceButton.clicked.connect(window.selectDevice)
    window.sidebar.rescanButton.clicked.connect(window.resyncDevice)
    window.sidebar.syncButton.clicked.connect(window.showSyncPolicy)
    window.sidebar.backupButton.clicked.connect(window.showBackupBrowser)
    window.sidebar.tag_fixes_requested.connect(window._onIpodTagFixesRequested)
    window.sidebar.manage_storage_requested.connect(window.showDatabaseStorage)

    window.mainContentStack = QStackedWidget()
    from iopenpod.gui.widgets.libraryChrome import LibraryLocationBar
    window.contentPane = QWidget()
    content_layout = QVBoxLayout(window.contentPane)
    content_layout.setContentsMargins(0, 0, 0, 0)
    content_layout.setSpacing(0)
    window.locationBar = LibraryLocationBar()
    content_layout.addWidget(window.locationBar)
    content_layout.addWidget(window.mainContentStack, 1)

    from iopenpod.gui.styles import make_scroll_area
    from iopenpod.gui.widgets.podsyncShell import PodSyncLibraryPane, add_device_shortcuts
    window.libraryPane = PodSyncLibraryPane(window.sidebar, window.musicBrowser.podcastBrowser, window.musicBrowser.playlistBrowser, window)
    window.musicBrowser.podcastBrowser._feed_list.itemClicked.connect(lambda item: window._select_library_category("Podcasts"))
    window._library_source = "pc"
    window._device_category = "Tracks"
    window.localMusicBrowser = None
    add_device_shortcuts(window.sidebar, window._open_device_category)
    window.devicePane = make_scroll_area()
    window.devicePane.setObjectName("podsyncDevicePane")
    window.devicePane.setStyleSheet(
        'QScrollArea#podsyncDevicePane { border: 2px solid transparent; }'
        'QScrollArea#podsyncDevicePane[podsyncDropActive="true"] {'
        f"border: 2px solid {paint_css('control.primary.fill')}; }}"
    )
    window.devicePane.setFixedWidth(window.sidebar.width() + 18)
    window.devicePane.setHorizontalScrollBarPolicy(Qt.ScrollBarPolicy.ScrollBarAlwaysOff)
    window.devicePane.setWidget(window.sidebar)
    window.mainLayout.addWidget(window.libraryPane)
    window.mainLayout.addWidget(window.contentPane, 1)
    window.mainLayout.addWidget(window.devicePane)
    window.centralStack.addWidget(window.mainWidget)  # Index 0

    # Sync review page
    window._syncReview = None
    sync_placeholder = QWidget()
    window.centralStack.addWidget(sync_placeholder)  # Index 1

    # Settings page
    window._settingsPage = None
    window._settingsPlaceholder = QWidget()
    window.centralStack.addWidget(window._settingsPlaceholder)  # Index 2

    # Keep stable stack indices without constructing unopened device tools.
    window._backupBrowser = None
    window._selectiveSyncBrowser = None
    window._databaseStorageBrowser = None
    window._device_page_placeholders = {"syncReview": sync_placeholder}
    for name in ("backupBrowser", "selectiveSyncBrowser", "databaseStorageBrowser"):
        placeholder = QWidget()
        window._device_page_placeholders[name] = placeholder
        window.centralStack.addWidget(placeholder)  # Indices 3, 4, 5

    # No-device placeholder section (shown in content area; sidebar stays visible)
    window.noDeviceWidget = QWidget()
    no_device_layout = QVBoxLayout(window.noDeviceWidget)
    no_device_layout.setContentsMargins((36), (36), (36), (36))
    no_device_layout.setSpacing(12)

    no_device_layout.addStretch(1)

    title = QLabel(tr('Deine Mediathek auf dem iPod'))
    title.setAlignment(Qt.AlignmentFlag.AlignCenter)
    title.setFont(QFont(FONT_FAMILY, Metrics.FONT_XXL, QFont.Weight.DemiBold))
    title.setStyleSheet(f"color: {paint_css('text.primary')}; background: transparent;")
    no_device_layout.addWidget(title)

    subtitle = QLabel(tr('Schließe deinen iPod an und wähle ihn aus.\nDanach kannst du Musik, Podcasts und Playlists verwalten.'))
    subtitle.setAlignment(Qt.AlignmentFlag.AlignCenter)
    subtitle.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD))
    subtitle.setStyleSheet(f"color: {paint_css('text.tertiary')}; background: transparent;")
    no_device_layout.addWidget(subtitle)

    select_btn = QPushButton(tr('iPod auswählen'))
    select_btn.setCursor(Qt.CursorShape.PointingHandCursor)
    select_btn.setFixedWidth(170)
    select_btn.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD, QFont.Weight.DemiBold))
    select_btn.setStyleSheet(accent_btn_css("lg"))
    select_btn.clicked.connect(window.selectDevice)

    select_row = QHBoxLayout()
    select_row.addStretch(1)
    select_row.addWidget(select_btn)
    select_row.addStretch(1)
    no_device_layout.addLayout(select_row)

    no_device_layout.addStretch(2)

    window.mainContentStack.addWidget(window.musicBrowser)  # Index 0
    window.mainContentStack.addWidget(window.noDeviceWidget)  # Index 1

    window.loadingDeviceWidget = QWidget()
    loading_layout = QVBoxLayout(window.loadingDeviceWidget)
    loading_layout.setContentsMargins((36), (36), (36), (36))
    loading_layout.setSpacing(12)
    loading_layout.addStretch(1)

    loading_title = QLabel(tr('Loading iPod...'))
    loading_title.setAlignment(Qt.AlignmentFlag.AlignCenter)
    loading_title.setFont(QFont(FONT_FAMILY, Metrics.FONT_XXL, QFont.Weight.DemiBold))
    loading_title.setStyleSheet(f"color: {paint_css('text.primary')}; background: transparent;")
    loading_layout.addWidget(loading_title)

    loading_subtitle = QLabel(tr('Reading library and device settings.'))
    loading_subtitle.setAlignment(Qt.AlignmentFlag.AlignCenter)
    loading_subtitle.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD))
    loading_subtitle.setStyleSheet(f"color: {paint_css('text.tertiary')}; background: transparent;")
    loading_layout.addWidget(loading_subtitle)
    loading_layout.addStretch(2)

    window.mainContentStack.addWidget(window.loadingDeviceWidget)  # Index 2
