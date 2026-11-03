import threading
import time
import wave

from iopenpod.gui.latestTask import LatestTask
from iopenpod.gui.widgets.localPlaylists import LocalPlaylists, PlaylistTableModel
from PyQt6.QtCore import QTimer
from PyQt6.QtTest import QTest
from PyQt6.QtWidgets import QApplication, QWidget


def until(app, condition):
    deadline = time.monotonic() + 5
    while not condition() and time.monotonic() < deadline:
        QTest.qWait(10)
    assert condition()


def test_only_latest_result_is_published_while_gui_keeps_processing():
    app = QApplication.instance() or QApplication([])
    owner = QWidget()
    task = LatestTask(owner)
    started, release = threading.Event(), threading.Event()
    results, ticks = [], []
    timer = QTimer(owner)
    timer.setInterval(10)
    timer.timeout.connect(lambda: ticks.append(1))
    timer.start()
    task.ready.connect(results.append)

    def first(cancelled):
        started.set()
        release.wait(2)
        return "obsolete"

    task.submit(first)
    until(app, started.is_set)
    task.submit(lambda cancelled: "also obsolete")
    task.submit(lambda cancelled: "latest")
    until(app, lambda: len(ticks) >= 4)
    release.set()
    until(app, lambda: results == ["latest"])
    task.close()
    owner.close()


def test_cancelling_discards_result_without_touching_destroyed_view():
    app = QApplication.instance() or QApplication([])
    owner = QWidget()
    task = LatestTask(owner)
    release = threading.Event()
    results = []
    task.ready.connect(results.append)
    task.submit(lambda cancelled: (release.wait(1), "unused"))
    task.close()
    release.set()
    until(app, lambda: task.worker is None)
    assert results == []
    owner.close()


def test_manual_playlist_reads_real_file_outside_music_roots_and_removes_membership_only(tmp_path, monkeypatch):
    app = QApplication.instance() or QApplication([])
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    library = QWidget()
    library.tracks, library.playlists = [], ()
    view = LocalPlaylists(library)
    audio = tmp_path / "Title.wav"
    with wave.open(str(audio), "wb") as stream:
        stream.setnchannels(1)
        stream.setsampwidth(2)
        stream.setframerate(44100)
        stream.writeframes(b"\0\0" * 44100)
    playlist = view.store.save({"Title": "My playlist", "local_paths": []})
    view.add_paths(playlist, [str(audio)])
    until(app, lambda: view.model.rowCount() == 1)
    assert view.model.rows[0]["length"] == 1000
    assert str(audio) == str(view.model.rows[0]["_path"])
    view.results.selectRow(0)
    monkeypatch.setattr("iopenpod.gui.widgets.mediaActions.confirm_delete", lambda *args: True)
    view.remove_tracks()
    until(app, lambda: view._evaluation.worker is None)
    assert view.store.all()[0]["local_paths"] == []
    assert audio.is_file()
    view.shutdown()
    library.close()


def test_large_playlist_uses_virtual_table_model():
    app = QApplication.instance() or QApplication([])
    owner = QWidget()
    model = PlaylistTableModel(owner)
    rows = [{"Title": f"Title {i}", "length": i * 1000, "_path": f"{i}.mp3"} for i in range(50000)]
    model.replace(rows)
    assert model.rowCount() == 50000
    assert model.data(model.index(49999, 0)) == "Title 49999"
    assert len(owner.findChildren(QWidget)) == 0
    assert model.mimeData([model.index(2, 0), model.index(2, 1)]).urls()[0].toLocalFile().endswith("2.mp3")
    owner.close()
    app.processEvents()


def test_imported_m3u_can_be_edited_after_confirmation(tmp_path, monkeypatch):
    from iopenpod.sync.sync_playlist_files import SyncPlaylistFile
    app = QApplication.instance() or QApplication([])
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    audio = tmp_path / "Track.wav"
    with wave.open(str(audio), "wb") as stream:
        stream.setnchannels(1)
        stream.setsampwidth(2)
        stream.setframerate(44100)
        stream.writeframes(b"\0\0" * 44100)
    path = tmp_path / "Songs.m3u8"
    path.write_text("#EXTM3U\n#Keep me\n", encoding="utf-8")
    library = QWidget()
    library.tracks = []
    library.playlists = (SyncPlaylistFile(str(path), 123, "Songs", (), (), 0, 0),)
    view = LocalPlaylists(library)
    view.refresh()
    view.add_paths(view.selected, [str(audio)])
    until(app, lambda: view.model.rowCount() == 1)
    view.results.selectRow(0)
    monkeypatch.setattr("iopenpod.gui.widgets.mediaActions.confirm_delete", lambda *args: False)
    before = path.read_bytes()
    view.remove_tracks()
    assert path.read_bytes() == before
    monkeypatch.setattr("iopenpod.gui.widgets.mediaActions.confirm_delete", lambda *args: True)
    view.remove_tracks()
    until(app, lambda: view._evaluation.worker is None)
    assert view.model.rowCount() == 0
    assert path.read_text() == "#EXTM3U\n#Keep me\n"
    assert audio.is_file()
    assert view.store.all() == []
    view.shutdown()
    library.close()
