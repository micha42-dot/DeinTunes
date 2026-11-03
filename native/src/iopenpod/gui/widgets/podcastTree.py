"""Expandable show rows over real local episodes or parsed device tracks."""

from math import ceil

from PyQt6 import sip
from PyQt6.QtCore import QEvent, QSize, Qt, QUrl, pyqtSignal
from PyQt6.QtGui import QDrag, QFont, QIcon
from PyQt6.QtWidgets import QAbstractItemView, QFrame, QPlainTextEdit, QProgressBar, QTreeWidget, QTreeWidgetItem

from iopenpod.gui.styles import FONT_FAMILY, Metrics, table_css
from iopenpod.gui.widgets.nativeMenu import NativeMenu
from iopenpod.infrastructure.i18n import tr


class _DescriptionView(QPlainTextEdit):
    """Fit short descriptions to their wrapped text; scroll long show notes."""

    def __init__(self, text, item):
        super().__init__(text)
        self._item = item
        self._measurement = None
        self.setReadOnly(True)
        self.setFont(QFont(FONT_FAMILY, Metrics.FONT_SM))
        self.setFrameShape(QFrame.Shape.NoFrame)
        self.setAccessibleName(tr("Inhaltsangabe aus dem RSS-Feed"))

    def resizeEvent(self, event):
        super().resizeEvent(event)
        self._fit_text()

    def changeEvent(self, event):
        super().changeEvent(event)
        if event.type() == QEvent.Type.FontChange and hasattr(self, "_item"):
            self._fit_text()

    def _fit_text(self):
        # Measure at the current viewport width, including actual word wrapping.
        # Cache it: height-only resizes and repaints need no text layout work.
        if sip.isdeleted(self._item):
            return
        width = self.viewport().width()
        key = (width, self.font().toString())
        if width <= 0 or self._measurement == key:
            return
        self._measurement = key
        document = self.document()
        layout = document.documentLayout()
        height = document.documentMargin() * 2 + 4
        block = document.begin()
        while block.isValid() and height < 220:
            height += layout.blockBoundingRect(block).height()
            block = block.next()
        height = min(220, max(48, ceil(height)))
        # QAbstractScrollArea's default minimum size otherwise wins over the
        # tree item's hint and leaves ~190px even for a one-line description.
        self.setFixedHeight(height)
        self._item.setSizeHint(0, QSize(0, height))


