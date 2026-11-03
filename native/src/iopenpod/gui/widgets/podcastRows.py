"""Shared column geometry for the compact podcast header and virtual rows."""
from PyQt6.QtCore import QRect, Qt
from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import QFrame, QLabel

from iopenpod.gui.styles import FONT_FAMILY, paint_css


def columns(width, combined=False):
    right = width - 12
    result = {"status": (12, 32), "actions": (right - 140, 140),
              "duration": (right - 212, 64), "date": (right - 304, 88)}
    title_left = 52
    if combined:
        result["podcast"] = (52, min(170, max(110, width // 5)))
        title_left += result["podcast"][1] + 12
    result["title"] = (title_left, max(40, result["date"][0] - title_left - 12))
    return result


class EpisodeColumnHeader(QFrame):
    def __init__(self):
        super().__init__()
        self.combined = False
        self.setFixedHeight(34)
        self.setObjectName("episodeColumns")
        self.setStyleSheet(f"QFrame#episodeColumns {{ background: {paint_css('surface.default')}; border-bottom: 1px solid {paint_css('border.subtle')}; }} QLabel {{ color: {paint_css('text.secondary')}; border: none; background: transparent; }}")
        self.labels = {}
        for key, text in (("status", "STATUS"), ("podcast", "PODCAST"), ("title", "EPISODENTITEL"),
                          ("date", "DATUM"), ("duration", "LAUFZEIT"), ("actions", "DOWNLOAD / AKTIONEN")):
            label = QLabel(text, self)
            label.setFont(QFont(FONT_FAMILY, 7, QFont.Weight.DemiBold))
            label.setAlignment(Qt.AlignmentFlag.AlignVCenter)
            self.labels[key] = label

    def set_combined(self, combined):
        self.combined = combined
        self._layout_columns()

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self._layout_columns()

    def _layout_columns(self):
        geometry = columns(self.width(), self.combined)
        for key, label in self.labels.items():
            label.setVisible(key in geometry)
            if key in geometry:
                left, width = geometry[key]
                label.setGeometry(QRect(left, 0, width, 34))
