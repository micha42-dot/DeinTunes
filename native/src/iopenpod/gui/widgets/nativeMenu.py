"""Context menus use the platform style and palette, independent of app themes."""
import sys

from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import QApplication, QMenu, QStyleFactory


class NativeMenu(QMenu):
    def __init__(self, *args):
        # A widget's unscoped stylesheet also reaches its popup children.
        # Keep context popups outside that styled widget hierarchy. Native
        # submenus can retain their menu parent and normal Qt ownership.
        title = args[0] if args and isinstance(args[0], str) else ""
        owner = args[-1] if args and not isinstance(args[-1], str) else None
        super().__init__(title, owner if isinstance(owner, NativeMenu) else None)
        if owner is not None and not isinstance(owner, NativeMenu):
            owner.destroyed.connect(self.deleteLater)
        app = QApplication.instance()
        if not hasattr(app, "_podsync_menu_style"):
            names = {name.lower(): name for name in QStyleFactory.keys()}
            preferred = next((names[name] for name in ("windowsvista", "windows11", "windows") if name in names), "Fusion") if sys.platform == "win32" else "Fusion"
            # Windows' theme engine needs the Windows platform integration;
            # it paints black surfaces on Qt's headless offscreen platform.
            if app.platformName() == "offscreen":
                preferred = names.get("windows", "Fusion")
            app._podsync_menu_style = QStyleFactory.create(preferred)
        self.setStyle(app._podsync_menu_style)
        self.setPalette(app._podsync_menu_style.standardPalette())
        if sys.platform == "win32":
            self.setFont(QFont("Segoe UI", 9))

    def addMenu(self, *args):
        if len(args) == 1 and isinstance(args[0], str):
            menu = NativeMenu(args[0], self)
            super().addMenu(menu)
            return menu
        return super().addMenu(*args)
