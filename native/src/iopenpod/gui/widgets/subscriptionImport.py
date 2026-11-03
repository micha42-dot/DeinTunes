"""Preview and import real subscriptions without serial network waits."""
import threading
from collections import deque

from PyQt6.QtCore import Qt, QThreadPool, pyqtSlot
from PyQt6.QtWidgets import QDialog, QDialogButtonBox, QHeaderView, QLabel, QProgressBar, QTableWidget, QTableWidgetItem, QVBoxLayout

from iopenpod.infrastructure.i18n import tr
from iopenpod.podcasts.subscription_import import feed_key, read_subscriptions

from .podcastJobs import PodcastJob


class SubscriptionImport(QDialog):
    MAX_FETCHES = 4

    def __init__(self, browser, path):
        super().__init__(browser)
        self.browser, self.path = browser, path
        self._busy = True
        self._cancel = threading.Event()
        self._references = []
        self._active = {}
        self._remaining = deque()
        self._pending = []
        self._added = 0
        self._errors = []
        self._pool = QThreadPool(self)
        self._pool.setMaxThreadCount(self.MAX_FETCHES)
        self.setWindowTitle(tr("Podcast-Abos importieren"))
        self.resize(820, 460)
        layout = QVBoxLayout(self)
        self.message = QLabel(tr("Abodatei wird gelesen…"))
        self.message.setWordWrap(True)
        layout.addWidget(self.message)
        self.table = QTableWidget(0, 3)
        self.table.setHorizontalHeaderLabels([tr("Podcast"), tr("Feed-Adresse"), tr("Status")])
        self.table.horizontalHeader().setSectionResizeMode(0, QHeaderView.ResizeMode.Interactive)
        self.table.setColumnWidth(0, 220)
        self.table.horizontalHeader().setSectionResizeMode(1, QHeaderView.ResizeMode.Stretch)
        self.table.setColumnWidth(2, 150)
        self.table.setEditTriggers(QTableWidget.EditTrigger.NoEditTriggers)
        layout.addWidget(self.table)
        self.progress = QProgressBar()
        self.progress.setRange(0, 0)
        layout.addWidget(self.progress)
        self.buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Cancel)
        self.import_button = self.buttons.addButton(tr("Ausgewählte Abos importieren"), QDialogButtonBox.ButtonRole.ActionRole)
        self.import_button.setEnabled(False)
        self.import_button.clicked.connect(self.start_import)
        self.buttons.rejected.connect(self.reject)
        layout.addWidget(self.buttons)
        self._submit(-1, read_subscriptions, path)

    def _submit(self, row, function, argument):
        worker = PodcastJob(row, function, argument)
        worker.signals.completed.connect(self._completed)
        self._active[row] = worker
        self._pool.start(worker)

    def _status(self, row, text):
        item = QTableWidgetItem(text)
        item.setToolTip(text)
        self.table.setItem(row, 2, item)

    def show_preview(self, references):
        self._busy = False
        self.progress.hide()
        if self._cancel.is_set():
            super().reject()
            return
        self._references = references
        existing = {feed_key(feed.feed_url) for feed in self.browser._store.get_feeds()}
        self.table.setUpdatesEnabled(False)
        self.table.setRowCount(len(references))
        count = 0
        try:
            for row, ref in enumerate(references):
                present = feed_key(ref.url) in existing
                item = QTableWidgetItem(ref.title or tr("Podcast"))
                item.setFlags(item.flags() | Qt.ItemFlag.ItemIsUserCheckable)
                item.setCheckState(Qt.CheckState.Unchecked if present else Qt.CheckState.Checked)
                if present:
                    item.setFlags(item.flags() & ~Qt.ItemFlag.ItemIsEnabled)
                else:
                    count += 1
                self.table.setItem(row, 0, item)
                self.table.setItem(row, 1, QTableWidgetItem(ref.url))
                self._status(row, tr("Bereits abonniert") if present else tr("Bereit"))
        finally:
            self.table.setUpdatesEnabled(True)
        self.message.setText(tr("{count} neue Feed-Adressen gefunden. Wähle die Abos aus, die du übernehmen möchtest. Bereits vorhandene Abos bleiben erhalten. Es werden keine Episoden heruntergeladen.", count=count)
                             if references else tr("Keine Podcast-Feed-Adressen gefunden. Falls iTunes Abos anzeigt, exportiere die Podcastliste als OPML oder die Mediathek als XML und wähle diese Datei."))
        self.import_button.setEnabled(count > 0)

    def start_import(self):
        if self._busy or self._cancel.is_set():
            return
        selected = [row for row in range(len(self._references))
                    if self.table.item(row, 0).checkState() == Qt.CheckState.Checked]
        if not selected:
            return
        self._busy = True
        for row in range(self.table.rowCount()):
            item = self.table.item(row, 0)
            item.setFlags(item.flags() & ~Qt.ItemFlag.ItemIsUserCheckable)
        self.import_button.setEnabled(False)
        self.progress.show()
        self.progress.setRange(0, len(selected))
        self.progress.setValue(0)
        self._remaining = deque(selected)
        for row in selected:
            self._status(row, tr("Wartet…"))
        self._pump()

    def _pump(self):
        from iopenpod.podcasts.feed_parser import fetch_feed

        while self._remaining and len(self._active) < self.MAX_FETCHES and not self._cancel.is_set():
            row = self._remaining.popleft()
            self._status(row, tr("Feed wird abgerufen…"))
            # Cover loading uses the normal asynchronous display cache; a slow
            # artwork server must not hold up subscription import.
            self._submit(row, fetch_feed, self._references[row].url)
        if not self._active:
            self._flush()
            self._busy = False
            self.browser._refresh_feed_list()
            self.message.setText(tr("{count} Abos importiert. {errors} Fehler.", count=self._added, errors=len(self._errors))
                                 + ("\n" + tr("Import abgebrochen.") if self._cancel.is_set() else "")
                                 + ("\n" + "\n".join(self._errors) if self._errors else ""))
            self.buttons.button(QDialogButtonBox.StandardButton.Cancel).setText(tr("Schließen"))
        elif not self._cancel.is_set():
            self.message.setText(tr("{done} von {total} Feeds verarbeitet · {active} Abrufe laufen.",
                                    done=self.progress.value(), total=self.progress.maximum(), active=len(self._active)))

    def _flush(self):
        if not self._pending:
            return
        pending, self._pending = self._pending, []
        try:
            added = self.browser._store.add_feeds([feed for _, feed in pending])
            self._added += len(added)
            for row, feed in pending:
                self._status(row, tr("Importiert") if feed.feed_url in added else tr("Bereits abonniert"))
                if feed.feed_url in added:
                    mark_refreshed = getattr(self.browser, "_mark_feed_refreshed", None)
                    if mark_refreshed:
                        mark_refreshed(feed.feed_url)
        except Exception as exc:
            for row, _ in pending:
                self._errors.append(f"{self._references[row].url}: {exc}")
                self._status(row, str(exc))
            self._cancel.set()
            try:
                self.browser._store.load()
            except Exception:
                self.browser.setEnabled(False)
        if self._cancel.is_set():
            self._discard_waiting()

    @pyqtSlot(int, object, object)
    def _completed(self, row, result, error):
        self._active.pop(row, None)
        if row == -1:
            if error is None:
                self.show_preview(result)
            else:
                self._busy = False
                self.progress.hide()
                self.message.setText(tr("Die Datei konnte nicht gelesen werden: {error}", error=error))
                if self._cancel.is_set():
                    super().reject()
            return
        if self._cancel.is_set():
            self._status(row, tr("Abgebrochen"))
        elif error is not None:
            self._errors.append(f"{self._references[row].url}: {error}")
            self._status(row, error)
        else:
            self._pending.append((row, result))
            self._status(row, tr("Wird gespeichert…"))
        self.progress.setValue(self.progress.value() + 1)
        if len(self._pending) >= self.MAX_FETCHES or not self._active:
            self._flush()
        self._pump()

    def _discard_waiting(self):
        while self._remaining:
            self._status(self._remaining.popleft(), tr("Abgebrochen"))

    def reject(self):
        if self._busy:
            self._flush()
            self._cancel.set()
            self._discard_waiting()
            self.message.setText(tr("Import wird nach den laufenden Abrufen beendet. Bereits importierte Abos bleiben erhalten."))
        else:
            super().reject()

    def closeEvent(self, event):
        if self._busy:
            self.reject()
            event.ignore()
        else:
            super().closeEvent(event)
