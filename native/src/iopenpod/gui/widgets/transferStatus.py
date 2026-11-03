"""Compact, real sync-session progress without replacing the media browser."""
from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import QFrame, QHBoxLayout, QLabel, QProgressBar, QPushButton, QVBoxLayout

from iopenpod.gui.styles import Design, button_css, paint_css
from iopenpod.infrastructure.i18n import tr
from iopenpod.sync_progress_stages import friendly_stage_label


class TransferStatus(QFrame):
    def __init__(self, window):
        super().__init__()
        self.window = window
        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, Design.CONTROL_GAP, 0, 0)
        layout.setSpacing(6)
        self.heading = QLabel(tr("iPod-Übertragung"))
        self.detail = QLabel()
        self.detail.setTextFormat(Qt.TextFormat.PlainText)
        self.detail.setWordWrap(True)
        self.detail.setMaximumHeight(58)
        self.detail.setStyleSheet(f"color: {paint_css('text.secondary')};")
        self.bar = QProgressBar()
        self.bar.setFixedHeight(18)
        self.bar.setAlignment(Qt.AlignmentFlag.AlignCenter)
        for widget in (self.heading, self.detail, self.bar):
            layout.addWidget(widget)
        actions = QHBoxLayout()
        self.cancel = QPushButton(tr("Abbrechen"))
        self.cancel.setStyleSheet(button_css("secondary", "sm"))
        self.cancel.clicked.connect(window._onSyncReviewCancelled)
        actions.addWidget(self.cancel)
        actions.addStretch()
        layout.addLayout(actions)
        self.hide()

    def update_progress(self, stage, current=0, total=0, message="", *, fraction=None):
        self.heading.setText(tr(friendly_stage_label(stage)))
        self.detail.setText(message)
        self.detail.setToolTip(message)
        known = fraction is not None or total > 0
        self.bar.setRange(0, 1000 if known else 0)
        value = fraction if fraction is not None else current / total if total > 0 else 0
        self.bar.setValue(round(1000 * max(0, min(value, 1))))
        self.bar.setFormat("%p%")
        self.cancel.show()
        self.show()

    def finish(self, failed=False):
        self.heading.setText(tr("Übertragung fehlgeschlagen") if failed else tr("Übertragung abgeschlossen"))
        self.detail.clear()
        self.bar.setRange(0, 1)
        self.bar.setValue(0 if failed else 1)
        self.cancel.hide()
