"""Device-independent PC media browsing with real scans and native file drags."""
from __future__ import annotations

from collections import defaultdict

from PyQt6.QtCore import QAbstractTableModel, QMimeData, QSortFilterProxyModel, Qt, QUrl, pyqtSignal
from PyQt6.QtGui import QDrag, QKeySequence, QShortcut
from PyQt6.QtWidgets import QAbstractItemView, QApplication, QComboBox, QDialog, QDialogButtonBox, QFormLayout, QHBoxLayout, QLabel, QLineEdit, QMessageBox, QPushButton, QStackedWidget, QTableView, QVBoxLayout, QWidget

from iopenpod.gui.styles import button_css, make_scroll_area, table_css
from iopenpod.infrastructure.i18n import tr

from .browserChrome import style_browser_toolbar
from .gridItem import GridItem
from .libraryChrome import TableEmptyState, style_library_status
from .selectiveSyncBrowser import PCMusicBrowserGrid, SelectiveSyncBrowser, _PCLibScanWorker


class _LocalAlbumCard(GridItem):
    def __init__(self, library):
        super().__init__()
        self.library = library
        self.origin = None
        self.setCursor(Qt.CursorShape.ArrowCursor)

    def mousePressEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton:
            self.origin = event.position().toPoint()
            event.accept()
        else:
            super().mousePressEvent(event)

    def mouseMoveEvent(self, event):
        if self.origin is not None and event.buttons() & Qt.MouseButton.LeftButton and (event.position().toPoint() - self.origin).manhattanLength() >= QApplication.startDragDistance():
            self.origin = None
            group = self.library.groups.get(self.item_data.get("title"), {})
            tracks = group.get("tracks", [])
            if tracks:
                mime = QMimeData()
                paths = [group["source_path"]] if group.get("source_path") else [str(track.path) for track in tracks]
                mime.setUrls([QUrl.fromLocalFile(path) for path in paths])
                drag = QDrag(self)
                drag.setMimeData(mime)
                self.setCursor(Qt.CursorShape.ClosedHandCursor)
                try:
                    drag.exec(Qt.DropAction.CopyAction)
                finally:
                    self.setCursor(Qt.CursorShape.ArrowCursor)
        super().mouseMoveEvent(event)

    def mouseReleaseEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton and self.origin is not None:
            self.origin = None
            self.clicked.emit()
        super().mouseReleaseEvent(event)


class _LocalAlbumGrid(PCMusicBrowserGrid):
    def __init__(self, library, **kwargs):
        self.library = library
        super().__init__(**kwargs)

    def _create_pooled_widget(self):
        return _LocalAlbumCard(self.library)


class LocalTrackModel(QAbstractTableModel):
    columns = (("Titel", "title"), ("Interpret", "artist"), ("Album", "album"), ("Laufzeit", "duration_ms"))

    def __init__(self, parent=None):
        super().__init__(parent)
        self.tracks = []

    def rowCount(self, parent=None):
        return 0 if parent is not None and parent.isValid() else len(self.tracks)

    def columnCount(self, parent=None):
        return 0 if parent is not None and parent.isValid() else len(self.columns)

    def data(self, index, role=Qt.ItemDataRole.DisplayRole):
        if not index.isValid():
            return None
        track = self.tracks[index.row()]
        if role == Qt.ItemDataRole.ToolTipRole:
            return str(track.path)
        if role == Qt.ItemDataRole.DisplayRole:
            value = getattr(track, self.columns[index.column()][1], "")
            if index.column() == 3:
                seconds = (value or 0) // 1000
                return f"{seconds // 60}:{seconds % 60:02d}"
            return value or (track.filename if index.column() == 0 else "—")
        return None

    def headerData(self, section, orientation, role=Qt.ItemDataRole.DisplayRole):
        if orientation == Qt.Orientation.Horizontal and role == Qt.ItemDataRole.DisplayRole:
            return tr(self.columns[section][0])
        return None

    def flags(self, index):
        return super().flags(index) | Qt.ItemFlag.ItemIsDragEnabled

    def mimeTypes(self):
        return ["text/uri-list"]

    def mimeData(self, indexes):
        mime = QMimeData()
        mime.setUrls([QUrl.fromLocalFile(str(self.tracks[row].path)) for row in sorted({index.row() for index in indexes})])
        return mime

    def supportedDragActions(self):
        return Qt.DropAction.CopyAction

    def replace(self, tracks):
        self.beginResetModel()
        self.tracks = list(tracks)
        self.endResetModel()


