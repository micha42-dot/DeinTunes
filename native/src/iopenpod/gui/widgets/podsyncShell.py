"""PodSync's three-pane layout, using the original iOpenPod widgets/services."""

from PyQt6.QtWidgets import QFrame, QPushButton, QStackedWidget, QVBoxLayout, QWidget

from iopenpod.gui.styles import Design, button_css, make_sidebar_section_header, sidebar_panel_css
from iopenpod.gui.widgets.sidebarNavButton import SidebarNavButton
from iopenpod.infrastructure.i18n import tr


class PodSyncLibraryPane(QFrame):
    def __init__(self, sidebar, podcasts, playlists, window):
        super().__init__()
        self.setObjectName("podsyncLibrary")
        self.setStyleSheet(sidebar_panel_css("podsyncLibrary"))
        self.setFixedWidth(248)
        layout = QVBoxLayout(self)
        margin = Design.SIDEBAR_OUTER_MARGIN
        layout.setContentsMargins(margin, margin, margin, margin)
        layout.setSpacing(Design.CONTROL_GAP)
        layout.addWidget(make_sidebar_section_header(tr('AUF DIESEM PC')))
        self.pages = QStackedWidget()
        sidebar.sidebarLayout.removeWidget(sidebar.library_section)
        self.pages.addWidget(sidebar.library_section)
        podcast_page = QWidget()
        feed_layout = QVBoxLayout(podcast_page)
        feed_layout.setContentsMargins(0, 0, 0, 0)
        feed_layout.setSpacing(Design.CONTROL_GAP)
        self.back = QPushButton(tr('← Bibliotheksübersicht'))
        self.back.setStyleSheet(button_css("secondary", "sm"))
        self.back.setMinimumHeight(32)
        self.back.clicked.connect(lambda: sidebar.selectCategory("Tracks", force_emit=True))
        feed_layout.addWidget(self.back)
        # Move the existing feed list, including its context menus and signals.
        feed_layout.addWidget(podcasts.feed_panel, 1)
        self.pages.addWidget(podcast_page)
        playlist_page = QWidget()
        playlist_layout = QVBoxLayout(playlist_page)
        playlist_layout.setContentsMargins(0, 0, 0, 0)
        playlist_layout.setSpacing(Design.CONTROL_GAP)
        self.playlist_back = QPushButton(tr('← Bibliotheksübersicht'))
        self.playlist_back.setStyleSheet(button_css("secondary", "sm"))
        self.playlist_back.setMinimumHeight(32)
        self.playlist_back.clicked.connect(lambda: sidebar.selectCategory("Tracks", force_emit=True))
        playlist_layout.addWidget(self.playlist_back)
        self.playlist_layout = playlist_layout
        # Device playlist navigation stays with the device's central browser.
        self.pages.addWidget(playlist_page)
        layout.addWidget(self.pages)
        from .transferStatus import TransferStatus
        self.transfer_status = TransferStatus(window)
        layout.addWidget(self.transfer_status)
        sidebar.category_changed.connect(self.select_category)
        self.select_category(sidebar.selectedCategory)

    def select_category(self, category):
        pages = {"Podcasts": 1, "Playlists": 2}
        self.pages.setCurrentIndex(pages.get(category, 0))

    def set_local_playlists(self, view):
        self.playlist_layout.addWidget(view.navigation, 1)


def add_device_shortcuts(sidebar, activate):
    """Device categories mirror the PC library's order."""
    section = QWidget()
    layout = QVBoxLayout(section)
    layout.setContentsMargins(0, 0, 0, 0)
    layout.setSpacing(2)
    layout.addWidget(make_sidebar_section_header(tr('AUF DIESEM IPOD')))
    sidebar.device_shortcuts = {}
    for category, title in (("Tracks", "Musik"), ("Podcasts", "Podcasts"),
                            ("Audiobooks", "Hörbücher"), ("TV Shows", "Serien"),
                            ("Movies", "Filme"), ("Videos", "Videos"), ("Playlists", "Playlists")):
        button = SidebarNavButton(tr(title), icon_name=sidebar.category_glyphs[category])
        button.clicked.connect(lambda checked=False, value=category: activate(value))
        button.setToolTip(tr('Gerätebibliothek öffnen. Musik und Podcastfolgen zum Hinzufügen hierher ziehen. Änderungen mit Löschungen benötigen eine Bestätigung.'))
        button.setEnabled(False)
        layout.addWidget(button)
        sidebar.device_shortcuts[category] = button
    # Immediately below the device information and device actions.
    sidebar.sidebarLayout.insertWidget(2, section)
    sidebar.sidebarLayout.addStretch(1)
