import wave

from PyQt6.QtCore import QTimer, Qt
from PyQt6.QtWidgets import QApplication, QDialog, QLineEdit, QListWidget, QWidget

from iopenpod.application.local_index import IndexedPCLibrary, MediaIndex
from iopenpod.gui.widgets.localPlaylists import LocalPlaylists


def audio_file(path):
    with wave.open(str(path), "wb") as stream:
        stream.setnchannels(1)
        stream.setsampwidth(2)
        stream.setframerate(8000)
        stream.writeframes(b"\0\0" * 8000)
    return str(path)


def test_individual_files_are_indexed_without_scanning_siblings(tmp_path):
    chosen = audio_file(tmp_path / "chosen.wav")
    audio_file(tmp_path / "not-chosen.wav")
    index = MediaIndex(tmp_path / "index.sqlite3")
    try:
        library = IndexedPCLibrary([chosen], index)
        assert library.count_audio_files() == 1
        tracks = list(library.scan())
        assert [str(track.path) for track in tracks] == [chosen]
        index.snapshot([chosen], tracks)
        assert [str(track.path) for track in index.restore([chosen])] == [chosen]
        combined = IndexedPCLibrary([chosen, str(tmp_path)], index)
        assert len(list(combined.scan())) == 2
    finally:
        index.close()


def test_regular_playlist_editor_persists_name_and_order(qtbot, tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    library = QWidget()
    qtbot.addWidget(library)
    library.tracks, library.playlists = [], ()
    view = LocalPlaylists(library)
    paths = [audio_file(tmp_path / name) for name in ("first.wav", "second.wav")]
    playlist = view.store.save({"Title": "Before", "local_paths": paths})
    view.selected = playlist

    def edit_dialog():
        dialog = QApplication.activeModalWidget()
        assert isinstance(dialog, QDialog)
        dialog.findChild(QLineEdit).setText("After")
        tracks = dialog.findChild(QListWidget)
        tracks.addItem(tracks.takeItem(0))
        assert tracks.item(0).data(Qt.ItemDataRole.UserRole) == paths[1]
        dialog.accept()

    QTimer.singleShot(0, edit_dialog)
    view.edit()
    assert view.store.all()[0]["Title"] == "After"
    assert view.store.all()[0]["local_paths"] == paths[::-1]
    before = view.store.all()
    QTimer.singleShot(0, lambda: QApplication.activeModalWidget().reject())
    view.edit()
    assert view.store.all() == before
    view.shutdown()


def test_subscription_picker_accepts_itl(qtbot, tmp_path, monkeypatch):
    from iopenpod.application.context import create_app_context
    from iopenpod.gui.widgets.localPodcastBrowser import LocalPodcastBrowser
    from iopenpod.gui.widgets.subscriptionImport import SubscriptionImport
    from PyQt6.QtWidgets import QFileDialog
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path / "profile"))
    context = create_app_context()
    browser = LocalPodcastBrowser(context.settings, context.device_sessions, context.libraries)
    qtbot.addWidget(browser)
    path = str(tmp_path / "iTunes Library.itl")
    selected = []

    def pick(parent, title, directory, filters):
        assert "*.itl" in filters
        assert "All files (*)" in filters
        return path, ""

    monkeypatch.setattr(QFileDialog, "getOpenFileName", pick)
    monkeypatch.setattr(SubscriptionImport, "__init__", lambda self, owner, filename: (QDialog.__init__(self, owner), selected.append(filename)) and None)
    monkeypatch.setattr(SubscriptionImport, "exec", lambda self: 0)
    browser.import_subscriptions()
    assert selected == [path]


def test_transfer_progress_handles_large_byte_counts_and_partial_files(qtbot):
    from types import SimpleNamespace
    from iopenpod.gui.widgets.transferStatus import TransferStatus
    cancelled = []
    status = TransferStatus(SimpleNamespace(_onSyncReviewCancelled=lambda: cancelled.append(True)))
    qtbot.addWidget(status)
    status.update_progress("add", 3 * 1024**3, 6 * 1024**3, "Track.wav")
    assert status.bar.value() == 500
    status.update_progress("add", 0, 1, "Large file.wav", fraction=0.75)
    assert status.bar.value() == 750
    assert status.detail.text() == "Large file.wav"
    status.cancel.click()
    assert cancelled == [True]
    status.finish()
    assert status.cancel.isHidden()
