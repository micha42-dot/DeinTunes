"""The real runtime check must exit cleanly after success and assertion failures."""
import json
import os
import subprocess
import sys
from pathlib import Path

import pytest


@pytest.mark.parametrize("fail", [False, True])
def test_bundle_check_cleans_up_qt_on_all_exits(tmp_path, fail):
    report = tmp_path / "bundle.json"
    source = Path(__file__).resolve().parents[1] / "src"
    code = '''
import sys
from pathlib import Path
from unittest.mock import patch
from iopenpod.application.bundle_check import check_bundle
if sys.argv[2] == "fail":
    with patch("iopenpod.itunesdb_writer.hashab.compute_hashab", side_effect=RuntimeError("deliberate check failure")):
        status = check_bundle(Path(sys.argv[1]))
else:
    status = check_bundle(Path(sys.argv[1]))
sys.exit(status)
'''
    run = subprocess.run([sys.executable, "-c", code, str(report), "fail" if fail else "pass"],
                         env=dict(os.environ, PYTHONPATH=str(source)), capture_output=True, text=True,
                         encoding="utf-8", errors="replace", timeout=120)
    assert run.returncode == (1 if fail else 0), run.stdout + run.stderr
    result = json.loads(report.read_text(encoding="utf-8"))
    assert result["ok"] is not fail
    if fail:
        assert "deliberate check failure" in result["error"]
    else:
        assert "playlist sidebar and background evaluation" in result["checks"]
