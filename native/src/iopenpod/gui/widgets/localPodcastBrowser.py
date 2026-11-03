"""PC podcast library using the native RSS, download and episode widgets."""
from __future__ import annotations

import copy
import time
from collections import deque
from pathlib import Path

from PyQt6.QtCore import QSize, Qt, QThreadPool, pyqtSignal, pyqtSlot
from PyQt6.QtGui import QAction, QKeySequence, QShortcut
from PyQt6.QtWidgets import QCheckBox, QComboBox, QFileDialog, QHBoxLayout, QLineEdit, QMessageBox, QPushButton

from iopenpod.gui.styles import Design, button_css
from iopenpod.infrastructure.i18n import tr
from iopenpod.podcasts.local_store import LocalSubscriptionStore
from iopenpod.podcasts.models import STATUS_DOWNLOADED, STATUS_DOWNLOADING, STATUS_NOT_DOWNLOADED, STATUS_ON_IPOD

from .podcastBrowser import PodcastBrowser, _episode_is_listened


class LocalPodcastBrowser(PodcastBrowser):
    feed_refresh_state_changed = pyqtSignal(bool)

    def __init__(self, *args, **kwargs):
        self._downloads = {}
        self._download_records = {}
        self._presentation = "series"
        super().__init__(*args, **kwargs)
        self._download_pool = QThreadPool(self)
        self._download_pool.setMaxThreadCount(2)
        self._refresh_pool = QThreadPool(self)
        self._refresh_pool.setMaxThreadCount(4)
        self._refreshing = False
        self._feed_refresh_jobs = {}
        self._feed_refresh_pending = []
        self._feed_refresh_cancelled = False
        from .localDownloads import DownloadsDialog
        self.downloads_dialog = DownloadsDialog(self)
        from .podcastTree import PodcastTree
        self.podcast_tree = PodcastTree(self, local=True)
        self._episode_stack.addWidget(self.podcast_tree)
        self.podcast_tree.delete_requested.connect(lambda rows: self.delete_selected())
        self.podcast_tree.play_requested.connect(self.play_episode_row)
        self.podcast_tree.download_requested.connect(lambda rows: self.download_selected())
        self.podcast_tree.listened_requested.connect(self._mark_tree_listened)
        self.podcast_tree.transfer_requested.connect(lambda rows, whole: self.transfer_episode_rows(rows, whole_show=whole))
        self.podcast_tree.remove_download_requested.connect(self.delete_episode_rows)
        from .podcastShowDelegate import PodcastShowDelegate
        self._feed_list.setItemDelegate(PodcastShowDelegate(self._feed_list))
        self.delete_shortcut = QShortcut(QKeySequence(Qt.Key.Key_Delete), self._episode_list)
        self.delete_shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.delete_shortcut.activated.connect(lambda: self.delete_episode_rows(self.selected_episode_rows()))
        self.unplayed = QCheckBox(tr('Nur ungespielte Folgen'))
        self.unplayed.toggled.connect(self._refresh_filter)
        self.unplayed.setParent(self)
        self.unplayed.hide()
        self.download_folder = QAction(tr('Downloadordner…'), self)
        self.download_folder.triggered.connect(self.choose_download_folder)
        # Actions live in the app menu. Keep the status text in the compact header.
        for action_button in (self._add_btn, self._refresh_btn, self._sync_btn, self._feed_settings_button):
            action_button.hide()
        self.layout().itemAt(0).widget().hide()
        views = QHBoxLayout()
        views.setContentsMargins(Design.PAGE_MARGIN, Design.CONTROL_GAP, Design.PAGE_MARGIN, Design.CONTROL_GAP)
        views.setSpacing(Design.CONTROL_GAP)
        self.presentation_buttons = {}
        for title, callback in (("Podcastreihen", lambda: self.show_presentation("series")), ("Neueste Podcasts", lambda: self.show_presentation("latest"))):
            button = QPushButton(tr(title))
            button.setCheckable(True)
            button.setFixedHeight(32)
            button.setStyleSheet(button_css("secondary", "md"))
            button.clicked.connect(callback)
            views.addWidget(button)
            if title in ("Podcastreihen", "Neueste Podcasts"):
                self.presentation_buttons["series" if title == "Podcastreihen" else "latest"] = button
        self.latest_period = QComboBox()
        self.latest_period.setFixedHeight(32)
        for days in (7, 14, 30, 90):
            self.latest_period.addItem(tr("Letzte {days} Tage", days=days), days)
        self.latest_period.addItem(tr("Alle Folgen · chronologisch"), 0)
        self.latest_period.currentIndexChanged.connect(lambda: self._show_combined_feed())
        self.latest_period.hide()
        views.addWidget(self.latest_period)
        views.addStretch(1)
        self.subscribe_button = QPushButton(tr('Podcast abonnieren…'))
        self.subscribe_button.setFixedHeight(32)
        self.subscribe_button.setStyleSheet(button_css("secondary", "md"))
        self.subscribe_button.clicked.connect(self._on_search)
        views.addWidget(self.subscribe_button)
        from PyQt6.QtWidgets import QWidget

        from .browserChrome import style_browser_toolbar
        self.view_toolbar = QWidget()
        self.view_toolbar.setLayout(views)
        style_browser_toolbar(self.view_toolbar, views)
        self.layout().insertWidget(1, self.view_toolbar)
        self._feed_settings_strip.setParent(self)
        self.layout().insertWidget(3, self._feed_settings_strip)
        self._feed_settings_strip.hide()
        self.feed_search = QLineEdit()
        self.feed_search.setPlaceholderText(tr('Podcastreihen durchsuchen…'))
        self.feed_search.setFixedHeight(32)
        self.feed_search.textChanged.connect(self._filter_feeds)
        # BrowserPane exposes its content layout via the list's parent.
        self._feed_list.parentWidget().layout().insertWidget(0, self.feed_search)
        self.delete_feed_shortcut = QShortcut(QKeySequence(Qt.Key.Key_Delete), self._feed_list)
        self.delete_feed_shortcut.setContext(Qt.ShortcutContext.WidgetWithChildrenShortcut)
        self.delete_feed_shortcut.activated.connect(self.delete_current_feed)
        self.set_device("", "")

    def _set_status(self, text, timeout_ms=5000):
        super()._set_status(text, timeout_ms)
        window = self.window()
        if hasattr(window, "statusBar"):
            window.statusBar().showMessage(text, timeout_ms)

    def _on_refresh_all(self):
        """Keep browsing while fetching all PC subscriptions, at most four at once."""
        if self._refreshing or not self._store:
            return
        feeds = self._store.get_feeds()
        if not feeds:
            self._set_status(tr("No subscriptions to refresh"))
            return
        self._refreshing = True
        self._feed_refresh_cancelled = False
        self._feed_refresh_pending = []
        self._feed_refresh_refs = [(feed.feed_url, feed.title) for feed in feeds]
        self._feed_refresh_queue = deque(range(len(feeds)))
        self._feed_refresh_done = self._feed_refresh_added = 0
        self._feed_refresh_errors = []
        self._refresh_btn.setEnabled(False)
        self.feed_refresh_state_changed.emit(True)
        self._pump_feed_refresh()

    def _pump_feed_refresh(self):
        from iopenpod.podcasts.feed_parser import fetch_feed

        from .podcastJobs import PodcastJob

        while self._feed_refresh_queue and len(self._feed_refresh_jobs) < 4 and not self._feed_refresh_cancelled:
            key = self._feed_refresh_queue.popleft()
            job = PodcastJob(key, fetch_feed, self._feed_refresh_refs[key][0])
            job.signals.completed.connect(self._feed_refresh_finished)
            self._feed_refresh_jobs[key] = job
            self._refresh_pool.start(job)
        if self._feed_refresh_jobs:
            self._set_status(tr("Feeds aktualisieren: {done} von {total}", done=self._feed_refresh_done,
                                total=len(self._feed_refresh_refs)), timeout_ms=0)
            return
        self._flush_feed_refresh()
        self._refreshing = False
        self._refresh_btn.setEnabled(True)
        self.feed_refresh_state_changed.emit(False)
        if self._feed_refresh_cancelled:
            return
        self.reconcile_ipod_statuses()
        self._refresh_feed_list()
        self._refresh_filter()
        self._set_status(tr("{count} Feeds aktualisiert · {errors} Fehler", count=self._feed_refresh_added,
                            errors=len(self._feed_refresh_errors)), timeout_ms=10000)
        if self._feed_refresh_errors:
            self._set_action_status("\n".join(self._feed_refresh_errors), timeout_ms=15000)

    def _flush_feed_refresh(self):
        from iopenpod.podcasts.feed_parser import merge_fetched_feed

        pending, self._feed_refresh_pending = self._feed_refresh_pending, []
        updates = []
        for fetched in pending:
            current = self._store.get_feed(fetched.feed_url)
            if current is not None:
                updates.append(merge_fetched_feed(current, fetched))
        if not updates:
            return
        if not self._persist_subscription_change(tr("Alle Feeds aktualisieren"), lambda: self._store.update_feeds(updates)):
            self._feed_refresh_cancelled = True
            self._feed_refresh_queue.clear()
            return
        self._feed_refresh_added += len(updates)
        for feed in updates:
            self._mark_feed_refreshed(feed.feed_url)

    @pyqtSlot(int, object, object)
    def _feed_refresh_finished(self, key, result, error):
        self._feed_refresh_jobs.pop(key, None)
        self._feed_refresh_done += 1
        if not self._feed_refresh_cancelled:
            if error is not None:
                _, title = self._feed_refresh_refs[key]
                self._feed_refresh_errors.append(f"{title}: {error}")
            else:
                self._feed_refresh_pending.append(result)
            if len(self._feed_refresh_pending) >= 4 or not self._feed_refresh_jobs:
                self._flush_feed_refresh()
        self._pump_feed_refresh()

    def show_presentation(self, mode):
        self._presentation = mode
        self.latest_period.setVisible(mode == "latest")
        self.unplayed.setChecked(False)
        self._show_combined_feed()

    def _combined_episode_refs(self):
        refs = super()._combined_episode_refs()
        if self._presentation == "latest":
            days = self.latest_period.currentData() if hasattr(self, "latest_period") else 7
            if days:
                cutoff = time.time() - days * 86400
                refs = [(feed, episode) for feed, episode in refs if (episode.pub_date or 0) >= cutoff]
        if hasattr(self, "unplayed") and self.unplayed.isChecked():
            refs = [(feed, episode) for feed, episode in refs if not _episode_is_listened(episode)]
        return refs

    def _show_episodes(self, feed):
        if feed is not None:
            self._presentation = "series"
            if hasattr(self, "latest_period"):
                self.latest_period.hide()
        super()._show_episodes(feed)
        if feed is not None and hasattr(self, "podcast_tree"):
            for index in range(self.podcast_tree.topLevelItemCount()):
                self.podcast_tree.topLevelItem(index).setExpanded(True)

    def _show_episode_empty(self, title, message):
        self._feed_header.hide()
        self.column_header.hide()
        self._update_presentation_buttons()
        if self._presentation == "latest" and self.latest_period.currentData() == 0:
            title = tr("Keine Folgen vorhanden")
            message = tr("Podcasts aktualisieren oder eine neue Reihe abonnieren.")
        elif self._presentation == "latest":
            title = tr("Keine neuen Folgen in diesem Zeitraum")
            message = "Zeitraum erweitern oder die abonnierten Podcasts aktualisieren."
        super()._show_episode_empty(title, message)

    def _show_episode_content(self):
        super()._show_episode_content()
        self._feed_header.hide()
        self.column_header.hide()
        self._update_presentation_buttons()
        if hasattr(self, "podcast_tree") and self._presentation == "series":
            self._episode_stack.setCurrentWidget(self.podcast_tree)

    def _update_presentation_buttons(self):
        if not hasattr(self, "presentation_buttons"):
            return
        for mode, button in self.presentation_buttons.items():
            button.setChecked(mode == self._presentation)
            if getattr(self, "_presentation_style", None) != self._presentation:
                button.setStyleSheet(button_css("primary" if mode == self._presentation else "secondary", "md"))
        self._presentation_style = self._presentation

    def selected_episode_rows(self):
        if self._presentation == "series":
            return self.podcast_tree.selected_rows()
        return [self._episode_dicts[index] for index in self._episode_list.selected_rows()]

    def play_episode_row(self, row):
        episode = self._episode_by_guid.get(row.get("_ep_key"))
        if episode and episode.downloaded_path and Path(episode.downloaded_path).is_file():
            feed = self._episode_feed_by_key.get(row.get("_ep_key"))
            data = dict(row, _path=episode.downloaded_path, media_type=4,
                        Artist=getattr(feed, "author", ""), Album=getattr(feed, "title", ""))
            self.window()._onLocalPlaybackRequested([data], 0)
        else:
            self._set_status(tr('Diese Folge bitte zuerst herunterladen.'))

    def play_episode_index(self, index):
        if 0 <= index < len(self._episode_dicts):
            self.play_episode_row(self._episode_dicts[index])

    def record_completed_play(self, path):
        from iopenpod.application.local_index import MediaIndex
        path_key = MediaIndex.key(path)
        for feed in self._store.get_feeds():
            for episode in feed.episodes:
                if episode.downloaded_path and MediaIndex.key(episode.downloaded_path) == path_key:
                    episode.play_count += 1
                    episode.last_played = int(time.time())
                    episode.listened_override = None
                    self._persist_subscription_change("Hörstatus speichern", lambda feed=feed, episode=episode: self._store.save_listening_state([(feed, episode)]))
                    self._refresh_filter()
                    self._refresh_feed_list()
                    return

    def download_selected(self):
        for row in self.selected_episode_rows():
            key = row.get("_ep_key")
            episode, feed = self._episode_by_guid.get(key), self._episode_feed_by_key.get(key)
            if episode and feed:
                self._start_download(feed, episode)

    def transfer_episode_rows(self, rows, *, whole_show=False):
        refs = []
        for row in rows:
            key = row.get("_ep_key")
            episode, feed = self._episode_by_guid.get(key), self._episode_feed_by_key.get(key)
            if episode and feed:
                refs.append((0, episode, feed))
        if refs:
            self._add_to_ipod_refs(refs, immediate=not whole_show)

    def _on_episode_context_menu(self, pos):
        from .nativeMenu import NativeMenu
        row = self._episode_list.table.rowAt(pos.y())
        if row < 0:
            return
        if row not in self._episode_list.selected_rows():
            self._episode_list.clear_selection()
            self._episode_list.select_row(row)
        rows = self.selected_episode_rows()
        menu = NativeMenu(self)
        menu.addAction(tr("Folgen laden"), self.download_selected).setEnabled(any(r.get("_can_download") for r in rows))
        menu.addAction(tr("Auf den iPod"), lambda: self.transfer_episode_rows(rows)).setEnabled(bool(self._ipod_path))
        menu.addSeparator()
        menu.addAction(tr("Download entfernen…"), lambda: self.delete_episode_rows(rows)).setEnabled(any(r.get("_has_download") for r in rows))
        menu.addAction(tr("Als gehört markieren"), lambda: self._mark_tree_listened(rows, True))
        menu.addAction(tr("Als ungehört markieren"), lambda: self._mark_tree_listened(rows, False))
        menu.exec(self._episode_list.table.viewport().mapToGlobal(pos))

    def unsubscribe_selected(self):
        feeds = {}
        for row in self.selected_episode_rows():
            feed = self._episode_feed_by_key.get(row.get("_ep_key"))
            if feed:
                feeds[feed.feed_url] = feed
        if not feeds and self._selected_feed:
            feeds[self._selected_feed.feed_url] = self._selected_feed
        from .mediaActions import confirm_delete
        if confirm_delete(self, [feed.title for feed in feeds.values()], tr("Abonnements beenden. Geladene Dateien und der iPod bleiben erhalten.")):
            for feed in feeds.values():
                if not self._persist_subscription_change(tr("Abonnement beenden"), lambda feed=feed: self._store.remove_feed(feed.feed_url)):
                    break
            self._selected_feed = None
            self._refresh_feed_list()
            self._show_combined_feed()

    def _mark_tree_listened(self, rows, listened):
        refs = []
        for row in rows:
            key = row.get("_ep_key")
            episode, feed = self._episode_by_guid.get(key), self._episode_feed_by_key.get(key)
            if episode and feed:
                refs.append((0, episode, feed))
        self._set_listened_refs(refs, listened)

    def delete_episode_rows(self, rows):
        from .mediaActions import confirm_delete, trash_files
        episodes = [self._episode_by_guid.get(row.get("_ep_key")) for row in rows]
        episodes = [episode for episode in episodes if episode and episode.downloaded_path]
        if not confirm_delete(self, [episode.title for episode in episodes], "Die lokalen Downloads werden in den Papierkorb verschoben. Abonnements und iPod bleiben unverändert; die Folgen können erneut geladen werden."):
            return
        removed = trash_files(self, [episode.downloaded_path for episode in episodes])
        for episode in episodes:
            if episode.downloaded_path in removed:
                episode.downloaded_path = ""
                episode.status = STATUS_ON_IPOD if episode.ipod_db_track_id else STATUS_NOT_DOWNLOADED
        self._persist_subscription_change("Downloads entfernen", self._store.save)
        self._refresh_filter()

    def _remove_download_refs(self, episode_refs):
        from .podcastBrowser import _episode_key
        self.delete_episode_rows([{"_ep_key": _episode_key(feed, episode)} for _, episode, feed in episode_refs])

    def _remove_from_ipod_refs(self, episode_refs):
        ids = {episode.ipod_db_track_id for _, episode, _ in episode_refs if episode.ipod_db_track_id}
        window = self.window()
        if ids and hasattr(window, "_onRemoveFromIpod"):
            tracks = [track for track in self._current_ipod_tracks() or [] if track.get("db_track_id", track.get("db_id")) in ids]
            window._onRemoveFromIpod(tracks)

    def delete_current_feed(self):
        item = self._feed_list.currentItem()
        feed = self._store.get_feed(item.data(Qt.ItemDataRole.UserRole)) if item else None
        if feed:
            self._unsubscribe_feed(feed)

    def _unsubscribe_feed(self, feed):
        from .mediaActions import confirm_delete
        if confirm_delete(self, [feed.title], "Das Podcast-Abonnement auf dem PC entfernen. Bereits geladene Dateien und der iPod bleiben unverändert."):
            super()._unsubscribe_feed(feed)

    def delete_selected(self):
        if self._presentation != "series":
            self.delete_episode_rows(self.selected_episode_rows())
            return
        parents = [item for item in self.podcast_tree.selectedItems() if item.parent() is None]
        if not parents:
            self.delete_episode_rows(self.selected_episode_rows())
            return
        from .mediaActions import confirm_delete
        feeds = [self._store.get_feed(item.data(0, Qt.ItemDataRole.UserRole)["_group_key"]) for item in parents]
        feeds = [feed for feed in feeds if feed]
        if confirm_delete(self, [feed.title for feed in feeds], "Die ausgewählten Podcast-Abonnements auf dem PC entfernen. Geladene Dateien und der iPod bleiben unverändert."):
            for feed in feeds:
                if not self._persist_subscription_change("Podcast entfernen", lambda feed=feed: self._store.remove_feed(feed.feed_url)):
                    break
            self._selected_feed = None
            self._refresh_feed_list()
            self._show_combined_feed()

    def set_device(self, serial: str, ipod_path: str) -> None:
        changed = (self._device_serial, self._ipod_path) != (serial, ipod_path)
        self._device_serial, self._ipod_path = serial, ipod_path
        if self._store is None:
            settings = self._settings_service.get_global_settings()
            self._store = LocalSubscriptionStore(settings.transcode_cache_dir)
            try:
                self._store.load()
            except Exception as exc:
                QMessageBox.critical(self, tr('Lokale Podcasts konnten nicht geladen werden'), str(exc))
                self._store = None
                self.setEnabled(False)
                return
            # The full catalog is persisted locally; tab changes need no RSS I/O.
            self._session_refreshed = {feed.feed_url for feed in self._store.get_feeds()}
            self._refresh_feed_list()
        self._sync_btn.setEnabled(bool(ipod_path))
        if changed:
            if ipod_path:
                try:
                    self._store.import_device_once(ipod_path, serial if serial and serial != "_default" else ipod_path)
                except Exception as exc:
                    self._set_action_status(tr('Bisherige Geräte-Abos konnten nicht übernommen werden: {v0}', v0=exc))
            for feed in self._store.get_feeds():
                for episode in feed.episodes:
                    episode.ipod_db_track_id = 0
                    if episode.status == STATUS_ON_IPOD:
                        episode.status = STATUS_DOWNLOADED if episode.downloaded_path and Path(episode.downloaded_path).is_file() else STATUS_NOT_DOWNLOADED
            if ipod_path:
                self.reconcile_ipod_statuses()
            self.refresh_episodes()

    def clear(self) -> None:
        # A disconnect must not erase the host's library or interrupt downloads.
        self.set_device("", "")

    def cancel_downloads(self):
        self._feed_refresh_cancelled = True
        if self._refreshing:
            self._feed_refresh_queue.clear()
            self._feed_refresh_pending.clear()
        for key, job in self._downloads.items():
            job.token.event.set()
            self._download_records[key]["status"] = "Wird abgebrochen…"
            self.downloads_dialog.update_record(key, self._download_records[key])

    def download_action(self, key):
        if key in self._downloads:
            self._downloads[key].token.event.set()
            self._download_records[key]["status"] = "Wird abgebrochen…"
            self.downloads_dialog.update_record(key, self._download_records[key])
            return
        feed = self._store.get_feed(key[0])
        episode = next((item for item in feed.episodes if item.guid == key[1]), None) if feed else None
        if episode is not None:
            self._start_download(feed, episode)

    def _download_progress(self, key, done, total):
        record = self._download_records[key]
        record.update(done=done, total=total)
        job = self._downloads.get(key)
        if job is not None and not job.token.is_cancelled():
            record["status"] = "Wird geladen…"
        self.downloads_dialog.update_record(key, record)
        for row in self._episode_dicts:
            episode = self._episode_by_guid.get(row.get("_ep_key"))
            feed = self._episode_feed_by_key.get(row.get("_ep_key"))
            if episode and feed and (feed.feed_url, episode.guid) == key:
                row["_download_progress"] = (done, total)
                self.podcast_tree.update_progress(row["_ep_key"], done, total)
                for card in self._episode_list._visible_widgets.values():
                    if card._row_key == row["_ep_key"]:
                        card.set_download_progress(done, total, True)
                break

    def import_subscriptions(self):
        from .subscriptionImport import SubscriptionImport
        path, _ = QFileDialog.getOpenFileName(self, tr('Podcast-Abos aus iTunes oder OPML importieren'), "",
                                             "iTunes / OPML (*.itl *.xml *.opml);;iTunes Library (*.itl);;XML / OPML (*.xml *.opml);;All files (*)")
        if path:
            SubscriptionImport(self, path).exec()

    def choose_download_folder(self):
        directory = QFileDialog.getExistingDirectory(self, tr('Ablageort für neue Podcast-Downloads'), str(self._store.download_cache_root))
        if directory:
            self._persist_subscription_change("Downloadordner speichern", lambda: self._store.change_download_directory(directory))
            self.download_folder.setToolTip(str(self._store.download_cache_root))

    def _persist_subscription_change(self, action, operation):
        try:
            operation()
            return True
        except Exception as exc:
            try:
                self._store.load()
                self._refresh_feed_list()
                self._refresh_filter()
            except Exception:
                self.setEnabled(False)
            QMessageBox.critical(self, tr('Lokale Podcasts nicht gespeichert'), f"{action}: {exc}")
            return False

    def _refresh_filter(self):
        if self._showing_combined_feed:
            self._show_combined_feed()
        else:
            self._show_episodes(self._selected_feed)

    def _set_episode_rows(self, rows, columns):
        if self._store:
            self._update_feed_summaries()
        if self._presentation == "latest" and self._showing_combined_feed:
            days = self.latest_period.currentData() if hasattr(self, "latest_period") else 7
            if days:
                cutoff = time.time() - days * 86400
                rows[:] = [row for row in rows if row.get("date_added", 0) >= cutoff]
            rows.sort(key=lambda row: row.get("date_added", 0) or 0, reverse=True)
        if hasattr(self, "unplayed") and self.unplayed.isChecked():
            rows[:] = [row for row in rows if not row.get("_was_listened")]
        for row in rows:
            row["_latest_feed"] = self._presentation == "latest"
            row["_can_add_to_ipod"] = bool(self._ipod_path) and row.get("_can_add_to_ipod", False)
            episode = self._episode_by_guid.get(row.get("_ep_key"))
            feed = self._episode_feed_by_key.get(row.get("_ep_key"))
            row["_feed_url"] = feed.feed_url if feed else ""
            row["_podcast_artwork_source"] = self._feed_artwork_source(feed) if feed else ""
            row["_downloaded_path"] = episode.downloaded_path if episode else ""
            row["_has_download"] = bool(episode and episode.downloaded_path and Path(episode.downloaded_path).is_file())
            row["_can_download"] = bool(episode and episode.audio_url and not row["_has_download"] and episode.status != STATUS_DOWNLOADING)
            record = self._download_records.get((feed.feed_url, episode.guid)) if feed and episode else None
            if record and (feed.feed_url, episode.guid) in self._downloads:
                row["_download_progress"] = (record["done"], record["total"])
        super()._set_episode_rows(rows, columns)
        if hasattr(self, "podcast_tree") and self._presentation == "series":
            feeds = [self._selected_feed] if self._selected_feed else self._store.get_feeds() if self._store else []
            self.podcast_tree.set_rows(rows, [(feed.feed_url, feed.title) for feed in feeds])
            from .podcastBrowser import _artwork_cache
            from .podcastShowDelegate import SHOW_ROLE
            for feed in feeds:
                group = self.podcast_tree.groups.get(feed.feed_url)
                if group is not None:
                    group.setData(0, SHOW_ROLE, self._feed_summary(feed))
                    group.setSizeHint(0, QSize(0, 76 if feed.description else 60))
                source = self._feed_artwork_source(feed)
                self.podcast_tree.set_group_artwork(feed.feed_url, _artwork_cache.get(source) or self._artwork_placeholder_pixmap(40))
                if source:
                    self._request_artwork(source, self._update_show_artwork)
            for row in rows:
                if "_download_progress" in row:
                    self.podcast_tree.update_progress(row["_ep_key"], *row["_download_progress"])

    def _refresh_feed_list(self):
        super()._refresh_feed_list()
        self._update_feed_summaries()
        self._filter_feeds()

    def _update_feed_summaries(self):
        if not self._store:
            return
        from .podcastShowDelegate import SHOW_ROLE, publication_label
        for index in range(self._feed_list.count()):
            item = self._feed_list.item(index)
            feed = self._store.get_feed(item.data(Qt.ItemDataRole.UserRole))
            if feed:
                summary = self._feed_summary(feed)
                item.setText(feed.title)
                item.setData(SHOW_ROLE, summary)
                item.setToolTip(f"{feed.title}\n{publication_label(summary['published'])}\n{summary['count_label']}")
                item.setSizeHint(QSize(0, 76 if feed.description else 60))
            else:
                item.setHidden(True)

    def _feed_summary(self, feed):
        mode = self._settings_service.get_global_settings().podsync_podcast_badge
        if mode == "not_transferred":
            count = sum(not episode.ipod_db_track_id for episode in feed.episodes) if self._ipod_path and self._current_ipod_tracks() is not None else None
            label = tr("{count} noch nicht auf diesem iPod", count=count) if count is not None else tr("Für den Gerätezähler einen iPod verbinden")
        else:
            count = sum(not _episode_is_listened(episode) for episode in feed.episodes)
            label = tr("{count} ungehörte Folgen", count=count)
        return {"title": feed.title, "description": feed.description, "published": max((episode.pub_date or 0 for episode in feed.episodes), default=0), "count": count, "count_label": label}

    def _update_show_artwork(self, source, pixmap):
        if self._store and hasattr(self, "podcast_tree"):
            for feed in self._store.get_feeds():
                if self._feed_artwork_source(feed) == source:
                    self.podcast_tree.set_group_artwork(feed.feed_url, pixmap)

    def _filter_feeds(self):
        query = self.feed_search.text().casefold() if hasattr(self, "feed_search") else ""
        for index in range(self._feed_list.count()):
            item = self._feed_list.item(index)
            item.setHidden(not self._store.get_feed(item.data(Qt.ItemDataRole.UserRole)) or query not in item.text().casefold())

    def open_episode_show(self, row):
        ref = self._episode_ref_at_row(row)
        if ref is None:
            return
        feed = ref[2]
        for index in range(self._feed_list.count()):
            if self._feed_list.item(index).data(Qt.ItemDataRole.UserRole) == feed.feed_url:
                self._feed_list.setCurrentRow(index)
                break

    def download_episode_row(self, row):
        ref = self._episode_ref_at_row(row)
        if ref is None:
            return
        _, episode, feed = ref
        self._start_download(feed, episode)

    def _start_download(self, feed, episode):
        key = (feed.feed_url, episode.guid)
        if key in self._downloads or (episode.downloaded_path and Path(episode.downloaded_path).is_file()):
            return
        from .localDownloads import DownloadJob
        destination = Path(self._store.feed_dir(feed))
        if self._ipod_path and destination.resolve().is_relative_to(Path(self._ipod_path).resolve()):
            QMessageBox.warning(self, tr('Lokalen Downloadordner wählen'), tr('Der Downloadordner liegt auf dem angeschlossenen iPod. Bitte einen Ordner auf dem PC wählen; die Übertragung erfolgt anschließend über die iPod-Kategorie Podcasts.'))
            return

        original = episode.status
        work_episode = copy.deepcopy(episode)
        episode.status = STATUS_DOWNLOADING
        worker = DownloadJob(key, work_episode, str(destination))
        self._downloads[key] = worker
        self._download_records[key] = {"title": f"{feed.title} / {episode.title}", "status": "Wartet…", "done": 0, "total": 0}
        self.downloads_dialog.update_record(key, self._download_records[key])

        def finished(path):
            self._downloads.pop(key, None)
            # An unsubscribe during download must not silently subscribe again.
            current = self._store.get_feed(feed.feed_url)
            if current:
                target = next((item for item in current.episodes if item.guid == episode.guid), None)
                if target:
                    target.downloaded_path = path
                    target.status = STATUS_ON_IPOD if target.ipod_db_track_id else STATUS_DOWNLOADED
                    if not self._persist_subscription_change("Download speichern", lambda: self._store.update_feed(current)):
                        self._download_records[key]["status"] = "Datei geladen, Katalog konnte nicht gespeichert werden"
                        self.downloads_dialog.update_record(key, self._download_records[key])
                        self._refresh_filter()
                        return
            self._download_records[key]["status"] = "Geladen"
            self.downloads_dialog.update_record(key, self._download_records[key])
            self._refresh_filter()

        def failed(error):
            self._downloads.pop(key, None)
            episode.status = original
            current = self._store.get_feed(feed.feed_url)
            target = next((item for item in current.episodes if item.guid == episode.guid), None) if current else None
            if target is not None:
                target.status = STATUS_ON_IPOD if target.ipod_db_track_id else STATUS_DOWNLOADED if target.downloaded_path and Path(target.downloaded_path).is_file() else STATUS_NOT_DOWNLOADED
            self._download_records[key]["status"] = error
            self.downloads_dialog.update_record(key, self._download_records[key])
            self._set_action_status(tr('Download: {v0}', v0=error))
            self._refresh_filter()

        worker.signals.progress.connect(self._download_progress)
        worker.signals.completed.connect(lambda key, path, error: failed(error) if error else finished(path))
        self._download_pool.start(worker)
        self._refresh_filter()
