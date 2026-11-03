"""iTunes-style local playlist navigation, with background rule evaluation."""

import copy
from dataclasses import replace
from pathlib import Path

from PyQt6.QtCore import QAbstractTableModel, QMimeData, QSize, QSortFilterProxyModel, Qt, QTimer, QUrl, pyqtSignal
from PyQt6.QtGui import QFont, QKeySequence, QShortcut
from PyQt6.QtWidgets import QAbstractItemView, QDialog, QHBoxLayout, QHeaderView, QInputDialog, QLabel, QLineEdit, QListWidget, QListWidgetItem, QMessageBox, QPushButton, QTableView, QVBoxLayout, QWidget

from iopenpod.application.local_playlists import LocalPlaylistStore, evaluate, library_rows, preset, transfer_payloads
from iopenpod.gui.latestTask import LatestTask
from iopenpod.gui.styles import FONT_FAMILY, Design, Metrics, button_css, paint_css, sidebar_item_view_css, table_css
from iopenpod.infrastructure.i18n import tr
from iopenpod.podcasts.local_store import LocalSubscriptionStore

from .browserChrome import style_browser_toolbar
from .libraryChrome import TableEmptyState, style_library_status
from .mouseActivation import LeftButtonActivationFilter
from .nativeMenu import NativeMenu
from .playlistEditor import SmartPlaylistEditor


def editable_membership(data):
    return bool(data and "smart_playlist_rules" not in data and (
        not data.get("source_path") or Path(data["source_path"]).suffix.lower() in {".m3u", ".m3u8"}))


def _load_rows(source, cancelled):
    tracks, root, playlists = source
    store = LocalSubscriptionStore(root=Path(root)) if root else None
    if store is not None:
        store.load()
    paths = [path for item in playlists for path in item.get("local_paths", [])]
    return library_rows(tracks, store, extra_paths=paths, is_cancelled=cancelled)


def _summary(rows):
    minutes = sum(row.get("length", 0) for row in rows) / 60000
    size = sum(row.get("size", 0) for row in rows) / 1048576
    return tr("{count} Titel · {minutes:.0f} Minuten · {size:.1f} MB", count=len(rows), minutes=minutes, size=size)


class PlaylistTableModel(QAbstractTableModel):
    columns = (("Titel", "Title"), ("Interpret", "Artist"), ("Album / Podcast", "Album"), ("Dauer", "length"))

    def __init__(self, parent):
        super().__init__(parent)
        self.rows = []

    def rowCount(self, parent=None):
        return 0 if parent is not None and parent.isValid() else len(self.rows)

    def columnCount(self, parent=None):
        return 0 if parent is not None and parent.isValid() else len(self.columns)

    def data(self, index, role=Qt.ItemDataRole.DisplayRole):
        if not index.isValid():
            return None
        row = self.rows[index.row()]
        value = row.get(self.columns[index.column()][1], "")
        if role == Qt.ItemDataRole.UserRole:
            return value
        if role == Qt.ItemDataRole.ToolTipRole:
            return row.get("_path", "")
        if role == Qt.ItemDataRole.DisplayRole:
            if index.column() == 3:
                seconds = int(value or 0) // 1000
                return f"{seconds // 60}:{seconds % 60:02d}"
            return value
        return None

    def headerData(self, section, orientation, role=Qt.ItemDataRole.DisplayRole):
        if role == Qt.ItemDataRole.DisplayRole:
            return tr(self.columns[section][0]) if orientation == Qt.Orientation.Horizontal else section + 1
        return None

    def replace(self, rows):
        self.beginResetModel()
        self.rows = rows
        self.endResetModel()

    def flags(self, index):
        return super().flags(index) | Qt.ItemFlag.ItemIsDragEnabled

    def mimeTypes(self):
        return ["text/uri-list"]

    def mimeData(self, indexes):
        data = QMimeData()
        data.setUrls([QUrl.fromLocalFile(str(self.rows[i]["_path"])) for i in sorted({index.row() for index in indexes})])
        return data

    def supportedDragActions(self):
        return Qt.DropAction.CopyAction


