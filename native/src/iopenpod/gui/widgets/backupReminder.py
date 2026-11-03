"""Nonmodal backup nudge, checked only for a connected, identified device."""

import logging
from dataclasses import replace

from PyQt6.QtCore import QTimer
from PyQt6.QtWidgets import QLabel

from iopenpod.application.jobs import build_backup_device_context
from iopenpod.infrastructure.backup_reminders import reminder_due
from iopenpod.infrastructure.i18n import tr

log = logging.getLogger(__name__)


class BackupReminder(QLabel):
    def __init__(self, window):
        super().__init__(window)
        self.window = window
        self.device_id = ""
        self.setWordWrap(True)
        self.setContentsMargins(16, 6, 16, 6)
        self.setText(tr('Zeit für ein iPod-Backup? <a href="backup">Backups öffnen</a> · <a href="later">Später</a> · <a href="disable">Nicht mehr erinnern</a>'))
        self.linkActivated.connect(self.activate)
        self.hide()
        self.timer = QTimer(self)
        self.timer.setInterval(60_000)
        self.timer.timeout.connect(self.check)
        self.timer.start()
        QTimer.singleShot(5000, self.check)

    def check(self):
        window = self.window
        settings = window.settings_service.get_effective_settings()
        session = window.device_session_service.current_session()
        if (not session.device_path or not settings.backup_reminder_enabled
                or settings.backup_before_sync_mode != "off"):
            self.hide()
            return
        if window._is_sync_running():
            return
        context = build_backup_device_context(session.device_path, session.discovered_ipod)
        if not context.stable_identity:
            self.hide()
            return
        if context.device_id != self.device_id:
            self.hide()
            self.device_id = context.device_id
        try:
            if reminder_due(context.device_id):
                self.show()
        except Exception:
            # A reminder must never prevent browsing or writing a real backup.
            log.warning("Backup reminder state could not be read", exc_info=True)

    def activate(self, action):
        if action == "backup":
            self.window.showBackupBrowser()
        elif action == "disable":
            settings = replace(self.window.settings_service.get_global_settings())
            settings.backup_reminder_enabled = False
            self.window.settings_service.save_global_settings(settings)
            self.window.settingsPage.backup_reminder.value = False
        self.hide()
