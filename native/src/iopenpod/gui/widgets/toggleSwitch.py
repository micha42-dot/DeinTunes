"""Keyboard-accessible switch with an animated thumb and native checkbox state."""
from PyQt6.QtCore import QEasingCurve, QRectF, Qt, QVariantAnimation
from PyQt6.QtGui import QColor, QPainter, QPen
from PyQt6.QtWidgets import QCheckBox

from iopenpod.gui.styles import paint_css


class ToggleSwitch(QCheckBox):
    def __init__(self, title="", parent=None):
        super().__init__(parent)
        self.setAccessibleName(title)
        self.setFixedSize(46, 28)
        self.setCursor(Qt.CursorShape.PointingHandCursor)
        self.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
        self._position = 0.0
        self._animation = QVariantAnimation(self)
        self._animation.setDuration(150)
        self._animation.setEasingCurve(QEasingCurve.Type.InOutCubic)
        self._animation.valueChanged.connect(self._advance)
        self.toggled.connect(self._toggle)

    def hitButton(self, position):
        return self.rect().contains(position)

    def _toggle(self, checked):
        self._animation.stop()
        target = 1.0 if checked else 0.0
        if not self.isVisible():
            self._advance(target)
            return
        self._animation.setStartValue(self._position)
        self._animation.setEndValue(target)
        self._animation.start()

    def _advance(self, value):
        self._position = float(value)
        self.update()

    def showEvent(self, event):
        self._animation.stop()
        self._advance(1.0 if self.isChecked() else 0.0)
        super().showEvent(event)

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        if not self.isEnabled():
            painter.setOpacity(0.45)
        track = QRectF(2, 3, 42, 22)
        off = QColor(paint_css("control.secondary.pressed_fill"))
        on = QColor("#34c759")
        t = self._position
        color = QColor(*(round(a + (b - a) * t) for a, b in zip(off.getRgb()[:3], on.getRgb()[:3], strict=True)))
        painter.setPen(QPen(QColor(paint_css("border.default")), 0.6))
        painter.setBrush(color)
        painter.drawRoundedRect(track, 11, 11)
        x = 4 + 20 * t
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QColor(0, 0, 0, 30))
        painter.drawEllipse(QRectF(x, 6, 18, 18))
        painter.setBrush(QColor("#ffffff"))
        painter.drawEllipse(QRectF(x, 5, 18, 18))
        if self.hasFocus():
            painter.setBrush(Qt.BrushStyle.NoBrush)
            painter.setPen(QPen(QColor(paint_css("focus.border")), 1.5))
            painter.drawRoundedRect(QRectF(0.8, 1, 44.4, 26), 13, 13)
