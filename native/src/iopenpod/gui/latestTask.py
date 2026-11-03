"""Bounded background work: one running task and only the newest pending request."""
from threading import Event

from PyQt6.QtCore import QObject, QRunnable, Qt, QThreadPool, pyqtSignal, pyqtSlot


class _Signals(QObject):
    finished = pyqtSignal(int, object, str)


class _Work(QRunnable):
    def __init__(self, revision, operation):
        super().__init__()
        self.revision, self.operation = revision, operation
        self.cancelled = Event()
        self.signals = _Signals()

    def run(self):
        try:
            result = self.operation(self.cancelled.is_set)
            self.signals.finished.emit(self.revision, result, "")
        except Exception as exc:
            self.signals.finished.emit(self.revision, None, str(exc) or type(exc).__name__)


class LatestTask(QObject):
    ready = pyqtSignal(object)
    failed = pyqtSignal(str)

    def __init__(self, parent):
        super().__init__(parent)
        self.revision = 0
        self.worker = None
        self.pending = None
        self.closed = False

    def submit(self, operation):
        if self.closed:
            return
        self.revision += 1
        self.pending = (self.revision, operation)
        if self.worker is not None:
            self.worker.cancelled.set()
        else:
            self._start()

    def cancel(self):
        self.revision += 1
        self.pending = None
        if self.worker is not None:
            self.worker.cancelled.set()

    def close(self):
        self.closed = True
        self.cancel()

    def _start(self):
        revision, operation = self.pending
        self.pending = None
        self.worker = _Work(revision, operation)
        self.worker.signals.finished.connect(self._finished, Qt.ConnectionType.QueuedConnection)
        QThreadPool.globalInstance().start(self.worker)

    @pyqtSlot(int, object, str)
    def _finished(self, revision, result, error):
        self.worker = None
        if not self.closed and revision == self.revision:
            if error:
                self.failed.emit(error)
            else:
                self.ready.emit(result)
        if self.pending is not None and not self.closed:
            self._start()
