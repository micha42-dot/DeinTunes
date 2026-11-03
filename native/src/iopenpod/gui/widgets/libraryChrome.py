"""Shared location, status and empty-table presentation for the media library."""
from PyQt6.QtCore import QEvent, QObject, Qt
from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import QFrame, QHBoxLayout, QLabel, QVBoxLayout, QWidget

from iopenpod.gui.styles import FONT_FAMILY, Design, Metrics, paint_css
from iopenpod.infrastructure.i18n import tr


class LibraryLocationBar(QFrame):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setObjectName("libraryLocationBar")
        self.setStyleSheet(f"QFrame#libraryLocationBar {{ background:{paint_css('canvas.default')}; border:none; border-bottom:1px solid {paint_css('border.subtle')}; }}")
        layout = QHBoxLayout(self)
        layout.setContentsMargins(Design.PAGE_MARGIN, 4, Design.PAGE_MARGIN, 4)
        layout.setSpacing(Design.CONTROL_GAP)
        self.source = QLabel()
        self.source.setFont(QFont(FONT_FAMILY, Metrics.FONT_SM))
        self.source.setStyleSheet(f"color:{paint_css('text.secondary')}; background:transparent;")
        self.category = QLabel()
        self.category.setFont(QFont(FONT_FAMILY, Metrics.FONT_SM, QFont.Weight.DemiBold))
        self.category.setStyleSheet(f"color:{paint_css('text.primary')}; background:transparent;")
        layout.addWidget(self.source)
        layout.addWidget(self.category)
        layout.addStretch(1)
        self.setMinimumHeight(28)

    def set_location(self, category, local):
        names = {"Tracks": "Musik", "Albums": "Musik", "Artists": "Musik", "Genres": "Musik",
                 "Podcasts": "Podcasts", "Audiobooks": "Hörbücher", "TV Shows": "Serien",
                 "Movies": "Filme", "Videos": "Videos", "Music Videos": "Videos",
                 "Playlists": "Playlists", "Photos": "Fotos"}
        source = tr("Auf diesem PC") if local else tr("Auf diesem iPod")
        title = tr(names.get(category, category))
        if self.source.text() != source + "  ›":
            self.source.setText(source + "  ›")
        if self.category.text() != title:
            self.category.setText(title)
        self.setAccessibleName(source + " · " + title)


def style_library_status(label):
    label.setFont(QFont(FONT_FAMILY, Metrics.FONT_SM))
    label.setContentsMargins(Design.PAGE_MARGIN, Design.CONTROL_GAP, Design.PAGE_MARGIN, Design.CONTROL_GAP)
    label.setStyleSheet(f"color:{paint_css('text.secondary')}; background:{paint_css('canvas.default')}; border:none; border-top:1px solid {paint_css('border.subtle')};")


class TableEmptyState(QObject):
    """One empty-state title over the intact model and table header."""
    def __init__(self, view, text):
        super().__init__(view)
        self.view, self.text = view, text
        self.panel = QWidget(view.viewport())
        self.panel.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        self.panel.setStyleSheet("background:transparent; border:none;")
        layout = QVBoxLayout(self.panel)
        layout.setContentsMargins(12, 12, 12, 12)
        layout.setSpacing(Design.CONTROL_GAP)
        layout.addStretch(1)
        self.title = QLabel()
        self.title.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD, QFont.Weight.DemiBold))
        self.title.setStyleSheet(f"color:{paint_css('text.secondary')};")
        self.title.setTextFormat(Qt.TextFormat.PlainText)
        self.title.setWordWrap(True)
        self.title.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.title)
        layout.addStretch(1)
        view.viewport().installEventFilter(self)
        model = view.model()
        for signal in (model.modelReset, model.rowsInserted, model.rowsRemoved, model.layoutChanged):
            signal.connect(self.update)
        self.update()

    def update(self, *args):
        self.title.setText(self.text())
        rect = self.view.viewport().rect()
        width = max(0, min(420, rect.width() - 32))
        height = max(0, min(130, rect.height() - 24))
        self.panel.resize(width, height)
        self.panel.move(max(0, (rect.width() - width) // 2), max(0, (rect.height() - height) // 2))
        self.panel.setVisible(self.view.model().rowCount() == 0)
        self.panel.raise_()

    def eventFilter(self, watched, event):
        if event.type() in (QEvent.Type.Resize, QEvent.Type.Show):
            self.update()
        return False
