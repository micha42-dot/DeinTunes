"""Background podcast jobs independent of the device-sync cancellation token."""
from PyQt6.QtCore import QObject, QRunnable, pyqtSignal


class _PodcastSignals(QObject):
    completed = pyqtSignal(int, object, object)


class PodcastJob(QRunnable):
    def __init__(self, key, function, argument):
        super().__init__()
        self.key, self.function, self.argument = key, function, argument
        self.signals = _PodcastSignals()

    def run(self):
        result, error = None, None
        try:
            result = self.function(self.argument)
        except Exception as exc:
            error = str(exc)
        self.signals.completed.emit(self.key, result, error)
