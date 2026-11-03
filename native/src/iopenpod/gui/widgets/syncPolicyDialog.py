"""Per-iPod preferences: saving never starts a transfer."""

from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import QComboBox, QDialog, QDialogButtonBox, QFormLayout, QFrame, QLabel, QPushButton, QScrollArea, QSizePolicy, QVBoxLayout

from iopenpod.application.sync_policy import DeviceSyncPolicy
from iopenpod.gui.styles import button_css
from iopenpod.infrastructure.i18n import tr


class SyncPolicyDialog(QDialog):
    def __init__(self, policy, device_name, parent=None, *, supports_podcast=True):
        super().__init__(parent)
        self.setWindowTitle(tr('Sync-Einstellungen für diesen iPod'))
        self.setMinimumWidth(660)
        self.resize(720, 740)
        self.folders = list(policy.folders)
        self.preview_requested = False
        layout = QVBoxLayout(self)
        layout.setSpacing(16)
        title = QLabel(tr('Gerät: {v0}', v0=device_name))
        title.setWordWrap(True)
        layout.addWidget(title)
        hint = QLabel(tr('Standard: vollständig manuell. Das Anschließen, Herunterladen oder Ändern einer Einstellung startet keinen Sync.'))
        hint.setWordWrap(True)
        layout.addWidget(hint)
        form = QFormLayout()
        self.music = self._mode_combo(policy.music)
        self.podcasts = self._mode_combo(policy.podcasts, podcasts=True)
        self.podcasts.setEnabled(supports_podcast)
        if not supports_podcast:
            self.podcasts.setCurrentIndex(0)
        form.addRow(tr("Musik"), self.music)
        form.addRow("Podcasts", self.podcasts)
        layout.addLayout(form)
        self.sources = QPushButton()
        self.sources.setStyleSheet(button_css("secondary", "sm"))
        self.sources.clicked.connect(self.choose_folders)
        self._update_sources()
        layout.addWidget(self.sources)
        explanation = QLabel(
            tr(
                'Manuell: nur ausdrücklich ausgewählte oder hineingezogene Medien übertragen.\n\nSpiegeln: Musik aus den gewählten Ordnern '
                'bzw. alle lokal geladenen Folgen übernehmen. Geräteinhalte der jeweiligen Kategorie, die lokal fehlen, werden zur '
                'Löschung vorgeschlagen – auch manuell hinzugefügte.\n\nDiese Sitzung: nur seit dem Programmstart neu hinzugekommene '
                'Dateien ergänzen; nichts ersetzen oder löschen. Neu gewählte Ordner werden ab dem Speichern '
                'beobachtet.\n\nPodcast-Reihenregeln: Episodenanzahl, Reihenfolge und optionale Regeln wie „gehört → entfernen“ aus den '
                'Reiheneinstellungen anwenden. Diese Regeln gelten ausschließlich in diesem Modus.'
            )
        )
        explanation.setWordWrap(True)
        explanation.setAlignment(Qt.AlignmentFlag.AlignTop)
        explanation.setSizePolicy(QSizePolicy.Policy.Preferred, QSizePolicy.Policy.Minimum)
        scroll = QScrollArea()
        scroll.setFrameShape(QFrame.Shape.NoFrame)
        scroll.setWidgetResizable(True)
        scroll.setMinimumHeight(200)
        scroll.setWidget(explanation)
        layout.addWidget(scroll, 1)
        safety = QLabel(tr('Hörbücher, Filme, Fotos und Playlists bleiben manuell. Lokale Downloads bleiben erhalten.\nVor jeder regelbasierten Übertragung: Vorschau und Bestätigung. Löschungen erfordern zusätzliche Zustimmung.'))
        safety.setWordWrap(True)
        layout.addWidget(safety)
        buttons = QDialogButtonBox()
        cancel = buttons.addButton(tr("Abbrechen"), QDialogButtonBox.ButtonRole.RejectRole)
        save = buttons.addButton(tr("Speichern"), QDialogButtonBox.ButtonRole.AcceptRole)
        preview = buttons.addButton(tr("Speichern und Vorschau…"), QDialogButtonBox.ButtonRole.ActionRole)
        cancel.clicked.connect(self.reject)
        save.clicked.connect(self.accept)
        preview.clicked.connect(self._preview)
        cancel.setDefault(True)
        layout.addWidget(buttons)

    @staticmethod
    def _mode_combo(value, podcasts=False):
        box = QComboBox()
        for title, key in (("Manuell (Standard)", "manual"), ("Lokale Mediathek spiegeln", "mirror"), ("Nur Neuzugänge dieser Sitzung", "session")):
            box.addItem(tr(title), key)
        if podcasts:
            box.addItem(tr("Podcast-Reihenregeln anwenden"), "rules")
        box.setCurrentIndex(max(0, box.findData(value)))
        return box

    def _update_sources(self):
        self.sources.setText(tr('Lokale Musikordner wählen… ({v0})', v0=len(self.folders)))
        self.sources.setToolTip("\n".join(str(f.get("directory", f)) if isinstance(f, dict) else str(f) for f in self.folders))

    def choose_folders(self):
        from .syncReview import PCFolderDialog
        dialog = PCFolderDialog(self, self.folders, sync_available=False)
        dialog.foldersChanged.connect(self._folders_changed)
        dialog.exec()

    def _folders_changed(self, entries):
        self.folders = list(entries)
        self._update_sources()

    def _preview(self):
        self.preview_requested = True
        self.accept()

    def policy(self):
        return DeviceSyncPolicy(self.music.currentData(), self.podcasts.currentData(), tuple(self.folders))