class _PlaylistList(QListWidget):
    files_dropped = pyqtSignal(object, object)

    def __init__(self, parent):
        super().__init__(parent)
        self.setAcceptDrops(True)
        self.setDragDropMode(QAbstractItemView.DragDropMode.DropOnly)
        self.setDefaultDropAction(Qt.DropAction.CopyAction)
        self.setUniformItemSizes(True)

    def _target(self, event):
        item = self.itemAt(event.position().toPoint())
        data = item.data(Qt.ItemDataRole.UserRole) if item else None
        return data if editable_membership(data) else None

    def dragEnterEvent(self, event):
        if event.mimeData().hasUrls() and all(url.isLocalFile() for url in event.mimeData().urls()):
            event.acceptProposedAction()
        else:
            event.ignore()

    def dragMoveEvent(self, event):
        if self._target(event) and event.mimeData().hasUrls():
            event.setDropAction(Qt.DropAction.CopyAction)
            event.accept()
            self.setCurrentItem(self.itemAt(event.position().toPoint()))
        else:
            event.ignore()

    def dropEvent(self, event):
        target = self._target(event)
        urls = event.mimeData().urls()
        if target and urls and all(url.isLocalFile() for url in urls):
            self.files_dropped.emit(target, [url.toLocalFile() for url in urls])
            event.setDropAction(Qt.DropAction.CopyAction)
            event.accept()
        else:
            event.ignore()


