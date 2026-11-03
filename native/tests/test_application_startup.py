"""Exercise the normal entry point with existing and legacy settings profiles."""
import json
import os
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]


@pytest.mark.parametrize("stored_language", [None, "de", "en"])
def test_normal_entry_point_loads_persisted_language(tmp_path, stored_language):
    settings_dir = tmp_path / "settings"
    settings_dir.mkdir()
    settings = {} if stored_language is None else {"ui_language": stored_language}
    (settings_dir / "settings.json").write_text(json.dumps(settings), encoding="utf-8")
    # Use a separate interpreter because bootstrap owns QApplication's lifetime.
    # Only schedule the closing of our own test window; keep the real entry
    # point, settings persistence, GUI initialization and event loop intact.
    code = '''
import os
from PyQt6 import sip
from PyQt6.QtCore import QTimer
from PyQt6.QtWidgets import QApplication
from deintunes_native import main
original_exec = QApplication.exec
entered = []
windows = []

def timed_exec(self):
    from iopenpod.gui.app import MainWindow
    from iopenpod.infrastructure.i18n import language, tr
    from iopenpod.application.context import create_app_context
    expected = os.environ["EXPECTED_LANGUAGE"]
    assert language() == expected
    assert tr("Musik") == ("Music" if expected == "en" else "Musik")
    assert create_app_context().settings.get_global_snapshot().ui_language == expected
    window = next(w for w in self.topLevelWidgets() if isinstance(w, MainWindow))
    assert window.isVisible()
    assert not window.device_manager.device_path
    window._startup_restore.cancel()
    windows.append(window)
    entered.append(True)
    QTimer.singleShot(100, window.close)
    QTimer.singleShot(8000, lambda: self.exit(2))
    status = original_exec()
    assert status == 0
    return status

QApplication.exec = timed_exec
main()
assert entered == [True]
app = QApplication.instance()
for window in windows:
    sip.delete(window)
sip.delete(app)
print("NORMAL_STARTUP_OK")
'''
    env = dict(os.environ, PODSYNC_NATIVE_DATA_DIR=str(tmp_path),
               EXPECTED_LANGUAGE=stored_language or "de", QT_QPA_PLATFORM="offscreen",
               PYTHONDONTWRITEBYTECODE="1")
    result = subprocess.run([sys.executable, "-c", code], cwd=ROOT, env=env,
                            capture_output=True, text=True, timeout=40, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    assert "NORMAL_STARTUP_OK" in result.stdout