class LocalMusicBrowser(QWidget):
    folders_requested = pyqtSignal()
    playlist_requested = pyqtSignal(object)
    _art_candidates = staticmethod(SelectiveSyncBrowser._art_candidates)
    _artwork_id_for_tracks = staticmethod(SelectiveSyncBrowser._artwork_id_for_tracks)

    def __init__(self, settings_service, device_sessions):
        super().__init__()
        self.settings = settings_service
        self.worker = None
        self._rescan_requested = False
        self.tracks = []
        self.groups = {}
        self.playlists = ()
        self.category = "Tracks"
        self.entries = None
        root = QVBoxLayout(self)
        root.setContentsMargins(0, 0, 0, 0)
        root.setSpacing(0)
        self.toolbar = QWidget()
        toolbar = QHBoxLayout(self.toolbar)
        style_browser_toolbar(self.toolbar, toolbar)
        self.music_view = QComboBox()
        self.music_view.setFixedHeight(32)
        for title, value in (("Titel", "Tracks"), ("Alben", "Albums"), ("Künstler", "Artists"), ("Genres", "Genres")):
            self.music_view.addItem(tr(title), value)
        self.music_view.currentIndexChanged.connect(lambda: self.set_category(self.music_view.currentData()))
        toolbar.addWidget(self.music_view)
        self.back = QPushButton(tr('← Übersicht'))
        self.back.setStyleSheet(button_css("secondary", "md"))
        self.back.setFixedHeight(32)
        self.back.clicked.connect(lambda: self.set_category(self.category))
        self.back.hide()
        toolbar.addWidget(self.back)
        for title, callback in (("Neu einlesen", self.rescan), ("Tags bearbeiten…", self.edit_tags)):
            button = QPushButton(tr(title))
            button.setStyleSheet(button_css("secondary", "md"))
            button.setFixedHeight(32)
            button.clicked.connect(callback)
            toolbar.addWidget(button)
        self.search = QLineEdit()
        self.search.setPlaceholderText(tr('Mediathek durchsuchen…'))
        self.search.setFixedHeight(32)
        toolbar.addWidget(self.search, 1)
        root.addWidget(self.toolbar)
        self.status = QLabel(tr('Musikordner auswählen, um deine lokale Mediathek zu öffnen.'))
        self.status.setWordWrap(True)
        style_library_status(self.status)
        self.stack = QStackedWidget()
        self.grid = _LocalAlbumGrid(self, device_sessions=device_sessions, settings_service=settings_service)
        self.grid.setGroupBySelected(False)
        scroll = make_scroll_area()
        scroll.setWidget(self.grid)
        self.grid.attachScrollArea(scroll)
        self.stack.addWidget(scroll)
        self.table = QTableView()
        self.model = LocalTrackModel(self.table)
        self.proxy = QSortFilterProxyModel(self.table)
        self.proxy.setSourceModel(self.model)
        self.proxy.setFilterKeyColumn(-1)
        self.proxy.setFilterCaseSensitivity(Qt.CaseSensitivity.CaseInsensitive)
        self.table.setModel(self.proxy)
        self.table.setStyleSheet(table_css())
        self.table.setSelectionBehavior(QAbstractItemView.SelectionBehavior.SelectRows)
        self.table.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.table.setDragEnabled(True)
        self.table.setDragDropMode(QAbstractItemView.DragDropMode.DragOnly)
        self.table.setDefaultDropAction(Qt.DropAction.CopyAction)
        self.table.setSortingEnabled(True)
        self.table.setShowGrid(False)
        self.table.setAlternatingRowColors(True)
        self.table.setCursor(Qt.CursorShape.ArrowCursor)
        self.table.verticalHeader().hide()
        self.table.verticalHeader().setDefaultSectionSize(36)
        self.table.horizontalHeader().setStretchLastSection(True)
        self.table.horizontalHeader().setDefaultAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignVCenter)
        self.table.setColumnWidth(0, 270)
        self.table.setColumnWidth(1, 180)
        self.table.setColumnWidth(2, 200)
        self.table.doubleClicked.connect(self.open_file)
        self.table.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.table.customContextMenuRequested.connect(self.show_context_menu)
        from .mouseActivation import LeftButtonActivationFilter
        self._activation_filter = LeftButtonActivationFilter(self.table)
        self.table.viewport().installEventFilter(self._activation_filter)
        self.delete_shortcut = QShortcut(QKeySequence(Qt.Key.Key_Delete), self.table)
        self.delete_shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.delete_shortcut.activated.connect(self.delete_selected)
        self.stack.addWidget(self.table)
        root.addWidget(self.stack, 1)
        root.addWidget(self.status)
        self.empty_state = TableEmptyState(self.table, self._empty_table_text)
        self.grid.item_selected.connect(self.open_group)
        self.search.textChanged.connect(self.search_changed)
        from .localPlaylists import LocalPlaylists
        self.local_playlists = LocalPlaylists(self)
        self.stack.addWidget(self.local_playlists)
        self.local_playlists.transfer_requested.connect(self.playlist_requested)

    def search_changed(self, text):
        self.proxy.setFilterFixedString(text)
        self.grid.setSearchFilter(text)
        self.empty_state.update()

    def _empty_table_text(self):
        if self.worker is not None:
            return tr("Mediathek wird eingelesen…")
        if self.search.text():
            return tr("Keine Treffer")
        return tr("Noch keine Titel in dieser Ansicht")

    def ensure_loaded(self):
        settings = self.settings.get_global_settings()
        entries = settings.media_folders or ([settings.media_folder] if settings.media_folder else [])
        if self.entries != entries:
            self.entries = list(entries)
            from iopenpod.application.local_index import MediaIndex
            index = MediaIndex()
            try:
                self.tracks = index.restore(self.entries)
            finally:
                index.close()
            self.set_category(self.category)
            self.rescan()

    def add_sources(self, *, folder=False):
        from dataclasses import replace

        from PyQt6.QtWidgets import QFileDialog

        from iopenpod.infrastructure.media_folders import media_folder_entries_to_settings
        if folder:
            selected = QFileDialog.getExistingDirectory(self, tr("Ordner zur Mediathek hinzufügen…"))
            paths = [selected] if selected else []
        else:
            paths, _ = QFileDialog.getOpenFileNames(self, tr("Dateien zur Mediathek hinzufügen…"), "", "Media (*.mp3 *.m4a *.m4b *.aac *.flac *.wav *.aiff *.ogg *.opus *.mp4 *.m4v *.mov *.avi *.mkv);;All files (*)")
        if not paths:
            return
        settings = replace(self.settings.get_global_settings())
        entries = settings.media_folders or ([settings.media_folder] if settings.media_folder else [])
        settings.media_folders = media_folder_entries_to_settings([*entries, *paths])
        try:
            self.settings.save_global_settings(settings)
        except Exception as exc:
            QMessageBox.critical(self, tr("Mediathek nicht geändert"), str(exc))
            return
        self.ensure_loaded()

    def rescan(self):
        if self.worker is not None:
            self._rescan_requested = True
            self.status.setText(tr('Die Mediathek wird bereits eingelesen…'))
            return
        if not self.entries:
            self.tracks = []
            self.groups = {}
            self.playlists = ()
            self.model.replace([])
            self.grid.loadPCCategory({})
            self.status.setText(tr('{count} Titel', count=0))
            return
        self.status.setText(tr('Lokale Mediendateien werden eingelesen…'))
        from iopenpod.application.local_index import index_path
        self.worker = _PCLibScanWorker(self.entries, include_video=True, include_photo=False, max_workers=4, index_path=index_path())
        self.worker.finished.connect(self.loaded)
        self.worker.error.connect(self.failed)
        self.worker.start()
        self.empty_state.update()

    def loaded(self, payload):
        worker, self.worker = self.worker, None
        if worker is not None:
            worker.wait()
            worker.deleteLater()
        if self._rescan_requested:
            self._rescan_requested = False
            self.rescan()
            return
        self.tracks = list(payload.get("tracks", [])) if isinstance(payload, dict) else list(payload)
        self.playlists = getattr(payload.get("playlists"), "playlists", ()) if isinstance(payload, dict) else ()
        open_group = getattr(self, "_open_group_title", None)
        self.set_category(self.category)
        if open_group is not None:
            self.open_group({"title": open_group})

    def failed(self, error):
        worker, self.worker = self.worker, None
        self.empty_state.update()
        if worker is not None:
            worker.wait()
            worker.deleteLater()
        if self._rescan_requested:
            self._rescan_requested = False
            self.rescan()
            return
        self.status.setText(tr('Mediathek konnte nicht gelesen werden: {v0}', v0=error))

    def set_category(self, category):
        self.category = category
        self.toolbar.setVisible(category != "Playlists")
        self.status.setVisible(category != "Playlists")
        self._open_group_title = None
        self.music_view.setVisible(category in {"Tracks", "Albums", "Artists", "Genres"})
        if category in {"Tracks", "Albums", "Artists", "Genres"}:
            self.music_view.blockSignals(True)
            self.music_view.setCurrentIndex(self.music_view.findData(category))
            self.music_view.blockSignals(False)
        self.back.hide()
        if category == "Playlists":
            self.local_playlists.refresh()
            self.stack.setCurrentWidget(self.local_playlists)
            self.status.setText(tr('Lokale Playlists · Regeln und Vorschau auch ohne iPod'))
            return
        tracks = self.tracks
        if category == "Audiobooks":
            tracks = [track for track in tracks if getattr(track, "is_audiobook", False)]
        elif category in ("Movies", "Videos", "TV Shows", "Music Videos"):
            kind = {"Movies": "movie", "TV Shows": "tv_show", "Music Videos": "music_video"}.get(category)
            tracks = [track for track in tracks if track.is_video and (kind is None or track.video_kind == kind)]
        else:
            tracks = [track for track in tracks if not track.is_video and not track.is_podcast and not getattr(track, "is_audiobook", False)]
        self.model.replace(tracks)
        self.status.setText(tr('{v0} Titel', v0=len(tracks)))
        self.status.setToolTip(tr('Dateien auf den iPod rechts ziehen'))
        self.empty_state.update()
        if category == "Albums":
            self.groups = SelectiveSyncBrowser._build_music_albums(self, tracks)
        elif category in ("Artists", "Genres"):
            grouped = defaultdict(list)
            for track in tracks:
                grouped[getattr(track, "artist" if category == "Artists" else "genre", "") or "Unbekannt"].append(track)
            self.groups = {title: {"tracks": values, "subtitle": f"{len(values)} Titel", "art_paths": self._art_candidates(values), "category": category} for title, values in grouped.items()}
        else:
            self.stack.setCurrentWidget(self.table)
            return
        self.grid.loadPCCategory(self.groups)
        self.stack.setCurrentIndex(0)

    def open_group(self, item):
        self._open_group_title = item.get("title")
        group = self.groups.get(item.get("title"), {})
        self.model.replace(group.get("tracks", []))
        self.status.setText(tr('{v0} · {v1} Titel', v0=item.get('title', ''), v1=len(self.model.tracks)))
        self.stack.setCurrentWidget(self.table)
        self.back.show()

    def selected_tracks(self):
        return [self.model.tracks[self.proxy.mapToSource(index).row()] for index in self.table.selectionModel().selectedRows()]

    def show_context_menu(self, point):
        index = self.table.indexAt(point)
        if not index.isValid():
            return
        if index.row() not in {row.row() for row in self.table.selectionModel().selectedRows()}:
            self.table.selectRow(index.row())
        from .nativeMenu import NativeMenu
        menu = NativeMenu(self)
        playlists = [item for item in self.local_playlists.store.all() if "smart_playlist_rules" not in item]
        from pathlib import Path
        playlists.extend({"Title": item.title, "source_path": str(item.source_path), "local_paths": list(item.media_paths)}
                         for item in self.playlists if Path(item.source_path).suffix.lower() in {".m3u", ".m3u8"})
        if playlists:
            add = menu.addMenu(tr('Zur Playlist hinzufügen'))
            paths = [str(track.path) for track in self.selected_tracks()]
            for playlist in playlists:
                add.addAction(playlist.get("Title", "Unbenannt"), lambda checked=False, data=playlist: self.local_playlists.add_paths(data, paths))
            menu.addSeparator()
        if len(self.selected_tracks()) == 1:
            menu.addAction(tr('Tags bearbeiten…'), self.edit_tags)
            menu.addSeparator()
        menu.addAction(tr('Vom PC entfernen…'), self.delete_selected)
        menu.exec(self.table.viewport().mapToGlobal(point))

    def open_file(self, index):
        if not index.isValid():
            return
        rows = []
        for number in range(self.proxy.rowCount()):
            track = self.model.tracks[self.proxy.mapToSource(self.proxy.index(number, 0)).row()]
            rows.append({"Title": track.title or track.filename, "Artist": track.artist,
                         "Album": track.album, "length": track.duration_ms, "_path": str(track.path),
                         "media_type": 2 if track.is_video else 8 if track.is_audiobook else 4 if track.is_podcast else 1})
        self.window()._onLocalPlaybackRequested(rows, index.row())

    def delete_selected(self):
        if self.stack.currentWidget() is self.local_playlists:
            self.local_playlists.remove()
            return
        if self.stack.currentWidget() is not self.table:
            return
        tracks = self.selected_tracks()
        from .mediaActions import confirm_delete, trash_files
        if not confirm_delete(self, [track.title or track.filename for track in tracks], "Die ausgewählten Dateien auf dem PC werden in den Papierkorb verschoben. Der iPod bleibt unverändert."):
            return
        removed = trash_files(self, [track.path for track in tracks])
        self.tracks = [track for track in self.tracks if str(track.path) not in removed]
        self.model.replace([track for track in self.model.tracks if str(track.path) not in removed])
        self.rescan()

    def edit_tags(self):
        tracks = self.selected_tracks() if self.stack.currentWidget() is self.table else []
        if len(tracks) != 1:
            QMessageBox.information(self, tr('Tags bearbeiten'), tr('Bitte einen Titel in der Trackliste auswählen.'))
            return
        track = tracks[0]
        dialog = QDialog(self)
        dialog.setWindowTitle(tr('Lokale Datei: Tags bearbeiten'))
        layout = QFormLayout(dialog)
        path = QLabel(str(track.path))
        path.setWordWrap(True)
        layout.addRow(path)
        fields = {}
        for title, key in (("Titel", "title"), ("Interpret", "artist"), ("Album", "album"), ("Genre", "genre")):
            fields[key] = QLineEdit(getattr(track, key, "") or "")
            layout.addRow(tr(title), fields[key])
        buttons = QDialogButtonBox(QDialogButtonBox.StandardButton.Save | QDialogButtonBox.StandardButton.Cancel)
        buttons.accepted.connect(dialog.accept)
        buttons.rejected.connect(dialog.reject)
        layout.addRow(buttons)
        if dialog.exec() != QDialog.DialogCode.Accepted:
            return
        try:
            import mutagen
            audio = mutagen.File(track.path, easy=True)
            if audio is None or audio.tags is None:
                raise ValueError("Dieses Dateiformat enthält keine unterstützten editierbaren Tags.")
            for key, field in fields.items():
                audio[key] = [field.text()]
            audio.save()
            for key, field in fields.items():
                setattr(track, key, field.text())
            from iopenpod.application.local_index import MediaIndex
            index = MediaIndex()
            try:
                index.invalidate(track.path)
            finally:
                index.close()
            self.set_category(self.category)
            self.rescan()
        except Exception as exc:
            QMessageBox.warning(self, tr('Tags nicht gespeichert'), str(exc))

    def shutdown(self):
        if self.worker is not None:
            self.worker.cancel()
            if not self.worker.wait(3000):
                return False
        self.local_playlists.shutdown()
        return True