class LocalPlaylists(QWidget):
    transfer_requested = pyqtSignal(object)

    def __init__(self, library):
        super().__init__(library)
        self.library = library
        self.store = LocalPlaylistStore()
        self.matches, self.selected = [], None
        self._evaluation = LatestTask(self)
        self._evaluation.ready.connect(self._show_result)
        self._evaluation.failed.connect(self._show_error)
        self._transfer = LatestTask(self)
        self._transfer.ready.connect(self._transfer_ready)
        self._transfer.failed.connect(self._show_error)
        self._busy_transfer = False
        self._last_source_stamp = None
        self.navigation = QWidget()
        navigation = QVBoxLayout(self.navigation)
        navigation.setContentsMargins(0, 0, 0, 0)
        navigation.setSpacing(Design.CONTROL_GAP)
        self.list = _PlaylistList(self.navigation)
        self.list.setStyleSheet(sidebar_item_view_css(background="transparent", outer_margin=0))
        self.list.setFont(QFont(FONT_FAMILY, Metrics.FONT_SIDEBAR))
        self.list.setIconSize(QSize(Design.SIDEBAR_ICON_SIZE, Design.SIDEBAR_ICON_SIZE))
        self.list.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.list.customContextMenuRequested.connect(self.show_context_menu)
        self.list.files_dropped.connect(self.add_paths)
        navigation.addWidget(self.list, 1)
        self.new_button = QPushButton(tr('Neue Playlist…'))
        self.new_button.setStyleSheet(button_css("secondary", "md"))
        self.new_button.setFixedHeight(32)
        self.new_menu = NativeMenu(self)
        self.populate_new_menu(self.new_menu)
        self.new_button.setMenu(self.new_menu)
        self.delete_shortcut = QShortcut(QKeySequence(Qt.Key.Key_Delete), self.list)
        self.delete_shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.delete_shortcut.activated.connect(self.remove)
        root = QVBoxLayout(self)
        root.setContentsMargins(0, 0, 0, 0)
        root.setSpacing(0)
        self.header = QWidget()
        heading = QHBoxLayout(self.header)
        style_browser_toolbar(self.header, heading)
        self.title = QLabel(tr('Playlists'))
        self.title.setFont(QFont(FONT_FAMILY, Metrics.FONT_BROWSER_TITLE, QFont.Weight.DemiBold))
        heading.addWidget(self.title, 1)
        self.edit_button = QPushButton(tr('Regeln bearbeiten…'))
        self.edit_button.setStyleSheet(button_css("secondary", "md"))
        self.edit_button.setFixedHeight(32)
        self.edit_button.clicked.connect(self.edit)
        self.edit_button.hide()
        heading.addWidget(self.edit_button)
        heading.addWidget(self.new_button)
        root.addWidget(self.header)
        self.search = QLineEdit()
        self.search.setPlaceholderText(tr('In dieser Playlist suchen…'))
        self.search.setFixedHeight(32)
        self.search.setEnabled(False)
        search_row = QHBoxLayout()
        search_row.setContentsMargins(Design.PAGE_MARGIN, Design.CONTROL_GAP, Design.PAGE_MARGIN, Design.CONTROL_GAP)
        search_row.addWidget(self.search)
        root.addLayout(search_row)
        self.results = QTableView()
        self.model = PlaylistTableModel(self.results)
        self.proxy = QSortFilterProxyModel(self.results)
        self.proxy.setSourceModel(self.model)
        self.proxy.setFilterKeyColumn(-1)
        self.proxy.setFilterCaseSensitivity(Qt.CaseSensitivity.CaseInsensitive)
        self.proxy.setSortRole(Qt.ItemDataRole.UserRole)
        self.results.setModel(self.proxy)
        self.results.setStyleSheet(table_css())
        self.results.setSelectionBehavior(QAbstractItemView.SelectionBehavior.SelectRows)
        self.results.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.results.setDragEnabled(True)
        self.results.setDragDropMode(QAbstractItemView.DragDropMode.DragOnly)
        self.results.setDefaultDropAction(Qt.DropAction.CopyAction)
        self.results.setSortingEnabled(True)
        self.results.setShowGrid(False)
        self.results.setAlternatingRowColors(True)
        self.results.sortByColumn(-1, Qt.SortOrder.AscendingOrder)
        self.results.verticalHeader().hide()
        self.results.verticalHeader().setDefaultSectionSize(36)
        self.results.horizontalHeader().setSectionResizeMode(0, QHeaderView.ResizeMode.Stretch)
        self.results.horizontalHeader().setDefaultAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        self.results.setColumnWidth(1, 170)
        self.results.setColumnWidth(2, 200)
        self.results.setColumnWidth(3, 75)
        self.results.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.results.customContextMenuRequested.connect(self.result_menu)
        self.results.doubleClicked.connect(self.play)
        self._activation = LeftButtonActivationFilter(self.results)
        self.results.viewport().installEventFilter(self._activation)
        self.remove_tracks_shortcut = QShortcut(QKeySequence(Qt.Key.Key_Delete), self.results)
        self.remove_tracks_shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.remove_tracks_shortcut.activated.connect(self.remove_tracks)
        root.addWidget(self.results, 1)
        self.info = QLabel(tr('{count} Playlists', count=0))
        self.info.setWordWrap(True)
        style_library_status(self.info)
        root.addWidget(self.info)
        self.empty_state = TableEmptyState(self.results, self._empty_table_text)
        self.search.textChanged.connect(self.proxy.setFilterFixedString)
        self.search.textChanged.connect(self.empty_state.update)
        self.list.currentItemChanged.connect(self.preview)
        self._refresh_timer = QTimer(self)
        self._refresh_timer.setInterval(30000)
        self._refresh_timer.timeout.connect(self._refresh_live)
        self._refresh_timer.start()

    def _empty_table_text(self):
        if self.search.text():
            return tr("Keine Treffer")
        if not self.selected:
            return tr("Playlist auswählen")
        if self._evaluation.worker is not None:
            return tr("Titel werden eingelesen…")
        if "smart_playlist_rules" in self.selected:
            return tr("Keine passenden Titel")
        return tr("Diese Playlist ist leer")

    @staticmethod
    def _identity(data):
        return (data.get("playlist_id"), str(data.get("source_path", ""))) if data else None

    def _source(self):
        browser = getattr(getattr(self.library.window(), "musicBrowser", None), "podcastBrowser", None)
        store = getattr(browser, "_store", None)
        playlists = self.store.all()
        playlists.extend({"local_paths": list(item.media_paths)} for item in self.library.playlists)
        return (tuple(self.library.tracks), str(store.root) if store else None, playlists)

    def _refresh_live(self):
        if self.isVisible() and self.selected and self.selected.get("smart_playlist_data", {}).get("live_update") and self._evaluation.worker is None:
            def timed(value):
                if isinstance(value, dict):
                    return value.get("action_id") in (0x200, 0x02000200) or any(timed(item) for item in value.values())
                return isinstance(value, list) and any(timed(item) for item in value)
            if self._source_stamp() != self._last_source_stamp or timed(self.store.all()):
                self._evaluate_selected()

    def _source_stamp(self):
        from iopenpod.application.local_index import index_path
        from iopenpod.application.playback_store import playback_path
        browser = getattr(getattr(self.library.window(), "musicBrowser", None), "podcastBrowser", None)
        store = getattr(browser, "_store", None)
        paths = [self.store.path, index_path(), Path(str(index_path()) + "-wal"), playback_path(), Path(str(playback_path()) + "-wal")]
        if store:
            paths.extend((store.root / "subscriptions.json", store.root / "listening.sqlite3"))
        stamps = []
        for path in paths:
            try:
                stamps.append(path.stat().st_mtime_ns)
            except OSError:
                stamps.append(None)
        return id(self.library.tracks), tuple(stamps)

    def refresh(self):
        identity = self._identity(self.selected)
        data = self.store.all()
        data.extend({"Title": item.title, "local_paths": list(item.media_paths), "source_path": str(item.source_path)} for item in self.library.playlists)
        self.list.blockSignals(True)
        self.list.clear()
        selected = None
        for playlist in sorted(data, key=lambda item: item.get("Title", "").casefold()):
            item = QListWidgetItem(playlist.get("Title", "Unbenannt"))
            item.setSizeHint(QSize(0, Design.SIDEBAR_ROW_HEIGHT))
            item.setData(Qt.ItemDataRole.UserRole, playlist)
            kind = "Intelligente Playlist" if "smart_playlist_rules" in playlist else "Importierte Playlist" if playlist.get("source_path") else "Playlist"
            item.setToolTip(tr(kind) + " · " + playlist.get("Title", ""))
            from iopenpod.gui.glyphs import glyph_icon
            icon = glyph_icon("settings" if "smart_playlist_rules" in playlist else "playlist", 16, paint_css("text.secondary"))
            if icon is not None:
                item.setIcon(icon)
            self.list.addItem(item)
            if self._identity(playlist) == identity:
                selected = item
        self.list.setCurrentItem(selected or self.list.item(0))
        self.list.blockSignals(False)
        self.preview(self.list.currentItem())

    def preview(self, item=None, previous=None):
        self._evaluation.cancel()
        self._transfer.cancel()
        self._busy_transfer = False
        self.selected = item.data(Qt.ItemDataRole.UserRole) if item else None
        self.matches = []
        self.model.replace([])
        self.search.clear()
        self.search.setEnabled(bool(self.selected))
        self.edit_button.setVisible(bool(self.selected and ("smart_playlist_rules" in self.selected or not self.selected.get("source_path"))))
        self.edit_button.setText(tr('Regeln bearbeiten…') if self.selected and 'smart_playlist_rules' in self.selected else tr('Playlist bearbeiten…'))
        self.title.setText((self.selected.get("Title") or tr('Playlists')) if self.selected else tr('Playlists'))
        if not self.selected:
            self.info.setText(tr('{count} Playlists', count=self.list.count()))
            self.empty_state.update()
            return
        self.info.setText(tr('Titel werden eingelesen…'))
        self._evaluate_selected()

    def _evaluate_selected(self):
        data, source = copy.deepcopy(self.selected), self._source()
        self._last_source_stamp = self._source_stamp()
        def calculate(cancelled):
            rows = _load_rows(source, cancelled)
            matches = evaluate(data, rows, source[2], is_cancelled=cancelled)
            return matches, _summary(matches)
        self._evaluation.submit(calculate)
        self.empty_state.update()

    def _show_result(self, result):
        rows, summary = result
        if rows != self.matches:
            self.matches = rows
            self.model.replace(rows)
        if self.selected and self.selected.get("local_order") == "longest":
            summary += " · Auf dem iPod als feste Auswahl"
        self.info.setText(summary)
        self.empty_state.update()

    def _show_error(self, error):
        self._busy_transfer = False
        self.info.setText(tr('Playlist konnte nicht geladen werden: {v0}', v0=error))
        self.empty_state.update()

    def populate_new_menu(self, menu):
        menu.addAction(tr('Neue Playlist…'), self.create_regular)
        menu.addAction(tr('Neue intelligente Playlist…'), self.create)
        templates = menu.addMenu(tr('Intelligente Playlist aus Vorlage'))
        for name in ("Meistgehörte Titel", "Zuletzt geladene Podcasts", "Längste Titel"):
            templates.addAction(name, lambda checked=False, title=name: self.open_editor(preset(title)))

    def create(self):
        self.open_editor(None)

    def create_regular(self):
        title, accepted = QInputDialog.getText(self, "Neue Playlist", "Name:")
        if accepted and title.strip():
            self.selected = self.store.save({"Title": title.strip(), "local_paths": [], "sort_order": 1})
            self.refresh()

    def add_paths(self, playlist, paths):
        if not editable_membership(playlist):
            return
        from iopenpod.sync.pc_library import AUDIO_EXTENSIONS, VIDEO_EXTENSIONS
        files = [str(Path(path).resolve()) for path in paths if Path(path).is_file() and Path(path).suffix.lower() in AUDIO_EXTENSIONS | VIDEO_EXTENSIONS]
        if not files:
            return
        if playlist.get("source_path"):
            self._edit_imported(playlist, add=files)
            return
        updated = copy.deepcopy(playlist)
        updated["local_paths"] = list(dict.fromkeys([*updated.get("local_paths", []), *files]))
        self.selected = self.store.save(updated)
        self.refresh()

    def _edit_imported(self, playlist, *, add=(), remove=()):
        from iopenpod.application.m3u_edit import edit_m3u
        try:
            paths = edit_m3u(playlist["source_path"], add=add, remove=remove)
        except (OSError, ValueError) as exc:
            QMessageBox.warning(self, tr('Playlist nicht geändert'), str(exc))
            return
        self.library.playlists = tuple(
            replace(item, media_paths=tuple(paths), items=tuple({"source_path": path} for path in paths), total_entries=len(paths))
            if str(item.source_path) == playlist["source_path"] else item
            for item in self.library.playlists)
        self.selected = dict(playlist, local_paths=paths)
        self.refresh()

    def show_context_menu(self, point):
        item = self.list.itemAt(point)
        if item is None:
            self.new_menu.exec(self.list.viewport().mapToGlobal(point))
            return
        self.list.setCurrentItem(item)
        menu = NativeMenu(self)
        if "smart_playlist_rules" in self.selected:
            menu.addAction(tr('Regeln bearbeiten…'), self.edit)
        elif not self.selected.get("source_path"):
            menu.addAction(tr('Playlist bearbeiten…'), self.edit)
            menu.addAction(tr('Umbenennen…'), self.rename)
        menu.addAction(tr('Auf iPod übertragen…'), self.transfer)
        menu.addSeparator()
        menu.addAction(tr('Playlist löschen…'), self.remove)
        menu.exec(self.list.viewport().mapToGlobal(point))

    def rename(self):
        if not self.selected:
            return
        title, accepted = QInputDialog.getText(self, "Playlist umbenennen", "Name:", text=self.selected.get("Title", ""))
        if accepted and title.strip():
            self.selected = self.store.save(dict(self.selected, Title=title.strip()))
            self.refresh()

    def _selected_result_rows(self):
        return [self.model.rows[self.proxy.mapToSource(index).row()] for index in self.results.selectionModel().selectedRows()]

    def result_menu(self, point):
        index = self.results.indexAt(point)
        if not index.isValid():
            return
        if index.row() not in {row.row() for row in self.results.selectionModel().selectedRows()}:
            self.results.selectRow(index.row())
        menu = NativeMenu(self)
        if self.selected and "smart_playlist_rules" in self.selected:
            menu.addAction(tr('Regeln bearbeiten…'), self.edit)
        elif editable_membership(self.selected):
            menu.addAction(tr('Aus Playlist entfernen…'), self.remove_tracks)
        menu.exec(self.results.viewport().mapToGlobal(point))

    def remove_tracks(self):
        if not editable_membership(self.selected):
            return
        rows = self._selected_result_rows()
        from .mediaActions import confirm_delete
        if not confirm_delete(self, [row.get("Title", "Titel") for row in rows], "Nur aus dieser Playlist entfernen. Die Mediendateien bleiben erhalten."):
            return
        paths = {str(row["_path"]) for row in rows}
        if self.selected.get("source_path"):
            self._edit_imported(self.selected, remove=paths)
            return
        updated = copy.deepcopy(self.selected)
        updated["local_paths"] = [path for path in updated.get("local_paths", []) if str(path) not in paths]
        self.selected = self.store.save(updated)
        self.refresh()

    def play(self, index):
        if index.isValid():
            rows = [self.model.rows[self.proxy.mapToSource(self.proxy.index(number, 0)).row()]
                    for number in range(self.proxy.rowCount())]
            self.window()._onLocalPlaybackRequested(rows, index.row())

    def edit(self):
        if self.selected and "smart_playlist_rules" in self.selected:
            self.open_editor(self.selected)
        elif self.selected and not self.selected.get("source_path"):
            self.edit_regular()

    def edit_regular(self):
        from PyQt6.QtWidgets import QDialogButtonBox, QFileDialog
        data = copy.deepcopy(self.selected)
        dialog = QDialog(self)
        dialog.setWindowTitle(tr('Playlist bearbeiten…'))
        dialog.resize(640, 480)
        layout = QVBoxLayout(dialog)
        name = QLineEdit(data.get('Title', ''))
        name.setReadOnly(bool(data.get('source_path')))
        layout.addWidget(name)
        tracks = QListWidget()
        tracks.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        tracks.setDragDropMode(QAbstractItemView.DragDropMode.InternalMove)
        layout.addWidget(tracks, 1)
        def append_paths(paths):
            known = {tracks.item(i).data(Qt.ItemDataRole.UserRole) for i in range(tracks.count())}
            for path in paths:
                path = str(Path(path))
                if path not in known:
                    item = QListWidgetItem(Path(path).name)
                    item.setData(Qt.ItemDataRole.UserRole, path)
                    item.setToolTip(path)
                    tracks.addItem(item)
                    known.add(path)
        append_paths(data.get('local_paths', []))
        controls = QHBoxLayout()
        add = QPushButton(tr('Dateien hinzufügen…'))
        add.clicked.connect(lambda: append_paths(QFileDialog.getOpenFileNames(dialog, tr('Dateien hinzufügen…'), '', 'Media (*.mp3 *.m4a *.m4b *.aac *.flac *.wav *.aiff *.ogg *.opus *.mp4 *.m4v *.mov *.avi *.mkv)')[0]))
        remove = QPushButton(tr('Aus Playlist entfernen'))
        def remove_selected():
            for item in tracks.selectedItems():
                tracks.takeItem(tracks.row(item))
        remove.clicked.connect(remove_selected)
        controls.addWidget(add)
        controls.addWidget(remove)
        controls.addStretch()
        layout.addLayout(controls)
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Ok | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(dialog.accept)
        buttons.rejected.connect(dialog.reject)
        name.textChanged.connect(lambda text: buttons.button(QDialogButtonBox.StandardButton.Ok).setEnabled(bool(text.strip())))
        layout.addWidget(buttons)
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return
        paths = [tracks.item(i).data(Qt.ItemDataRole.UserRole) for i in range(tracks.count())]
        try:
            removed = set(data.get('local_paths', [])) - set(paths)
            if removed:
                from .mediaActions import confirm_delete
                if not confirm_delete(self, [Path(path).name for path in removed], tr('Nur aus dieser Playlist entfernen. Die Mediendateien bleiben erhalten.')):
                    return
            self.selected = self.store.save(dict(data, Title=name.text().strip(), local_paths=paths, sort_order=1))
            self.refresh()
        except (OSError, ValueError) as exc:
            QMessageBox.warning(self, tr('Playlist nicht geändert'), str(exc))

    def open_editor(self, data):
        dialog = QDialog(self)
        dialog.setWindowTitle(tr('Intelligente Playlist'))
        dialog.resize(820, 680)
        layout = QVBoxLayout(dialog)
        # The editor already owns the shared 16px page margin.
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(0)
        editor = SmartPlaylistEditor(dialog)
        layout.addWidget(editor)
        source = self._source()
        playlists = source[2]
        editor.set_playlist_options([item for item in playlists if item.get("playlist_id") and (not data or item.get("playlist_id") != data.get("playlist_id"))])
        editor.parent_folder_label.hide()
        editor.parent_folder_combo.hide()
        if data:
            editor.edit_playlist(data)
        else:
            editor.new_playlist()
        editor.save_btn.setText(tr('Speichern'))
        editor.cancel_btn.setText(tr('Abbrechen'))
        editor.name_input.setPlaceholderText(tr('Name der Playlist'))
        editor.description_input.setPlaceholderText(tr('Beschreibung (optional)'))
        preview_label = QLabel(tr('Mediathek wird eingelesen…'))
        preview_label.setWordWrap(True)
        preview_label.setContentsMargins(16, 0, 16, 12)
        layout.addWidget(preview_label)
        task = LatestTask(dialog)
        loader = LatestTask(dialog)
        rows = None
        validated = None
        timer = QTimer(dialog)
        timer.setSingleShot(True)
        timer.setInterval(180)

        def candidate():
            payload = editor.get_playlist_data()
            if data and data.get("local_order"):
                payload["local_order"] = data["local_order"]
            return payload

        def pending():
            nonlocal validated
            validated = None
            task.cancel()
            editor.save_btn.setEnabled(False)
            timer.start()

        def update_preview():
            if rows is None:
                return
            payload = candidate()
            preview_label.setText(tr('Regeln werden ausgewertet…'))
            def calculate(cancelled):
                matches = evaluate(payload, rows, playlists, refresh=True, is_cancelled=cancelled)
                return payload, [row["_path"] for row in matches], _summary(matches)
            task.submit(calculate)

        def loaded(value):
            nonlocal rows
            rows = value
            update_preview()

        def ready(value):
            nonlocal validated
            validated = value
            preview_label.setText(value[2] + (" · Auf dem iPod feste Auswahl" if value[0].get("local_order") else ""))
            editor.save_btn.setEnabled(True)

        def failed(error):
            preview_label.setText(tr('Vorschau nicht möglich: {v0}', v0=error))
            editor.save_btn.setEnabled(False)

        def save(payload):
            if validated is None:
                return
            if data and data.get("local_order"):
                payload["local_order"] = data["local_order"]
            if payload != validated[0]:
                pending()
                return
            payload["local_paths"] = validated[1]
            try:
                self.selected = self.store.save(payload)
            except Exception as exc:
                QMessageBox.warning(dialog, tr('Playlist nicht gespeichert'), str(exc))
                return
            dialog.accept()
            self.refresh()

        loader.ready.connect(loaded)
        loader.failed.connect(failed)
        task.ready.connect(ready)
        task.failed.connect(failed)
        timer.timeout.connect(update_preview)
        editor.preview_changed.connect(pending)
        editor.name_input.textChanged.connect(pending)
        editor.description_input.textChanged.connect(pending)
        editor.saved.connect(save)
        editor.cancelled.connect(dialog.reject)
        editor.save_btn.setEnabled(False)
        loader.submit(lambda cancelled: _load_rows(source, cancelled))
        dialog.finished.connect(lambda: (timer.stop(), loader.close(), task.close()))
        dialog.exec()
        dialog.deleteLater()

    def remove(self):
        if not self.selected:
            return
        from .mediaActions import confirm_delete, trash_files
        if not confirm_delete(self, [self.selected.get("Title", "Playlist")], "Nur diese Playlist löschen. Mediendateien und iPod bleiben erhalten."):
            return
        if self.selected.get("source_path"):
            removed = trash_files(self, [self.selected["source_path"]])
            self.library.playlists = tuple(item for item in self.library.playlists if str(item.source_path) not in removed)
        else:
            self.store.delete(self.selected["playlist_id"])
        self.selected = None
        self.refresh()

    def transfer(self):
        if not self.selected or self._busy_transfer:
            return
        manager = getattr(self.library.window(), "device_manager", None)
        device_path = getattr(manager, "device_path", None)
        if not device_path:
            QMessageBox.information(self, tr('Kein iPod verbunden'), tr('Die Playlist ist lokal verfügbar. Zum Übertragen bitte einen iPod verbinden.'))
            return
        data, source = copy.deepcopy(self.selected), self._source()
        self._busy_transfer = True
        self.info.setText(tr('Übertragung wird vorbereitet…'))
        def prepare(cancelled):
            rows = _load_rows(source, cancelled)
            payloads = transfer_payloads(data, rows, source[2])
            originals = {item.get("playlist_id"): item for item in source[2]}
            originals[data.get("playlist_id")] = data
            for payload in payloads:
                original = originals.get(payload.get("playlist_id"), {})
                if "smart_playlist_rules" not in original or not original.get("smart_playlist_data", {}).get("live_update", True):
                    if any(not Path(path).is_file() for path in original.get("local_paths", [])):
                        raise ValueError("Dateien dieser Playlist fehlen. Bitte die Mediathek neu einlesen.")
            if any(not Path(item["source_path"]).is_file() for payload in payloads for item in payload["items"]):
                raise ValueError("Mediendateien fehlen. Bitte die Mediathek neu einlesen.")
            return device_path, payloads, data.get("source_path")
        self._transfer.submit(prepare)

    def _transfer_ready(self, result):
        self._busy_transfer = False
        device_path, payloads, imported = result
        window = self.library.window()
        if getattr(getattr(window, "device_manager", None), "device_path", None) != device_path:
            self.info.setText(tr('Der iPod wurde gewechselt. Bitte die Übertragung erneut starten.'))
            return
        self.info.setText(tr('Übertragung zur Prüfung vorbereitet.'))
        if imported:
            window._on_files_dropped([Path(imported)])
        else:
            self.transfer_requested.emit(payloads)

    def shutdown(self):
        self._refresh_timer.stop()
        self._evaluation.close()
        self._transfer.close()
