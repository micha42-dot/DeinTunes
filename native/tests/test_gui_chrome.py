from iopenpod.application.context import create_app_context
from iopenpod.gui.app import MainWindow
from iopenpod.gui.widgets.libraryChrome import TableEmptyState
from iopenpod.infrastructure.i18n import tr
from PyQt6.QtCore import QSortFilterProxyModel, Qt
from PyQt6.QtGui import QStandardItem, QStandardItemModel
from PyQt6.QtWidgets import QTableView


def test_empty_hint_follows_real_proxy_results_and_keeps_rows(qtbot):
    table = QTableView()
    qtbot.addWidget(table)
    source = QStandardItemModel(table)
    source.setHorizontalHeaderLabels(["Title"])
    proxy = QSortFilterProxyModel(table)
    proxy.setSourceModel(source)
    table.setModel(proxy)
    hint = TableEmptyState(table, lambda: "No matches")
    table.resize(600, 400)
    table.show()
    assert hint.panel.isVisible()
    source.appendRow(QStandardItem("Existing title"))
    assert not hint.panel.isVisible()
    proxy.setFilterFixedString("not present")
    assert hint.panel.isVisible()
    assert source.rowCount() == 1
    proxy.setFilterFixedString("")
    assert not hint.panel.isVisible()
    assert hint.panel.testAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
    table.resize(160, 100)
    qtbot.wait(10)
    assert table.viewport().rect().contains(hint.panel.geometry())


def test_library_location_and_playlist_navigation_survive_refactored_shell(qtbot, tmp_path, monkeypatch):
    monkeypatch.setenv("PODSYNC_NATIVE_DATA_DIR", str(tmp_path))
    window = MainWindow(create_app_context())
    window._startup_restore.cancel()
    qtbot.addWidget(window)
    window.show()
    try:
        for category, label in (("Tracks", "Musik"), ("Audiobooks", "Hörbücher"), ("Movies", "Filme"),
                                ("Podcasts", "Podcasts"), ("Playlists", "Playlists")):
            window.sidebar.selectCategory(category, force_emit=True)
            assert window.locationBar.source.text() == tr("Auf diesem PC") + "  ›"
            assert window.locationBar.category.text() == tr(label)
        assert window.libraryPane.pages.currentIndex() == 2
        playlists = window.localMusicBrowser.local_playlists
        assert not playlists.search.isEnabled()
        assert playlists.new_button.isVisible()
        assert playlists.empty_state.panel.isVisible()
        window.libraryPane.playlist_back.click()
        assert window.mainContentStack.currentWidget() is window.localMusicBrowser
        assert window.locationBar.category.text() == tr("Musik")
        window._open_device_category("Podcasts")
        assert window.locationBar.source.text() == tr("Auf diesem PC") + "  ›"
        window.podsyncHeader.toggle_theme()
        assert window.locationBar.category.text() == tr("Musik")
    finally:
        window.close()
