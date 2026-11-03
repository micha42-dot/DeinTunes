"""Project credits and bundled component licenses, available without a network."""

import json
from html import escape

from PyQt6.QtCore import Qt
from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import (
    QDialog,
    QDialogButtonBox,
    QHBoxLayout,
    QLabel,
    QListWidget,
    QListWidgetItem,
    QSplitter,
    QTabWidget,
    QTextBrowser,
    QVBoxLayout,
    QWidget,
)

from iopenpod.gui.styles import FONT_FAMILY, Metrics, button_css, paint_css
from iopenpod.infrastructure.i18n import language, tr
from iopenpod.infrastructure.version import get_version
from iopenpod.resources import resource_path


class AboutPodSync(QDialog):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setWindowTitle(tr('Über DeinTunes'))
        self.setMinimumSize(600, 410)
        self.resize(760, 510)
        self.catalog = json.loads(resource_path("assets", "licenses", "catalog.json").read_text(encoding="utf-8"))
        root = QVBoxLayout(self)
        root.setContentsMargins(24, 20, 24, 16)
        root.setSpacing(16)
        title = QLabel(f"DeinTunes {get_version()}")
        title.setFont(QFont(FONT_FAMILY, Metrics.FONT_PAGE_TITLE, QFont.Weight.DemiBold))
        root.addWidget(title)
        self.author = QLabel(tr('Autor von DeinTunes: Michael Förtsch'))
        self.author.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD))
        root.addWidget(self.author)

        self.tabs = QTabWidget()
        self.project = QTextBrowser()
        self.project.setOpenExternalLinks(True)
        self.project.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD))
        self.project.setStyleSheet(f"QTextBrowser {{ background: {paint_css('surface.default')}; border: none; padding: 12px; }}")
        upstream = self.catalog["upstream"]
        self.project.setHtml(
            "<p>DeinTunes ist eine native Anwendung zum Verwalten deiner lokalen Mediathek "
            "und zum Übertragen von Musik, Podcasts und weiteren Medien auf klassische iPods.</p>"
            "<p><b>Konzept, Gestaltung und Weiterentwicklung von DeinTunes:</b><br>Michael Förtsch</p>"
            "<p><b>Lizenz des eigenen Projektcodes:</b><br>MIT License<br>Copyright © 2026 Michael Förtsch</p>"
            f'<p><b>Technische Grundlage:</b><br><a href="{escape(upstream["origin"], quote=True)}">iOpenPod</a> '
            f'{escape(upstream["version"])} und dessen Mitwirkende. '
            "DeinTunes passt die ursprüngliche Anwendung an und entwickelt sie weiter.</p>"
            "<p><b>Lizenz der iOpenPod-Grundlage:</b><br>MIT License<br>"
            "Copyright © 2025 John Gibbons</p>"
            "<p>Die verwendeten Bibliotheken haben eigene Lizenzbedingungen, darunter "
            "PyQt6 (GPL-3.0-only), Mutagen (GPL-2.0-or-later), Qt (LGPL v3) und Python (PSF License). "
            "Bei Verteilung des Gesamtprogramms gelten zusätzlich die jeweiligen Komponentenpflichten. "
            "Die mitgelieferten Lizenztexte und Paketangaben findest du im Reiter <b>Lizenzen</b>.</p>"
            f'<p>Übernommener iOpenPod-Stand: <a href="{escape(upstream["origin"], quote=True)}/commit/{escape(upstream["commit"])}">'
            f'{escape(upstream["commit"][:12])}</a></p>'
        )
        if language() == "en":
            self.project.setHtml(
                "<p>DeinTunes is a native application for managing a local media library and transferring music, podcasts and other media to classic iPods.</p>"
                "<p><b>Concept, design and development:</b><br>Michael Förtsch</p>"
                "<p><b>License for the project's own code:</b><br>MIT License<br>Copyright © 2026 Michael Förtsch</p>"
                f'<p><b>Based on:</b><br><a href="{escape(upstream["origin"], quote=True)}">iOpenPod</a> {escape(upstream["version"])} and its contributors.</p>'
                "<p><b>Upstream license:</b><br>MIT License<br>Copyright © 2025 John Gibbons</p>"
                "<p>Bundled libraries have their own licenses. The Licenses tab contains their full texts.</p>"
            )
        self.tabs.addTab(self.project, tr("Projekt"))

        licenses = QWidget()
        licenses_layout = QVBoxLayout(licenses)
        licenses_layout.setContentsMargins(0, 8, 0, 0)
        splitter = QSplitter(Qt.Orientation.Horizontal)
        self.components = QListWidget()
        self.components.setAccessibleName(tr("Komponenten und Lizenzen"))
        self.license_text = QTextBrowser()
        self.license_text.setFont(QFont(FONT_FAMILY, Metrics.FONT_SM))
        self.license_text.setAccessibleName("Vollständiger Lizenztext")
        for entry in self.catalog["components"]:
            item = QListWidgetItem(f'{entry["name"]} {entry["version"]}')
            item.setData(Qt.ItemDataRole.UserRole, entry)
            item.setToolTip(entry["license"])
            self.components.addItem(item)
        splitter.addWidget(self.components)
        splitter.addWidget(self.license_text)
        splitter.setStretchFactor(1, 1)
        splitter.setSizes([220, 470])
        licenses_layout.addWidget(splitter)
        self.components.currentItemChanged.connect(self._select_license)
        self.tabs.addTab(licenses, tr("Lizenzen"))
        self.components.setCurrentRow(0)
        root.addWidget(self.tabs, 1)

        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Close)
        buttons.button(QDialogButtonBox.StandardButton.Close).setText(tr('Schließen'))
        buttons.button(QDialogButtonBox.StandardButton.Close).setStyleSheet(button_css("secondary", "sm"))
        buttons.rejected.connect(self.reject)
        row = QHBoxLayout()
        row.addStretch()
        row.addWidget(buttons)
        root.addLayout(row)

    def _select_license(self, item, previous=None):
        if item is None:
            return
        entry = item.data(Qt.ItemDataRole.UserRole)
        text = resource_path("assets", "licenses", entry["file"]).read_text(encoding="utf-8")
        self.license_text.setPlainText(f'{entry["name"]} {entry["version"]}\n{entry["license"]}\n\n{text}')
