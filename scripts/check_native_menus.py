"""Render real Windows menus without showing windows or opening user data."""
import os
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
(ROOT / "native/qa").mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(ROOT))
os.environ["PODSYNC_NATIVE_DATA_DIR"] = tempfile.mkdtemp(prefix="podsync-menu-qa-")
os.environ["QT_QPA_PLATFORM"] = "windows"
from deintunes_native import configure
configure()
from PyQt6.QtCore import Qt
from PyQt6.QtWidgets import QApplication, QWidget
from iopenpod.gui.styles import apply_theme_selection, app_stylesheet, build_palette, install_desktop_style
from iopenpod.gui.widgets.nativeMenu import NativeMenu

app = QApplication([])
install_desktop_style(app)
parent = QWidget()
# This inherited stylesheet caused the actual black PC podcast popup.
parent.setStyleSheet("background: transparent; border: none;")
for mode in ("light", "dark"):
    apply_theme_selection(mode, "podsync-light", "podsync-dark")
    app.setPalette(build_palette())
    app.setStyleSheet(app_stylesheet())
    menu = NativeMenu(parent)
    menu.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
    menu.addAction("Folgen laden")
    menu.addAction("Als gehört markieren")
    menu.addSeparator()
    menu.addAction("Download entfernen…")
    submenu = menu.addMenu("Weitere Aktionen")
    submenu.addAction("Details")
    menu.show()
    app.processEvents()
    picture = menu.grab().toImage()
    assert picture.pixelColor(10, 10).lightness() > 150
    assert menu.parentWidget() is None and submenu.parentWidget() is menu
    assert not menu.styleSheet() and not submenu.styleSheet()
    assert picture.save(str(ROOT / f"native/qa/native-windows-menu-{mode}.png"))
    menu.close()
print("Windows context menus render correctly in both application themes.")
