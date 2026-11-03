"""Measure real Qt startup, navigation and theme changes in an isolated profile.

Usage: python scripts/profile_native_ui.py TAG [offscreen|windows] [--trace]
DEINTUNES_PROFILE_SOURCE can select an extracted previous release for comparison.
"""
import cProfile
import io
import json
import logging
import os
import pstats
import sys
import tempfile
import time
from pathlib import Path

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, os.environ.get('DEINTUNES_PROFILE_SOURCE', str(root / 'native/src')))
tag = sys.argv[1] if len(sys.argv) > 1 else 'current'
platform = sys.argv[2] if len(sys.argv) > 2 else 'offscreen'
trace = '--trace' in sys.argv
os.environ['QT_QPA_PLATFORM'] = platform

def stats(profiler, name):
    output = io.StringIO()
    pstats.Stats(profiler, stream=output).sort_stats('cumulative').print_stats(65)
    (root / f'native/qa/perf-{tag}-{name}.txt').write_text(output.getvalue(), encoding='utf-8')

with tempfile.TemporaryDirectory(prefix='deintunes-performance-') as profile:
    os.environ['PODSYNC_NATIVE_DATA_DIR'] = profile
    # Equal bytecode conditions for extracted release and development sources.
    sys.pycache_prefix = str(Path(profile) / 'bytecode')
    sys.dont_write_bytecode = True
    from iopenpod.application.bootstrap import create_qt_application
    from PyQt6 import sip
    from PyQt6.QtCore import QCoreApplication, QEvent, Qt
    from PyQt6.QtWidgets import QWidget
    profiler = cProfile.Profile()
    if trace:
        profiler.enable()
    start = time.perf_counter()
    app, window = create_qt_application()
    window._startup_restore.cancel()
    if platform == 'windows':
        window.setAttribute(Qt.WidgetAttribute.WA_DontShowOnScreen)
    window.resize(1440, 900)
    window.show()
    app.processEvents()
    startup = (time.perf_counter() - start) * 1000
    if trace:
        profiler.disable()
        stats(profiler, 'startup')
    def drain():
        app.processEvents()
        QCoreApplication.sendPostedEvents(None, QEvent.Type.DeferredDelete)
        app.processEvents()
    def switch():
        window.podsyncHeader.toggle_theme()
        drain()
    samples = []
    for _ in range(6):
        start = time.perf_counter()
        switch()
        samples.append(round((time.perf_counter() - start) * 1000, 1))
    navigation = []
    for category in ('Podcasts', 'Tracks', 'Playlists', 'Tracks', 'Podcasts', 'Tracks'):
        start = time.perf_counter()
        window.sidebar.selectCategory(category)
        drain()
        navigation.append((category, round((time.perf_counter() - start) * 1000, 1)))
    profiler = cProfile.Profile()
    profiler.runcall(switch)
    stats(profiler, 'theme')
    result = {'platform': platform, 'startup_profiled': trace, 'startup_ms': round(startup, 1),
              'switch_ms': samples, 'navigation_ms': navigation, 'widgets': len(window.findChildren(QWidget))}
    (root / f'native/qa/perf-{tag}.json').write_text(json.dumps(result, indent=2), encoding='utf-8')
    print(json.dumps(result), flush=True)
    assert window.close()
    sip.delete(window)
    sip.delete(app)
    logging.shutdown()
