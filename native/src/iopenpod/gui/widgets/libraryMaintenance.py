"""Explicit host-only backup, restore, and migration actions."""

from PyQt6.QtWidgets import QDialog, QFileDialog, QLabel, QMessageBox, QPushButton, QVBoxLayout

from iopenpod.gui.styles import button_css
from iopenpod.infrastructure.i18n import tr


class LibraryMaintenance(QDialog):
    def __init__(self, window):
        super().__init__(window)
        self.setWindowTitle(tr('Lokale Mediathek sichern und übernehmen'))
        self.resize(620, 300)
        root = QVBoxLayout(self)
        root.setContentsMargins(16, 16, 16, 16)
        root.setSpacing(12)
        note = QLabel(
            tr('Sicherungen enthalten Einstellungen, Podcast-Abos, Hörmarkierungen, Wiedergabefortschritt und lokale Playlists. Audio- und Videodateien werden nicht kopiert. Wiederherstellung und Import erfolgen beim nächsten Programmstart; vorher wird der aktuelle Zustand gesichert. Der iPod bleibt unverändert.'))
        note.setWordWrap(True)
        root.addWidget(note)
        for text, callback in (("Metadaten sichern…", self.backup), ("Sicherung wiederherstellen…", self.restore), ("Alte PodSync-Datenbank übernehmen…", self.migrate)):
            button = QPushButton(text)
            button.setFixedHeight(32)
            button.setStyleSheet(button_css("secondary", "md"))
            button.clicked.connect(callback)
            root.addWidget(button)
        self.status = QLabel()
        self.status.setWordWrap(True)
        root.addWidget(self.status)

    def backup(self):
        from iopenpod.application.library_backup import create_backup
        path, _ = QFileDialog.getSaveFileName(self, tr('Metadaten sichern'), "DeinTunes-Mediathek.zip", "ZIP-Sicherung (*.zip)")
        if path:
            try:
                create_backup(path)
                self.status.setText(tr('Sicherung erstellt: {v0}', v0=path))
            except Exception as exc:
                QMessageBox.warning(self, tr('Sicherung fehlgeschlagen'), str(exc))

    def restore(self):
        from iopenpod.application.legacy_library import migration_path
        from iopenpod.application.library_backup import read_backup, schedule_restore
        path, _ = QFileDialog.getOpenFileName(self, tr('Metadaten wiederherstellen'), "", "ZIP-Sicherung (*.zip)")
        if not path:
            return
        try:
            if migration_path().exists():
                raise ValueError("Ein Import ist bereits vorgemerkt. Bitte zuerst DeinTunes neu starten.")
            contents = read_backup(path)
            details = "\n".join(contents)
            if QMessageBox.question(self, tr('Wiederherstellung bestätigen'), tr('Diese lokalen Daten beim nächsten Start ersetzen?\n\n{v0}\n\nDanach bitte DeinTunes schließen und neu starten. Änderungen bis zum Neustart werden zuvor gesichert.', v0=details)) != QMessageBox.StandardButton.Yes:
                return
            schedule_restore(path)
            self.status.setText(tr('Wiederherstellung vorgemerkt. Bitte DeinTunes schließen und neu starten.'))
        except Exception as exc:
            QMessageBox.warning(self, tr('Wiederherstellung nicht vorgemerkt'), str(exc))

    def migrate(self):
        from iopenpod.application.legacy_library import inspect_legacy, schedule_migration
        path, _ = QFileDialog.getOpenFileName(self, tr('Bisherige PodSync-Datenbank'), "podsync.db", "SQLite-Datenbank (*.db *.sqlite *.sqlite3)")
        if not path:
            return
        try:
            plan = inspect_legacy(path)
            folders = "\n".join(plan["music_folders"])
            details = (
                f"{len(plan['feeds'])} Podcast-Abos, {len(plan['playlists'])} Playlists und {len(plan['music_folders'])} Musikordner ergänzen?\n\n{folders}\n\n"
                f"Die Musikordner werden vollständig eingelesen. {plan['missing_files']} Dateien fehlen. "
                f"{len(plan['queue_history'])} alte Queue-Einträge werden nur als Importhistorie aufbewahrt und nicht ausgeführt. "
                "Bestehende Einträge und Originaldateien bleiben erhalten."
            )
            if QMessageBox.question(self, tr('Import bestätigen'), details) != QMessageBox.StandardButton.Yes:
                return
            schedule_migration(plan)
            self.status.setText(tr('Import vorgemerkt. Bitte DeinTunes schließen und neu starten. Die Originaldatenbank und Mediendateien bleiben an ihrem Ablageort.'))
        except Exception as exc:
            QMessageBox.warning(self, tr('Import nicht vorgemerkt'), str(exc))
