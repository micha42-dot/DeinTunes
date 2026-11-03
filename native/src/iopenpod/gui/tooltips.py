"""Readable platform-like tooltips, isolated from ancestor stylesheets."""
from PyQt6.QtCore import QEvent, QObject, Qt
from PyQt6.QtGui import QColor, QFont, QPalette
from PyQt6.QtWidgets import QToolTip, QWidget


class TooltipAppearance(QObject):
    def eventFilter(self, watched, event):
        if event.type() in (QEvent.Type.Polish, QEvent.Type.Show) and isinstance(watched, QWidget):
            if watched.metaObject().className() == "QTipLabel":
                watched.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground, False)
                watched.setStyleSheet(
                    "QLabel { background-color: #ffffe1; color: #202020; "
                    "border: 1px solid #767676; border-radius: 2px; padding: 4px 6px; "
                    "font-family: 'Segoe UI'; font-size: 9pt; }"
                )
        return False


def install_tooltips(app):
    if hasattr(app, "_deintunes_tooltips"):
        return
    palette = QPalette()
    for group in (QPalette.ColorGroup.Active, QPalette.ColorGroup.Inactive, QPalette.ColorGroup.Disabled):
        palette.setColor(group, QPalette.ColorRole.ToolTipBase, QColor("#ffffe1"))
        palette.setColor(group, QPalette.ColorRole.ToolTipText, QColor("#202020"))
    QToolTip.setPalette(palette)
    QToolTip.setFont(QFont("Segoe UI", 9))
    app._deintunes_tooltips = TooltipAppearance(app)
    app.installEventFilter(app._deintunes_tooltips)
