"""Host download jobs and progress UI, independent of the attached device."""

import threading
import time

from PyQt6.QtCore import QObject, QRunnable, pyqtSignal
from PyQt6.QtWidgets import QAbstractItemView, QDialog, QHBoxLayout, QLabel, QProgressBar, QPushButton, QTableWidget, QTableWidgetItem, QVBoxLayout

from iopenpod.gui.styles import button_css, progress_bar_css, table_css
from iopenpod.infrastructure.i18n import tr
from iopenpod.podcasts.resumable_download import download_local_episode


class DownloadToken:
    def __init__(self):
        self.event = threading.Event()

    def is_cancelled(self):
        return self.event.is_set()


class DownloadSignals(QObject):
    progress = pyqtSignal(object, object, object)
    completed = pyqtSignal(object, str, str)


class DownloadJob(QRunnable):
    def __init__(self, key, episode, directory):
        super().__init__()
        self.key, self.episode, self.directory = key, episode, directory
        self.token = DownloadToken()
        self.signals = DownloadSignals()
        self.last_update = 0.0

    def progress(self, done, total):
        now = time.monotonic()
        if now - self.last_update >= 0.15 or done == total:
            self.last_update = now
            self.signals.progress.emit(self.key, done, total)

    def run(self):
        try:
            if self.token.is_cancelled():
                raise RuntimeError("Abgebrochen")
            path = download_local_episode(self.episode, self.directory, self.progress, self.token)
        except Exception as exc:
            self.signals.completed.emit(self.key, "", "Abgebrochen" if self.token.is_cancelled() else str(exc))
        else:
            self.signals.completed.emit(self.key, path, "")


class DownloadsDialog(QDialog):
    def __init__(self, browser):
        super().__init__(browser)
        self.browser = browser
        self.setWindowTitle(tr('Podcast-Downloads'))
        self.resize(850, 440)
        root = QVBoxLayout(self)
        note = QLabel(tr('Downloads laufen auch ohne iPod weiter. Wiederholen setzt unterbrochene Downloads fort, wenn der Server dies unterstützt; andernfalls beginnt die Übertragung erneut.'))
        note.setWordWrap(True)
        root.addWidget(note)
        self.table = QTableWidget(0, 4)
        self.table.setStyleSheet(table_css())
        self.table.verticalHeader().setDefaultSectionSize(36)
        self.table.setEditTriggers(QAbstractItemView.EditTrigger.NoEditTriggers)
        self.table.setHorizontalHeaderLabels([tr(x) for x in ("Podcast / Folge", "Fortschritt", "Status", "Aktion")])
        self.table.setColumnWidth(0, 340)
        self.table.setColumnWidth(1, 140)
        self.table.setColumnWidth(2, 190)
        self.table.verticalHeader().hide()
        root.addWidget(self.table)
        actions = QHBoxLayout()
        cancel = QPushButton(tr('Alle abbrechen'))
        cancel.setStyleSheet(button_css("secondary", "sm"))
        cancel.clicked.connect(browser.cancel_downloads)
        actions.addWidget(cancel)
        close = QPushButton(tr('Schließen'))
        close.setStyleSheet(button_css("secondary", "sm"))
        close.clicked.connect(self.hide)
        actions.addWidget(close)
        root.addLayout(actions)
        self.rows = {}

    def update_record(self, key, record):
        if key not in self.rows:
            row = self.table.rowCount()
            self.rows[key] = row
            self.table.insertRow(row)
            for column in range(3):
                self.table.setItem(row, column, QTableWidgetItem())
            bar = QProgressBar()
            bar.setStyleSheet(progress_bar_css())
            self.table.setCellWidget(row, 1, bar)
            button = QPushButton()
            button.setStyleSheet(button_css("secondary", "sm"))
            button.clicked.connect(lambda checked=False, k=key: self.browser.download_action(k))
            self.table.setCellWidget(row, 3, button)
        row = self.rows[key]
        done, total = record.get("done", 0), record.get("total", 0)
        progress = f"{done / 1048576:.1f} MB"
        if total:
            progress += f" / {total / 1048576:.1f} MB"
        self.table.item(row, 0).setText(record["title"])
        self.table.item(row, 1).setText(progress)
        bar = self.table.cellWidget(row, 1)
        bar.setRange(0, 1000 if total or key not in self.browser._downloads else 0)
        bar.setValue(min(1000, int(done * 1000 / total)) if total else 1000 if record["status"] == "Geladen" else 0)
        bar.setFormat("%p%" if total else progress)
        bar.setToolTip(progress)
        self.table.item(row, 2).setText(tr(record["status"]))
        self.table.item(row, 2).setToolTip(tr(record["status"]))
        active = key in self.browser._downloads
        button = self.table.cellWidget(row, 3)
        button.setText(tr('Abbrechen') if active else tr('Wiederholen'))
        button.setEnabled(active or record["status"] != "Geladen")
