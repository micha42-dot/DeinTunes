"""Keep secondary-button double clicks from activating media item views."""
from PyQt6.QtCore import QEvent, QObject, Qt


class LeftButtonActivationFilter(QObject):
    def eventFilter(self, watched, event):
        return event.type() == QEvent.Type.MouseButtonDblClick and event.button() != Qt.MouseButton.LeftButton
