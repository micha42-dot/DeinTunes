"""Run pinned upstream regressions against our native source, in a private profile."""
from pathlib import Path
import os
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "native/src"))
os.environ["QT_QPA_PLATFORM"] = "offscreen"
os.environ["PODSYNC_NATIVE_DATA_DIR"] = tempfile.mkdtemp(prefix="podsync-upstream-tests-")

if __name__ == "__main__":
    import pytest
    from PyQt6.QtGui import QFont, QFontDatabase
    from PyQt6.QtWidgets import QApplication
    import iopenpod
    assert Path(iopenpod.__file__).resolve().is_relative_to(ROOT / "native/src")
    app = QApplication([])
    if sys.platform == "win32":
        for font in ("segoeui.ttf", "segoeuib.ttf"):
            QFontDatabase.addApplicationFont(str(Path(os.environ["WINDIR"]) / "Fonts" / font))
        app.setFont(QFont("Segoe UI", 10))
    raise SystemExit(pytest.main(["-q", "-p", "no:cacheprovider",
                                 str(ROOT / "native/tests/upstream"), *sys.argv[1:]]))