class PodcastTree(QTreeWidget):
    delete_requested = pyqtSignal(list)
    play_requested = pyqtSignal(dict)
    download_requested = pyqtSignal(list)
    listened_requested = pyqtSignal(list, bool)
    transfer_requested = pyqtSignal(list, bool)
    remove_download_requested = pyqtSignal(list)

    def __init__(self, parent=None, *, local=False):
        super().__init__(parent)
        self.local = local
        self.browser = parent
        self.setHeaderLabels([tr(x) for x in ("Podcast / Folge", "Datum", "Laufzeit", "Status")])
        self.setColumnWidth(0, 430)
        self.setColumnWidth(1, 120)
        self.setSelectionMode(QAbstractItemView.SelectionMode.ExtendedSelection)
        self.setUniformRowHeights(False)
        from .podcastShowDelegate import PodcastShowDelegate
        self.setItemDelegateForColumn(0, PodcastShowDelegate(self))
        self.setStyleSheet(table_css())
        self.setFont(QFont(FONT_FAMILY, Metrics.FONT_MD))
        self.setIconSize(QSize(32, 32))
        self.setDragEnabled(local)
        self.itemDoubleClicked.connect(self._activate)
        self.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.customContextMenuRequested.connect(self._show_context_menu)
        self.groups = {}
        self.episode_items = {}
        self._rows_by_group = {}
        self.itemExpanded.connect(self._populate_group)

    def set_rows(self, rows, shows=()):
        from .podcastBrowser import _artwork_cache
        from .podcastShowDelegate import SHOW_ROLE
        expanded = {self.topLevelItem(i).data(0, Qt.ItemDataRole.UserRole)["_group_key"] for i in range(self.topLevelItemCount()) if self.topLevelItem(i).isExpanded()}
        selected = {self._key(item.data(0, Qt.ItemDataRole.UserRole)) for item in self.selectedItems() if item.parent() is not None}
        selected_groups = {item.data(0, Qt.ItemDataRole.UserRole)["_group_key"] for item in self.selectedItems() if item.parent() is None}
        expanded_episodes = {key for key, item in self.episode_items.items() if item.isExpanded()}
        self.setUpdatesEnabled(False)
        previously_blocked = self.blockSignals(True)
        try:
            self.clear()
            self.episode_items = {}
            self._rows_by_group = {}
            groups = {}
            for key, title in shows:
                item = QTreeWidgetItem([title])
                item.setData(0, Qt.ItemDataRole.UserRole, {"_group_key": key})
                item.setSizeHint(0, QSize(0, 60))
                self.addTopLevelItem(item)
                groups[key] = item
                self._rows_by_group[key] = []
            for row in rows:
                title = row.get("podcast_feed_title") or row.get("Album") or "Unbenannter Podcast"
                group_key = row.get("_feed_url") or title
                if group_key not in groups:
                    item = QTreeWidgetItem([title])
                    item.setData(0, Qt.ItemDataRole.UserRole, {"_group_key": group_key})
                    self.addTopLevelItem(item)
                    groups[group_key] = item
                    item.setSizeHint(0, QSize(0, 60))
                    self._rows_by_group[group_key] = []
                cover = _artwork_cache.get(row.get("_podcast_artwork_source", ""))
                if cover is not None:
                    groups[group_key].setIcon(0, QIcon(cover))
                self._rows_by_group[group_key].append(row)
            self.groups = groups
            for key, group in groups.items():
                children = self._rows_by_group[key]
                count = sum(not row.get("_was_listened", bool(row.get("play_count_1", 0))) for row in children)
                published = max(((row.get("date_added", 0) if self.local else row.get("date_released", 0)) or 0 for row in children), default=0)
                group.setData(0, SHOW_ROLE, {"title": group.text(0), "published": published, "count": count})
                group.setToolTip(0, tr("{title} · {count} ungehörte Folgen", title=group.text(0), count=count))
                group.setText(3, tr("{count} Folge" if len(children) == 1 else "{count} Folgen", count=len(children)))
                group.setChildIndicatorPolicy(QTreeWidgetItem.ChildIndicatorPolicy.ShowIndicator if children else QTreeWidgetItem.ChildIndicatorPolicy.DontShowIndicatorWhenChildless)
                group.setSelected(key in selected_groups)
                if key in expanded or any(self._key(row) in selected for row in children):
                    self._populate_group(group)
                    for i in range(group.childCount()):
                        child = group.child(i)
                        child.setSelected(self._key(child.data(0, Qt.ItemDataRole.UserRole)) in selected)
                        if self._key(child.data(0, Qt.ItemDataRole.UserRole)) in expanded_episodes:
                            self._populate_group(child)
                            child.setExpanded(True)
                group.setExpanded(key in expanded)
        finally:
            self.blockSignals(previously_blocked)
            self.setUpdatesEnabled(True)

    def _populate_group(self, group):
        """Create real episode items only when their show is expanded."""
        from iopenpod.podcasts.text import description_text

        from .podcastShowDelegate import DESCRIPTION_ROLE, publication_label

        if group.childCount():
            return
        data = group.data(0, Qt.ItemDataRole.UserRole) or {}
        if "_group_key" not in data:
            text = description_text(data.get("_description_html") or data.get("Description Text") or data.get("Description") or data.get("Comment") or "")
            if text:
                detail = QTreeWidgetItem(group)
                detail.setFlags(Qt.ItemFlag.ItemIsEnabled)
                detail.setFirstColumnSpanned(True)
                viewer = _DescriptionView(text, detail)
                detail.setSizeHint(0, QSize(0, 48))
                self.setItemWidget(detail, 0, viewer)
            return
        key = data["_group_key"]
        for row in self._rows_by_group.get(key, ()):
            seconds = int(row.get("length") or 0) // 1000
            published = row.get("date_added", 0) if self.local else row.get("date_released", 0)
            status = row.get("ep_status", "Auf dem iPod")
            status = {"On iPod": "Auf dem iPod", "Downloaded": "Geladen", "Downloading…": "Wird geladen…", "Listened": "Gehört"}.get(status, status)
            child = QTreeWidgetItem([str(row.get("Title") or ""), publication_label(published), f"{seconds // 60}:{seconds % 60:02d}", tr(status)])
            child.setData(0, Qt.ItemDataRole.UserRole, row)
            child.setIcon(0, group.icon(0))
            text = row.get("_description_html") or row.get("Description Text") or row.get("Description") or row.get("Comment") or ""
            child.setData(0, DESCRIPTION_ROLE, text)
            child.setSizeHint(0, QSize(0, 60 if text else 40))
            if text:
                child.setChildIndicatorPolicy(QTreeWidgetItem.ChildIndicatorPolicy.ShowIndicator)
                child.setToolTip(0, tr("Aufklappen, um die vollständige Inhaltsangabe zu lesen."))
            group.addChild(child)
            self.episode_items[self._key(row)] = child
            if "_download_progress" in row:
                self.update_progress(self._key(row), *row["_download_progress"])

    def set_group_artwork(self, key, pixmap):
        group = getattr(self, "groups", {}).get(key)
        if group is None:
            return
        icon = QIcon(pixmap)
        group.setIcon(0, icon)
        for i in range(group.childCount()):
            group.child(i).setIcon(0, icon)

    def _show_context_menu(self, pos):
        item = self.itemAt(pos)
        if item is None or not item.data(0, Qt.ItemDataRole.UserRole):
            return
        if not item.isSelected():
            self.clearSelection()
            item.setSelected(True)
        rows = self.selected_rows()
        whole_show = any(selected.parent() is None for selected in self.selectedItems())
        menu = NativeMenu(self)
        if len(rows) == 1:
            menu.addAction(tr('Wiedergeben'), lambda: self.play_requested.emit(rows[0]))
        if self.local:
            menu.addAction(tr('Folgen laden'), lambda: self.download_requested.emit(rows)).setEnabled(any(row.get('_can_download') for row in rows))
            menu.addAction(tr('Auf den iPod'), lambda: self.transfer_requested.emit(rows, whole_show)).setEnabled(bool(getattr(self.browser, '_ipod_path', '')))
            menu.addAction(tr('Download entfernen…'), lambda: self.remove_download_requested.emit(rows)).setEnabled(any(row.get('_has_download') for row in rows))
            menu.addSeparator()
            menu.addAction(tr('Als gehört markieren'), lambda: self.listened_requested.emit(rows, True))
            menu.addAction(tr('Als ungehört markieren'), lambda: self.listened_requested.emit(rows, False))
        label = ("Abonnement entfernen…" if item.parent() is None else "Download entfernen…") if self.local else "Vom iPod entfernen…"
        if not self.local or item.parent() is None:
            menu.addAction(tr(label), lambda: self.delete_requested.emit(rows))
        menu.exec(self.viewport().mapToGlobal(pos))

    def update_progress(self, key, done, total):
        item = getattr(self, "episode_items", {}).get(key)
        if item is None:
            return
        bar = self.itemWidget(item, 3)
        if bar is None:
            bar = QProgressBar()
            bar.setMaximumWidth(156)
            bar.setFixedHeight(18)
            bar.setAlignment(Qt.AlignmentFlag.AlignCenter)
            self.setItemWidget(item, 3, bar)
        bar.setRange(0, 1000 if total else 0)
        bar.setValue(min(1000, int(done * 1000 / total)) if total else 0)
        bar.setFormat("%p%" if total else f"{done / 1048576:.1f} MB")

    @staticmethod
    def _key(row):
        return row.get("_ep_key") or row.get("db_id") or row.get("db_track_id") or row.get("track_id") or id(row)

    def selected_rows(self):
        rows = {}
        for item in self.selectedItems():
            if item.parent() is None:
                children = self._rows_by_group.get(item.data(0, Qt.ItemDataRole.UserRole)["_group_key"], ())
            else:
                children = (item.data(0, Qt.ItemDataRole.UserRole),)
            for row in children:
                if row and "_group_key" not in row:
                    rows[self._key(row)] = row
        return list(rows.values())

    def keyPressEvent(self, event):
        if event.key() == Qt.Key.Key_Delete and event.modifiers() == Qt.KeyboardModifier.NoModifier:
            self.delete_requested.emit(self.selected_rows())
            event.accept()
            return
        super().keyPressEvent(event)

    def _activate(self, item, column):
        row = item.data(0, Qt.ItemDataRole.UserRole)
        if item.parent() is not None and row:
            self.play_requested.emit(row)

    def mouseDoubleClickEvent(self, event):
        if event.button() != Qt.MouseButton.LeftButton:
            event.accept()
            return
        super().mouseDoubleClickEvent(event)

    def startDrag(self, supported_actions):
        rows = self.selected_rows()
        if not self.local or not rows:
            return
        from iopenpod.gui.podcastDrag import episode_selection_mime
        mime = episode_selection_mime(self, rows, whole_show=any(item.parent() is None for item in self.selectedItems()))
        if mime is None:
            return
        mime.setUrls([QUrl.fromLocalFile(row["_downloaded_path"]) for row in rows if row.get("_downloaded_path")])
        drag = QDrag(self)
        drag.setMimeData(mime)
        drag.exec(Qt.DropAction.CopyAction)
