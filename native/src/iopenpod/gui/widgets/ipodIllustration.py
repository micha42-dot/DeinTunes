"""Neutral device illustration, independent of connection or storage state."""
from PyQt6.QtCore import QRectF, Qt
from PyQt6.QtGui import QColor, QFont, QPainter, QPen, QPixmap


def ipod_placeholder():
    pixmap = QPixmap(96, 136)
    pixmap.fill(Qt.GlobalColor.transparent)
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    painter.setPen(QPen(QColor("#BAC6D6"), 1))
    painter.setBrush(QColor("#E1E7EF"))
    painter.drawRoundedRect(QRectF(9, 3, 78, 128), 10, 10)
    painter.setPen(Qt.PenStyle.NoPen)
    painter.setBrush(QColor("#142033"))
    painter.drawRoundedRect(QRectF(16, 11, 64, 49), 3, 3)
    painter.setPen(QColor("#F1F5F9"))
    painter.setFont(QFont("Segoe UI", 8))
    painter.drawText(QRectF(16, 11, 64, 49), Qt.AlignmentFlag.AlignCenter, "iPod")
    painter.setPen(QPen(QColor("#BAC6D6"), 1))
    painter.setBrush(QColor("#C9D4E0"))
    painter.drawEllipse(QRectF(25, 75, 46, 46))
    painter.setBrush(QColor("#F8FAFC"))
    painter.drawEllipse(QRectF(40, 90, 16, 16))
    painter.end()
    return pixmap
