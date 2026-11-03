"""Inspect the actual Windows style in hidden windows and an isolated profile."""
import os
from pathlib import Path
import sys
import tempfile
import time
import json

ROOT = Path(__file__).resolve().parent.parent
(ROOT / "native/qa").mkdir(parents=True, exist_ok=True)
sys.path.insert(0, str(ROOT))
os.environ["QT_QPA_PLATFORM"] = "windows"
profile = tempfile.TemporaryDirectory(prefix="podsync-windows-controls-")
os.environ["PODSYNC_NATIVE_DATA_DIR"] = profile.name
from deintunes_native import configure
configure()
from PyQt6.QtCore import Qt
from PyQt6.QtGui import QFont
from PyQt6.QtWidgets import QApplication
from iopenpod.application.context import create_app_context
from iopenpod.gui.app import MainWindow
from iopenpod.gui.styles import apply_theme_selection, app_stylesheet, build_palette, install_desktop_style

app = QApplication([])
app.setFont(QFont("Segoe UI", 10))
context = create_app_context()
context.settings.get_effective_snapshot()
apply_theme_selection("light", "podsync-light", "podsync-dark")
install_desktop_style(app)
app.setPalette(build_palette())
app.setStyleSheet(app_stylesheet())
start = time.perf_counter()
window = MainWindow(context=context)
window._startup_restore.cancel()
window.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
window.resize(1440, 900)
window.show()
app.processEvents()
startup = time.perf_counter() - start
samples = []
for mode in ("light", "dark"):
    if mode == "dark":
        start = time.perf_counter()
        window.podsyncHeader.toggle_theme()
        app.processEvents()
        samples.append((time.perf_counter() - start) * 1000)
    assert window.grab().save(str(ROOT / f"native/qa/windows-controls-{mode}.png"))
for _ in range(3):
    start = time.perf_counter()
    window.podsyncHeader.toggle_theme()
    app.processEvents()
    samples.append((time.perf_counter() - start) * 1000)
result = {"startup_ms": round(startup * 1000, 1), "switch_ms": [round(value, 1) for value in samples], "platform": app.platformName()}
(ROOT / "native/qa/windows-controls-profile.json").write_text(json.dumps(result, indent=2))
print(json.dumps(result))
window.close()
app.processEvents()
from PyQt6 import sip
sip.delete(window)
sip.delete(app)
profile.cleanup()
