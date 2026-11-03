"""One presentation for application messages and dialog action rows."""
from PyQt6.QtCore import QEvent, QObject
from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import QApplication, QDialog, QDialogButtonBox, QMessageBox

from iopenpod.gui.styles import FONT_FAMILY, Design, Metrics, button_css
from iopenpod.infrastructure.i18n import install_qt_language


class _PopupPresentation(QObject):
    def eventFilter(self, watched, event):
        if event.type() != QEvent.Type.Show or not isinstance(watched, QDialog):
            return False
        if isinstance(watched, QMessageBox):
            watched.setObjectName("podsyncMessage")
            watched.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD))
            watched.setStyleSheet("")
            watched.layout().setContentsMargins(20, 20, 20, 20)
            watched.layout().setSpacing(12)
        for box in watched.findChildren(QDialogButtonBox):
            box.layout().setSpacing(8)
            for button in box.buttons():
                button.setStyleSheet(button_css("secondary", "md"))
                button.setFixedHeight(Design.CONTROL_HEIGHT_MD)
                button.setMinimumWidth(80)
        # Button roles, default/escape actions and dialog results are unchanged.
        return False


def install_popup_presentation():
    app = QApplication.instance()
    install_qt_language(app)
    if not hasattr(app, "_podsync_popup_presentation"):
        app._podsync_popup_presentation = _PopupPresentation(app)
        app.installEventFilter(app._podsync_popup_presentation)
