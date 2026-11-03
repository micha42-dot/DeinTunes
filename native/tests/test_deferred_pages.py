"""Deferred tools must preserve navigation, theme changes and close guards."""
import pytest
from PyQt6.QtCore import Qt

from iopenpod.application.context import create_app_context
from iopenpod.gui.app import MainWindow


@pytest.fixture
def window(qtbot, monkeypatch, tmp_path):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path))
    window = MainWindow(create_app_context())
    window._startup_restore.cancel()
    qtbot.addWidget(window)
    window.show()
    yield window
    window.close()


def test_unopened_tools_stay_unloaded_during_theme_and_close(window):
    def assert_unloaded():
        assert window._syncReview is None
        assert window._backupBrowser is None
        assert window._selectiveSyncBrowser is None
        assert window._databaseStorageBrowser is None

    assert_unloaded()
    window.podsyncHeader.toggle_theme()
    window._on_artwork_appearance_changed()
    assert_unloaded()
    assert window.close()
    assert_unloaded()


def test_sync_review_is_created_once_at_its_stable_page_index(window):
    previous = window.centralStack.currentWidget()
    assert window._syncReview is None
    assert not window._is_sync_results_visible()
    page = window.syncReview
    assert window.syncReview is page
    assert window.centralStack.indexOf(page) == 1
    assert window.centralStack.currentWidget() is previous
    window.centralStack.setCurrentIndex(1)
    assert page.isVisible()
    assert window.close()


def test_deferred_tools_keep_page_indices_and_return_to_library(window, qtbot):
    window.podsyncHeader.toggle_theme()
    initial_count = window.centralStack.count()
    for index, name, back_button in (
        (3, "backupBrowser", "_back_btn"),
        (4, "selectiveSyncBrowser", "_back_btn"),
        (5, "databaseStorageBrowser", "back_button"),
    ):
        previous = window.centralStack.currentWidget()
        page = getattr(window, name)
        assert window.centralStack.currentWidget() is previous
        assert window.centralStack.indexOf(page) == index
        assert window.centralStack.count() == initial_count
        assert getattr(window, name) is page
        window.centralStack.setCurrentIndex(index)
        assert page.isVisible()
        qtbot.mouseClick(getattr(page, back_button), Qt.MouseButton.LeftButton)
        assert window.centralStack.currentIndex() == 0
    assert not window.device_manager.device_path


def test_opened_backup_still_blocks_close_during_active_operation(window, monkeypatch):
    from PyQt6.QtWidgets import QMessageBox

    backup = window.backupBrowser
    monkeypatch.setattr(backup, "prepare_for_app_close", lambda timeout: False)
    monkeypatch.setattr(QMessageBox, "information", lambda *args: None)
    assert not window.close()
    assert window.centralStack.currentWidget() is backup
    monkeypatch.setattr(backup, "prepare_for_app_close", lambda timeout: True)
    assert window.close()
