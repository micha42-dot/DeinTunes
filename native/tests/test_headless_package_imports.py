"""Pure playlist calculations must not require GUI or photo dependencies."""

import os
import subprocess
import sys
from pathlib import Path


def test_playlist_calculations_work_without_site_packages():
    source = Path(__file__).resolve().parents[1] / "src"
    code = f"""
import sys
sys.path.insert(0, {str(source)!r})
import iopenpod.application as application
import iopenpod.sync as sync
assert 'SyncEngine' in dir(sync)
assert 'QuickWriteController' in dir(application)
assert not hasattr(application, 'missing_export')
assert not hasattr(sync, 'missing_export')
from iopenpod.application import AppError
from iopenpod.sync import SyncAction, spl_update
from iopenpod.application.local_playlists import evaluate
from iopenpod.itunesdb_writer.mhod_spl_writer import SmartPlaylistPrefs, SmartPlaylistRules
rows = [{{'track_id': n + 1, 'length': 1000, '_path': f'track-{{n}}.mp3'}} for n in range(60)]
prefs = SmartPlaylistPrefs(check_rules=False, check_limits=True, limit_type=1, limit_sort=3, limit_value=1)
assert spl_update(prefs, SmartPlaylistRules(), rows) == list(range(1, 61))
playlist = {{'playlist_id': 42, 'local_order': 'longest', 'smart_playlist_data': {{'check_rules': False}}, 'smart_playlist_rules': {{'rules': []}}}}
assert len(evaluate(playlist, rows, refresh=True)) == 60
assert not any(name.split('.')[0] in {{'PyQt6', 'PIL', 'mutagen'}} for name in sys.modules)
"""
    result = subprocess.run([sys.executable, "-I", "-S", "-c", code], capture_output=True, text=True, env=dict(os.environ), timeout=30)
    assert result.returncode == 0, result.stderr


def test_existing_public_controller_and_engine_exports_are_preserved():
    from iopenpod.application import AppContext, QuickWriteController
    from iopenpod.application.context import AppContext as Context
    from iopenpod.application.controllers import QuickWriteController as Controller
    from iopenpod.sync import SyncEngine
    from iopenpod.sync.core import SyncEngine as Engine

    assert AppContext is Context
    assert QuickWriteController is Controller
    assert SyncEngine is Engine


def test_existing_wildcard_imports_still_expose_the_public_api():
    namespace = {}
    exec("from iopenpod.application import *\nfrom iopenpod.sync import *", namespace)
    assert {"create_app_context", "SyncEngine", "spl_update", "PhotoDB", "BackupCreateWorker", "SettingsSnapshot"} <= namespace.keys()
