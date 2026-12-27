// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/desktop/library.hpp"
#include "deintunes/ipod/artwork_database.hpp"
#include "deintunes/ipod/photo_database.hpp"
#include "deintunes/ipod/prefs_plist.hpp"
#include "podcast_catalog.hpp"
#include "podcast_feed_settings.hpp"
#include "podcast_model.hpp"
#include "podcast_tree_model.hpp"
#include "storage_trim.hpp"
#include "track_editor.hpp"
#include "library_sync.hpp"
#include "library_sync_exec.hpp"
#include "sync_playlist_planner.hpp"
#include "tag_normalizer.hpp"
#include "settings_store.hpp"
#include "sidebar.hpp"
#include "sync_policy.hpp"
#include "transfer.hpp"
#include <QAbstractTableModel>
#include <QCache>
#include <QJsonObject>
#include <QMainWindow>
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <QThreadPool>
#include <QTimer>
#include <QTranslator>
#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stop_token>
#include <thread>
#include <unordered_map>
#include <utility>

class QLineEdit;
class QComboBox;
class QCheckBox;
class QCloseEvent;
class QSpinBox;
class QFrame;
class QIcon;
class QTableView;
class QTreeView;
class QProgressBar;
class QAction;
class QActionGroup;
class QLabel;
class QPushButton;
class QStackedWidget;
class QMenu;
class QMenuBar;
class QBoxLayout;
class QTableWidget;
class QScrollArea;
class QListWidget;
class QListView;
class QSortFilterProxyModel;

namespace deintunes::desktop::qt {
// Pages of the right-hand stack (DESKTOP-PLAN.md §2a). The reference keeps
// index 0 as its start page (app.py:553/745); the port's start page is the
// device view, the library and podcast pages exist, and the three pages whose
// feature is not ported yet stay visible but disabled.
inline constexpr int kPageDevice = 0;
inline constexpr int kPageLibrary = 1;
inline constexpr int kPagePodcasts = 2;
inline constexpr int kPageSync = 3;
inline constexpr int kPagePhotos = 4;
inline constexpr int kPageSettings = 5;
// The seven media categories of both source trees (podsyncShell.py:71-73).
inline constexpr int kMediaCategoryCount = 7;
class LocalPlayer;
class LibraryGroupModel;
class AlbumHeader;
class PlaybackQueueModel;
class PlaybackJournal;
class PlaybackStore;
class TrackModel final : public QAbstractTableModel {
public:
    // gui/widgets/MBListView.py:563-587 gives every media type its own column set; the
    // labels and the order are the template's. A column whose data the snapshot does
    // not carry is left out instead of showing an empty value.
    enum class Content { music, podcast, audiobook, video, playlist };
    enum class Column { artwork, position, title, artist, album, genre, year, length, media_type,
                        date_released, date_added };
    struct ColumnInfo {
        Column column;
        const char* german;
        const char* english;
        const char* key; // settings key of `track_list_columns_by_content`
        bool numeric;
    };
    explicit TrackModel(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    Qt::DropActions supportedDragActions() const override { return Qt::CopyAction; }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    void sort(int column, Qt::SortOrder order) override;
    void replace(std::shared_ptr<const LibrarySnapshot> snapshot, std::shared_ptr<const std::vector<std::size_t>> rows);
    // One source row per occurrence, even if a playlist repeats a recording.
    void setLocalPlaylist(const QJsonObject& payload);
    void clearLocalPlaylist();
    std::pair<qsizetype, qsizetype> localPlaylistPosition(int row) const;
    void language(bool english);
    // Picks the template's column set for the content the window shows.
    void content(Content value);
    Content content() const { return content_; }
    // settings.json `show_art_in_tracklist` (MBListView.py:634-649): the list shows a
    // 32-px thumbnail in front of the fields instead of a pane beside the table.
    void setArtwork(bool enabled);
    bool artwork() const { return artwork_; }
    const std::vector<ColumnInfo>& columns() const { return columns_; }
    // Column index of a field in the visible set; -1 when the content hides it. The
    // artwork column shifts every field, so no caller may hard-code an index.
    int columnOf(Column column) const;
    const LibraryTrack* track(int row) const;
    bool matchesLibrarySearch(int row, std::u32string_view folded_query) const;
    std::shared_ptr<const LibraryTrack> retainTrack(int row) const;
    std::function<void(TrackSort, Qt::SortOrder)> requestSort;
    std::function<QIcon(const LibraryTrack&)> artwork_for;
private:
    // Builds the visible column list from the content set and the artwork switch.
    void rebuildColumns();
    bool english_ = false;
    bool artwork_ = false;
    Content content_ = Content::music;
    std::vector<ColumnInfo> columns_;
    std::shared_ptr<const LibrarySnapshot> snapshot_;
    std::shared_ptr<const std::vector<std::size_t>> rows_;
    std::shared_ptr<const std::vector<std::size_t>> playlist_base_;
    std::unordered_map<std::string, std::size_t> playlist_index_;
    QJsonObject playlist_payload_;
    // Original offsets into local_paths and itunes_members. Either can be absent.
    std::vector<std::pair<qsizetype, qsizetype>> playlist_positions_;
};
class SourceModel final : public QAbstractItemModel {
public:
    explicit SourceModel(QObject* parent = nullptr);
    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& index) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& = {}) const override { return 2; }
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    void replace(std::shared_ptr<const LibrarySnapshot> snapshot);
    void language(bool english);
    LibraryFilter filter(const QModelIndex& index) const;
    QModelIndex indexForFilter(const LibraryFilter& filter) const;
private:
    bool english_ = false;
    std::shared_ptr<const LibrarySnapshot> snapshot_;
    std::vector<std::size_t> playlists_;
    std::array<std::size_t, 7> counts_{};
};
class Window final : public QMainWindow {
public:
    explicit Window(bool english = false);
    ~Window() override;
    void openDatabase(const QString& path);
    // Attach a picked iPod without opening its index over the current library.
    void selectDeviceDatabase(const QString& path);
    void openHostIndex(const QString& path, std::string configuration = {});
    // Imports `folder` into the PC media index on a worker thread and opens the
    // resulting collection. The menu action only picks the folder.
    void importFolder(const QString& folder);
    // Adds the folder to `media_folders` once (settings_schema.py:214-215), so the
    // next start reopens its index (local_index.py:69-74).
    void rememberMusicFolder(const QString& folder);
    // "Dateien zur Mediathek hinzufügen…": the picked files join the collection
    // of their own folder (podsyncHeader.py:43).
    void importFiles(const QStringList& files);
    void importItunesLibrary(const QString& file, bool podcasts_only = false);
    void locateItunesMusic();
    // Both import entries share one worker: an empty file list means the folder
    // is scanned, a list means those files are added to their folder's collection.
    void importSources(const QStringList& files, const QString& folder);
    bool importing() const { return import_running_; }
    bool busy() const { return busy_; }
    QString lastError() const { return last_error_; }
    // Multi-line device dashboard (model, identity, checksum scheme, database,
    // storage and library counts) built from read-only inspection.
    QString deviceSummary() const;
    TrackModel* trackModel() const { return tracks_; }
    // ── pages and sidebar (DESKTOP-PLAN.md §2a) ───────────────────────────
    // Page of the right-hand stack; setPage clamps like the reference
    // (app.py:1216) instead of failing on a shrinking stack.
    int currentPage() const;
    void setPage(int page);
    int pageCount() const;
    Sidebar* sidebar() const { return sidebar_; }
    void setEnglish(bool english);
    // 0 = system, 1 = light, 2 = dark. Applies the chosen palette and repaints.
    void applyTheme(int index);
    int themeIndex() const;
    // The library sync preview without a dialog: scans the configured folders,
    // compares them with the open device and returns the review. Read-only;
    // std::nullopt plus `error` when no preview can be built.
    std::optional<LibrarySyncOutcome> librarySyncPreview(QString* error = nullptr);
    // The full sync dialog (sync_plan.hpp): music mode, podcast mode, folder
    // list and the mode explanation. Saves the policy and the folders, records
    // the session baseline for "session" folders and refreshes the sync rows.
    bool showSyncSettingsDialog(QString* error = nullptr);
    // Applies an approved review: removals through the guarded commit, then the
    // additions through the transfer controller (one database write, backup
    // included). Runs the removals synchronously and leaves the copy to the
    // worker; returns false and fills `error` when nothing can start.
    bool applyLibrarySync(const LibrarySyncActions& actions, QString* error = nullptr);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    // settings_schema.py:271-272: the size of the window is stored on the way out, so
    // the next start opens it like this one.
    void closeEvent(QCloseEvent* event) override;
private:
    QString text(const char* german, const char* english) const;
    // Root of the device the *active* library belongs to; empty for a PC index.
    std::optional<std::filesystem::path> deviceRoot() const;
    // The same for a given snapshot: the device actions follow the active view, but
    // "open the iPod's category" must find the device even while a PC index is open.
    std::optional<std::filesystem::path> deviceRootOf(
        const std::shared_ptr<const LibrarySnapshot>& snapshot) const;
    void startTransfer(const QStringList& files, ipod::MediaKind kind, bool direct = false);
    QString transferDetail(const TransferProgress& progress) const;
    void transferSelection(std::vector<ipod::TransferSource> sources, bool episodes,
                           std::size_t missing, bool confirm);
    void beginTransferProgress(const QString& database, int files);
    void pollTransfer();
    // The strip above the pages: heading per stage, the file the run is copying and the
    // share it already has. `maximum` 0 means the size is unknown (busy bar).
    void showTransferPanel(const QString& heading, const QString& detail, int value,
                           int maximum);
    void hideTransferPanel();
    void chooseFile();
    void chooseHostIndex();
    // Port-only reset to the empty start: drops both sources, the podcast catalogue and
    // the device card. No menu entry - the reference has no close command
    // (podsyncHeader.py:36-48); the eject path calls it after the volume is gone.
    void closeDatabases();
    void activateSource(bool host, const QModelIndex& index);
    void submit(LibraryFilter filter);
    // playlistBrowser.py:1795-1815: the reference's playlist browser is a list panel of
    // every playlist beside the track list. The device page shows it for the playlists
    // category; a row opens that playlist's titles.
    void openDevicePlaylist(std::uint64_t id);
    void updateDevicePlaylists();
    void poll();
    void pollImport();
    struct ImportOutcome {
        bool ok = false;
        QString message, index;
        std::string configuration;
    };
    void setBusy(bool busy);
    void copySelection();
    void retranslate();
    void refreshThemeIcons();
    void updateHeading();
    // Only the heading label: the publish path also syncs the podcast catalogue, the
    // photo page and every text of the window; a filter change of the same source must
    // not repeat that (a search keystroke made the whole window flicker).
    void updateHeadingText();
    // localPlaylists.py:138-240: the navigation list of the PC browser shows the stored
    // playlists (authored in the app) and a pick filters the list to its members. The
    // reference's widget also carries its own heading with a "new" button; the port's
    // Datei > Neu entries create the playlists that appear here.
    void refreshLocalPlaylists(std::int64_t select_id = 0);
    void renameLocalPlaylist();
    void addFilesToLocalPlaylist();
    void applyLocalPlaylist();
    std::shared_ptr<const LibrarySnapshot> localPlaylistSource(bool include_archived = false);
    void inspectDevicePlaylist(bool edit);
    void copyLocalSmartPlaylistToDevice();
    std::optional<std::uint64_t> device_playlist_after_reload_;
    // The page's navigation pane shows the album/artist list and/or the playlists and
    // stays hidden while both are empty (localPlaylists.py:165).
    void updateLibraryNavigation();
    // Sidebar/pages: a sidebar category selects its page (app.py:1126-1134
    // _open_device_category/_select_library_category), the music and video
    // categories also commit their media type to the open library.
    void showCategory(int category);
    // Re-applies the current page (clamped) and the selected category after a
    // rebuild (app.py:1216-1217).
    void applyPageState();
    // Fills the device card of the sidebar from the loaded library
    // (app.py:1456-1487 onDataReady).
    void updateSidebarInfo();
    void updateDeviceLabel();
    void publishBackgroundDevice(std::shared_ptr<const LibrarySnapshot> device);
    // ── Podcast catalogue of the open device ─────────────────────────────
    // Loads the subscriptions of the current device (or closes them for a PC
    // index), fills both tables and enables the actions that need a selection.
    void syncPodcasts();
    // Opens the catalogue of one surface: the right sidebar row shows the iPod's
    // subscriptions, the left pane row the PC's (sidebar.py:1062, podsyncHeader.py:70).
    void openPodcasts(bool device_source);
    // Artwork of one show: decoded once per file and cached; empty when the feed has
    // no artwork file (podcastTree.py:188-194 puts the picture on the show row).
    QIcon podcastIcon(const PodcastFeed& feed);
    void refreshPodcastViews(bool library_files_changed = false);
    // The podcast page without subscriptions: it names the empty catalogue and offers
    // "Podcast abonnieren…" and the import of an OPML/iTunes subscription file.
    void updatePodcastEmptyState();
    QWidget* createPodcastEmptyState(QWidget* parent);
    // Loads one show's episodes into the dock's episode table and keeps a valid
    // current row. Shared by the full refresh and a pick in the page tree.
    void applyPodcastFeedSelection(int feed_row);
    // Enables the actions that need a feed or an episode selection.
    void updatePodcastActions();
    // The page's grouped tree: reopens the shows that were expanded before the
    // refresh (PodcastTree.set_rows keeps its expansion the same way).
    void restorePodcastTreeExpansion(const std::set<int>& feed_rows);
    // A picked tree row drives the dock's two tables, so every existing action
    // keeps working from the new view.
    void selectPodcastTreeRow(const QModelIndex& index);
    // Chooses one of the three page views and hides the table columns the card
    // layout of "Ungespielt" replaces with the row itself.
    void setPodcastPresentation(PodcastPresentation mode);
    // The library pane has two faces: the "Auf diesem PC" categories and the
    // subscription overview the Podcasts row opens (localPodcastBrowser.py lists the
    // shows beside the episode list). "↩ Bibliotheksübersicht" returns to the first.
    void showPodcastPane();
    void showLibraryCategoriesPane();
    // Fills the pane's show list from the open catalogue; the picked row survives a
    // refresh.
    void refreshPodcastShowList();
    // A pick in the pane list: the page shows that show, newest 50 episodes.
    void selectPodcastShow(int row);
    // Applies the pane's pick and the presentation to the page tree, expands the show
    // and toggles "mehr laden"/"alle Folgen laden".
    void syncPodcastPageMode();
    void updatePodcastLayout();
    void updatePodcastEpisodeButtons();
    // "Podcastreihen" / "Neueste Podcasts": one entry point for the View menu and the
    // two buttons of the page (podsyncHeader.py:201-202).
    void showPodcastSeries();
    void showPodcastLatest();
    // "Geladene Podcasts": the flat list of the episodes whose file is available.
    void showPodcastLoaded();
    void leavePodcastUnplayedView();
    // The range box of "Neueste Podcasts": 7/14/90/365 days, every episode or a custom
    // number of days.
    void applyPodcastLatestRange();

    void pollPodcasts();
    void subscribePodcast();
    // podsyncHeader.py:188 "Podcast-Abos importieren…": reads an OPML/iTunes XML
    // (subscription_import.py) and subscribes the new addresses one at a time, because
    // the catalogue runs one task at a time (subscriptionImport.py:66-140 shows one
    // status per row for the same reason).
    void importPodcastSubscriptions();
    void startNextPodcastImport();
    // One episode of the catalogue, addressed by feed and episode position. A show row
    // of the two podcast menus expands to its episodes (podcastTree.py:240-250
    // selected_rows), and those commands act on the rows under the cursor instead of
    // the dock's selection (podcastTree.py:206-219, localPodcastBrowser.py:304-320).
    using PodcastRow = PodcastEpisodeIndex;
    using PodcastKey = std::pair<std::string, std::string>; // feed URL, episode GUID (or audio URL)
    std::vector<PodcastRow> podcastRowsOfFeed(int feed_row) const;
    std::vector<PodcastRow> selectedPodcastEpisodes() const;
    bool canQueuePodcastDownloads() const;
    std::vector<PodcastRow> resolvePodcastDownloads(const std::vector<PodcastKey>& keys) const;
    void downloadPodcastRows(std::vector<PodcastRow> rows);
    void updatePodcastQueue(const PodcastProgress& progress);
    void clearPodcastQueue();
    // "Auf den iPod": one batch for every downloaded row, the same transfer the drop
    // and the Device menu use (podcastTree.py:211, podcastBrowser.py:3006-3025).
    void transferPodcastRows(std::vector<PodcastRow> rows, bool whole_show = false);
    // podcastTree.py:208 "Wiedergeben": a downloaded episode plays through the local
    // player, the same device the library list uses.
    void playPodcastEpisode(const PodcastRow& row);
    // podsyncHeader.py:196 "Downloads…": the list of downloaded episodes with removal,
    // and :197 "Download-Ordner" opens their folder.
    void showPodcastDownloads();
    void openPodcastDownloadFolder();
    // podsyncHeader.py:187 subscribes from the search dialog's hit, keeping the artwork
    // URL the search result carries (podcastSearchDialog.py:53).
    void subscribePodcastFromSearch(const QString& feed_url, const QString& artwork_url);
    // The episode commands both podcast menus share (podcastTree.py:207-215,
    // localPodcastBrowser.py:313-320): "Wiedergeben", "Folgen laden", "Auf den iPod",
    // "Download entfernen…", the listening marks and the show entries of the episode
    // menu (info, favorite, dislike, save, copy, podcast URL), enabled per row.
    // `feed_row` names the show a show row stands for, so a show without episodes
    // still offers its own entries.
    void addPodcastEpisodeActions(QMenu* menu, const std::vector<PodcastRow>& rows,
                                  int feed_row = -1, bool whole_show = false);
    // "Podcastinformationen…": author, feed URL, category, language and episode count
    // of one show in a read-only dialog.
    void showPodcastInformation(int feed_row);
    // "Folge speichern…" copies a downloaded episode to a place the user picks;
    // "Kopieren" and "Podcast-URL kopieren" fill the clipboard.
    void savePodcastEpisode(const PodcastRow& row);
    void copyPodcastEpisodeTitle(const PodcastRow& row);
    void copyPodcastFeedUrl(int feed_row);
    void queuePodcastChanges(const std::vector<PodcastRow>& rows, int action,
                             bool value = false);
    void refreshPodcastDownloads();
    void fillPodcastDownloadsTable(QTableWidget* table);
    // The visible selection of the library page goes to the mounted iPod; the kind
    // follows the rows (podcastDrag.py:21-28). The same startTransfer() the drop and
    // the Device menu use.
    void transferSelectedToDevice();
    void refreshPodcast();
    // "Alle Feeds aktualisieren" (podsyncHeader.py:176): one worker at a time,
    // the next subscription starts when the previous run finished.
    void refreshAllPodcasts();
    void downloadPodcast();
    void removePodcast();
    void addPodcastMembershipAction(QMenu* menu, int feed_row);
    void changeLocalPodcastMembership(const std::string& feed_url);
    // Edits the storage rules of the selected subscription (slots, fill mode,
    // clearing) and saves them on the device.
    void editPodcastSettings();
    // Fills both strips from the selected show and disables them without one
    // (podsyncHeader.py:249) - the strips save on every change.
    void updatePodcastFeedSettings();
    // Applies those rules: removes the tracks the plan drops and transfers the
    // already downloaded episodes it wants, after a confirmation.
    void applyPodcastSlots();
    // Sends the downloaded episode to the open device as a podcast track.
    void sendPodcastToDevice();
    // Takes over the state the device reports for the stored subscriptions.
    bool reconcilePodcasts();
    // Folds the device's Play Counts into its database and clears the file.
    void commitPlayCounts();
    // Removes the selected device tracks: plans one draft for the whole selection,
    // asks for consent and commits database plus payload files. Disabled without a
    // device or selection.
    void removeSelectedTracks();
    // The shared removal path behind the track list and the podcast page: one draft
    // for every id, one consent, one commit, then a reload of the device.
    void removeTracksFromDevice(const std::vector<std::uint32_t>& track_ids, const QString& what);
    // "Vom iPod entfernen…" of the podcast page (podcastTree.py:216-218): an episode
    // row removes itself, a show row removes every episode that sits on the device.
    void removeSelectedPodcastEpisodes();
    // "Titel bearbeiten…": the reference's track editor (trackEditorDialog.py).
    // The dialog writes one database draft; file tags stay out for now.
    void editSelectedTrack();
    // "Neu einlesen" of the library page: re-reads the open PC index
    // (localMusicBrowser.py:267).
    void rescanLibrary();
    // "Tags bearbeiten…": writes Titel/Interpret/Album/Genre into the selected local
    // file (localMusicBrowser.py:418-431 with the file-tag writer of jobs.py).
    void editLocalFileTags();
    bool showTrackEditor(std::uint32_t track_id);
    // "Auswahl löschen…" (podsyncHeader.py:296-311 delete_selection): the open
    // view decides — a device track is removed from the iPod, a PC track leaves
    // the library index. The files themselves stay.
    void deleteSelection();
    void updateDeviceActions();
    void updateNavigationSelection();
    // One bit per sidebar row (kSidebar*Category): the mounted iPod or the PC index
    // carries that kind. Rows without content stay visible but unclickable - the
    // template only gates them by an open device (sidebar.py:1165-1174).
    int sidebarCategoryMask() const;
    // Every menu re-derives its enablement when it opens
    // (podsyncHeader.py:125-126 refresh_menu_actions).
    void refreshMenuActions();
    // "● VERBUNDEN" / "● GETRENNT" of the header (podsyncHeader.py:313-317).
    void updateConnectionLabel();
    // "Auf diesem iPod" opens a device category through the source tree of the
    // device page (podsyncHeader.py:71 window._open_device_category).
    void openDeviceCategory(int category);
    // "Auf diesem PC" does the same for the saved PC index
    // (podsyncHeader.py:70 navigate(category) on the local library).
    void openLibraryCategory(int category);
    // Whether a row of "Auf diesem PC" can navigate right now. "Podcasts" needs the
    // PC catalogue only, every other row an open library index.
    bool localCategoryReady(int category) const;
    // "Protokollordner öffnen" (podsyncHeader.py:205-213): the log folder below
    // the reference data directory, or the configured one.
    void openLogFolder();
    // Writes the settings document and reports the outcome on the page.
    void commitSettings();
    // settings.json `show_art_in_tracklist`: the artwork column moves the fields, so a
    // change re-applies the stored widths (MBListView.py:663-676).
    void applyShowArtworkSetting();
    void updateTrackSortIndicators();
    // settings.json `podsync_quick_actions`: the compact episode card hides its
    // play/download button while the switch is off (podcastBrowser.py:676-678).
    void applyQuickActionsSetting();
    // Root of the device backups: settings.json `backup_dir`, else <data>/backups
    // (backup_manager.py:72-83).
    std::filesystem::path backupDirectory() const;
    // settings.json `max_backups`: keeps the newest snapshots of one device and removes
    // the rest (backupBrowser.py + settings_schema.py:282).
    void pruneDeviceBackups(const std::filesystem::path& device_folder);
    // Local playlists of the reference store (application/local_playlists.py):
    // "Neu ▸ Playlist…" creates a regular playlist, "Playlist löschen…" removes
    // one after asking, "Intelligente Playlist…" and "Regeln bearbeiten…" open
    // the rule editor (playlist_rules_dialog.hpp).
    void createPlaylist();
    void createSmartPlaylist();
    void createSmartPlaylistFromPreset(const QString& preset);
    void editPlaylistRules();
    // The shared body of the three entries: opens the editor with `payload`
    // (empty for a new playlist) and stores the result.
    void openSmartPlaylistEditor(const QJsonObject& payload);
    void deletePlaylist();
    // "Zähler bei Podcastreihen" (podsyncHeader.py:208-214): sets the counter of
    // the subscription rows; the caller stores the choice.
    void applyPodcastBadge(const QString& mode);
    // "iPod auswählen…" (podsyncHeader.py:96 window.selectDevice): looks for a
    // mounted iPod and opens its database; nothing is written.
    void chooseDevice();
    // "Speicherverwaltung…" (podsyncHeader.py:100): read-only report of the
    // database files (databaseStorageBrowser.py).
    void showStorageManagement();
    // database_storage.py:170-244: every stored value of one truncatable field,
    // plus the byte limit that shortens them.
    void showStorageFieldInspection(std::uint32_t mhod_type);
    // database_storage.py:247-299 — writes one trimmed field as a guarded
    // database draft. The dialog above only prepares the plan.
    bool applyStorageTrim(std::uint32_t mhod_type, const StorageTrimPlan& plan,
                          QString* error = nullptr);

    // "Geräte-Backups…" (podsyncHeader.py:105): snapshot list with "Backup Now"
    // (backupBrowser.py, backup_store.hpp).
    void showLibraryMaintenance();
    void showDeviceBackups();
    void checkBackupReminder(const std::shared_ptr<const LibrarySnapshot>& device);
    // Number of stored playlists; 0 when the store cannot be read.
    int localPlaylistCount();
    // "Musikordner festlegen…" (settings_schema.py:214-215,
    // infrastructure/media_folders.py): adds the chosen folder to the settings
    // file and imports it into the PC index.
    void chooseMusicFolders();
    // Local M3U playlists of the PC index: the selected files are added to or
    // removed from an .m3u/.m3u8 file through the parity-checked editor.
    void addToPlaylist();
    void removeFromPlaylist();
    // Removes the selected rows from the PC index (the files stay untouched).
    void removeFromIndex();
    void removeIndexEntries(const std::shared_ptr<const LibrarySnapshot>& source,
                            const std::vector<std::filesystem::path>& files);
    void showDuplicateTracks();
    // The iPod tag profile of the open device (family/generation from SysInfo,
    // SQLite from the .itlp directory, shuffle from the family). A default profile
    // when nothing is open.
    TagProfile ipodProfile() const;
    // "Auswahl markieren" / "Markierung der Auswahl aufheben"
    // (podsyncHeader.py:169-178): the check box state of the *local* library, kept
    // in the PC index (`unchecked` column). The device database is not touched.
    void setLocalChecked(bool checked);
    void updatePlaylistActions();
    // Local playback of the selected PC file: the journal stores the position,
    // pause and completion; nothing is written to the device.
    void playSelected();
    void playSelectedAlbum();
    void enqueueSelected(bool play_next);
    bool playAtIndex(int index, QIcon cover = {}, int direction = 1);
    void buildQueuePanel(QBoxLayout* shell);
    void updateQueuePanel(int selected = -1);
    void restoreQueue();
    void saveQueue();
    void toggleOrStartPlayback();
    void playPrevious();
    void playNext();
    // Row of that list mapped into the model; -1 when nothing is selected.
    int visibleRow() const;
    // Every selected row of the view in front, mapped into the model: the library
    // page shows the proxy, the device page the model itself. Copy, delete, marked,
    // playlist and index commands all read the same list.
    std::vector<int> selectedModelRows() const;
    void togglePlaybackPause();
    void stopPlayback();
    void closePlaybackTrack(bool completed);
    void pollPlayback();
    void finishPlayback();
    // DeinTunes 2026 playback bar: presentation of the existing player state.
    void refreshPlaybackBar();
    void seekPlayback(int per_mille);
    void updatePlaybackActions();
    // Ejects the volume behind the open device after confirmation; the view is
    // closed afterwards because the source path is gone.
    void ejectDevice();
    // Read-only consistency check of the open device: iTunesDB -> files,
    // iOpenPod.json -> iTunesDB and Music/F** -> iTunesDB orphans.
    void checkDeviceIntegrity();
    void pollIntegrity();
    // Writes the protective iTunesPrefs flags (manual sync, no auto-open, disk
    // use, sync-history block) so iTunes cannot overwrite the database, and
    // refreshes iTunesPrefs.plist with the library totals.
    void protectITunes();
    // Totals the protective path writes: per-category counts and playtime of
    // the loaded library (database_commit.py:215-237).
    ipod::DeviceTotalsInput deviceTotals() const;
    // Shows the read-only device dashboard.
    void showDeviceInfo();
    // Fills the sync page with the preview of what the storage rules would
    // change; read-only, nothing is written.
    void refreshSyncPlan();
    // Enables the library sync row of the page and shows the stored mode.
    void refreshLibrarySyncControls();
    // "Sync-Vorschau" of the reference: scans the configured folders, compares
    // them with the open device and shows the review (sync_policy.py +
    // syncSummary.py). Read-only; applying it is the next slice.
    void showLibrarySyncReview();
    // Playlist sync row of the sync page: discovers the playlist files of the
    // configured folders, plans add/edit/remove against the open device and
    // commits the resulting database draft (sync_playlist_planner.py +
    // sync_executor.py _apply_playlist_commit_actions).
    void refreshPlaylistSyncControls();
    void showPlaylistSyncReview();
    bool applyPlaylistSync(QString* error = nullptr);
    bool showPlaylistSyncDialog(const SyncPlaylistPlan& plan);
    // Reads the configured playlist folders behind a cancellable progress
    // dialog (planning_stages.py:159-205 reports the same two steps). A cancelled
    // scan keeps what it found and comes back marked incomplete.
    SyncPlaylistDiscovery scanPlaylists(const std::vector<MediaFolderEntry>& roots);
    // "Nur Auswahl": the checklist of discovered playlist files. Confirming
    // stores the checked source paths for the next plan; the dialog is only
    // shown when the scope combo asks for a selection.
    bool showPlaylistSelectionDialog(const SyncPlaylistDiscovery& discovery);
    // Narrows a planner input to the stored selection. An empty selection is a
    // real answer ("nothing chosen") and therefore needs the flag, not a size
    // check.
    void applyPlaylistSyncScope(SyncPlaylistPlannerInput* input) const;
    // "Tags normalisieren…" of the device tools: scans the open library, shows
    // the reference's iPod tag fixes and writes the accepted ones as one guarded
    // database draft (gui/widgets/ipodTagNormalizer.py, ipodTagFixDialog.py).
    void showTagNormalization();
    bool showTagNormalizationDialog(const TagFixSuggestion& suggestion);
    // Fills the photo page (albums, tiles) and the inspector, following
    // gui/widgets/photoBrowser.py. Read-only.
    void refreshPhotoPage();
    void filterPhotoGrid();
    void resetPhotoSelection();
    void updatePhotoSelection();
    // Writes the selected device picture to a host file (photoBrowser.py:1787).
    void exportPhoto();
    // Album actions of the photo page (photoBrowser.py:1836-1892): dialog, model
    // edit, guarded write, reload.
    void createPhotoAlbum();
    void addPhotoToAlbum();
    void removePhotoFromAlbum();
    // "Foto löschen" (photoBrowser.py:1894-1905 with :287-303): asks, drops the
    // record and its memberships, unlinks the full-resolution copy and commits
    // the database.
    void deletePhoto();
    // "Fotos hinzufügen" (translations.json): imports pictures into the device —
    // full-resolution copy plus one thumbnail per device format — and commits
    // the Photo Database through the guarded path.
    void addPhotos();
    // "Neu einlesen" (podsyncHeader.py:98 window.resyncDevice): reloads the open
    // library from its source file and re-applies the committed filter.
    void rescanDevice();
    // "Medien manuell auswählen und übertragen…" (podsyncHeader.py:100
    // window.startPCSync): pick media files and start the confirmed transfer.
    void chooseManualTransfer();
    // Applies one edit to the device model and commits it.
    void changePhotoModel(const QString& title,
                          const std::function<bool(ipod::PhotoDatabaseModel&)>& edit);
    // Shows the review dialog of the library sync (rows, counts, confirmation).
    // Returns true when the user confirmed the transfer.
    bool showLibrarySyncDialog(const LibrarySyncOutcome& outcome);
    // One row of the device check. The worker only collects data: the language is
    // applied in pollIntegrity(), so a running check cannot mix German and English.
    struct IntegrityDetail {
        enum class Kind { missing_file, orphan_file, stale_mapping, rebuild_required } kind;
        std::string text;     // title, file name or fingerprint
        std::string location; // where a missing file belongs
        std::uint64_t track_id = 0;
    };
    struct IntegrityOutcome {
        bool ok = false;
        std::string summary;
        std::vector<IntegrityDetail> details;
        std::string error;
    };
    // Where downloaded episodes land on the PC; created on first use. Reference:
    // local_store.py:39 keeps them under <library>/podcasts/downloads.
    std::optional<std::filesystem::path> podcastDirectory();
    // Root of the PC library: <data>/library with a portable data directory,
    // ~/iOpenPod/library otherwise - the paths the Python application resolves in
    // settings_paths.default_data_dir(). Shared by the host podcast store.
    std::filesystem::path localLibraryDirectory() const;
    // Names the podcast catalogue on the page: the open device or this PC.
    void updatePodcastMode();
    // "Alle Feeds aktualisieren" runs inside one worker; the poll button of the left pane
    // doubles as its progress bar (feeds done / feeds to refresh, plus the running time).
    void showFeedPollProgress(std::int64_t done, std::int64_t total);
    void resetFeedPollProgress();
    // Writes the podcast status to the page and to the dock (which is optional).
    void setPodcastStatus(const QString& message);
    // Thumbnail of one row for the artwork column: decoded once per (device, image)
    // pair, cached, and empty when the track has no artwork or the file is unreadable.
    QIcon artworkIcon(const LibraryTrack& track);
    QIcon localArtworkIcon(const std::filesystem::path& file);
    void startLocalArtworkBatch();
    void invalidateLocalArtwork();
    // The parsed ArtworkDB of the open device, re-read only when the file changed.
    // Every row asks for a preview; parsing a multi-megabyte database per row made
    // scrolling a device library slow.
    std::shared_ptr<const ipod::ArtworkCatalog> artworkCatalog();
    // Keeps a decoded row icon; the cache is bounded so a device with thousands of
    // covers does not keep every bitmap.
    void rememberArtwork(const std::pair<std::string, std::uint32_t>& key, const QIcon& icon);
    // Decodes the thumbnails of the published device rows on a worker thread and
    // repaints them when they arrive (a QPixmap belongs to the GUI thread, so the
    // worker returns QImage).
    void requestArtworkPrefetch();
    void pollArtworkPrefetch();
    // Status line under the library list: the visible title count, with the picked
    // album or artist in front of it (localMusicBrowser.py:341/361).
    void updateLibraryStatus();
    // A category without visible titles is not a dead end: the page names what the
    // category lacks and offers the action that fills it (music folder, files or
    // folder, podcast subscription, playlist). The list returns as soon as an action
    // filled the category.
    void updateLibraryEmptyState();
    // Builds the page's empty state once; the buttons are shown per category.
    QWidget* createLibraryEmptyState(QWidget* parent);
    // "Alle Titel anzeigen" of an empty list: drops search, group and playlist filter.
    void resetLibraryFilter();
    // The PC category the library page shows; kept even while no index is open, so
    // the empty state knows which actions to offer.
    int library_category_ = 0;
    // The column set of the track list (MBListView.py:563-587) and its widths from
    // settings.json (`track_list_columns_by_content`, MBListView.py:663-676).
    TrackModel::Content trackContent(const LibraryFilter& filter) const;
    void applyColumnLayout();
    // Group list of the library page: albums or artists of the open collection
    // (libraryChrome.py:30-33 names Albums/Artists as library categories). The
    // list filters the track table through a proxy; "Titles" hides it.
    void refreshLibraryGroups(bool tracks_changed = false);
    void applyLibraryGroup();
    void refreshAlbumHeader();
    LibraryReader reader_;
    std::shared_ptr<const LibrarySnapshot> snapshot_, candidate_;
    std::shared_ptr<const LibrarySnapshot> host_snapshot_, device_snapshot_;
    mutable std::weak_ptr<const LibrarySnapshot> sidebar_mask_snapshot_;
    mutable int sidebar_category_mask_ = 0;
    LibraryFilter host_filter_, device_filter_;
    LibraryFilter committed_, requested_;
    std::uint64_t ticket_ = 0;
    std::optional<std::uint64_t> device_selection_ticket_;
    bool english_, busy_ = false, opening_ = false;
    QString last_error_;
    // Shell of DESKTOP-PLAN.md §2a: sidebar on the left, pages on the right.
    Sidebar* sidebar_ = nullptr;
    QStackedWidget* central_ = nullptr;
    // Page and category the window returns to after a rebuild (app.py:1172-1217).
    int restore_page_ = kPageDevice;
    int restore_category_ = kSidebarDeviceCategory;
    // The device card is only re-counted when another library was published.
    const LibrarySnapshot* sidebar_snapshot_ = nullptr;
    TrackModel* tracks_;
    SourceModel* sources_;
    SourceModel* pc_sources_;
    QLineEdit* search_;
    QTableView* table_;
    QTreeView* tree_;
    QTreeView* pc_tree_;
    QProgressBar* progress_;
    // The visible face of a running transfer (transferStatus.py: the reference's
    // TransferStatus block): heading, the current file, a bar with the percentage and
    // "Abbrechen". It sits above the pages, so it is visible wherever the run started.
    QFrame* transfer_panel_ = nullptr;
    QLabel* transfer_heading_ = nullptr;
    QLabel* transfer_detail_ = nullptr;
    QProgressBar* transfer_bar_ = nullptr;
    QPushButton* transfer_cancel_ = nullptr;
    QLabel* heading_;
    // Artwork thumbnails by (device folder, ArtworkDB image id); empty icons are cached
    // too, so a list without artwork does not retry the same file for every repaint.
    std::map<std::pair<std::string, std::uint32_t>, QIcon> artwork_cache_;
    // The parsed ArtworkDB behind those thumbnails and the key it was read for
    // (device folder, file time, file size).
    std::shared_ptr<const ipod::ArtworkCatalog> artwork_catalog_;
    QString artwork_catalog_key_;
    // Worker that decodes the visible thumbnails: it fills `artwork_prefetch_` and
    // flips the atomic flag, exactly like the import and integrity workers.
    struct ArtworkPrefetch {
        std::weak_ptr<const LibrarySnapshot> source;
        std::map<std::uint32_t, QImage> images;
        bool ok = false;
    };
    std::shared_ptr<ArtworkPrefetch> artwork_prefetch_;
    std::shared_ptr<std::atomic<bool>> artwork_done_;
    std::thread artwork_thread_;
    std::mutex artwork_mutex_;
    QTimer artwork_poll_;
    QCache<QString, QIcon> local_artwork_cache_{512};
    std::set<QString> local_artwork_pending_;
    std::deque<QString> local_artwork_queue_;
    std::uint64_t local_artwork_generation_ = 0;
    bool local_artwork_running_ = false;
    QThreadPool local_artwork_pool_;
    // Podcast artwork by file path; the same rule applies to an unreadable picture.
    std::map<std::string, QIcon> podcast_icon_cache_;
    // Identified device model, cached per opened device folder. SysInfo is
    // small, but the title updates on every language/theme change.
    QString device_label_;
    std::filesystem::path device_label_root_;
    QAction *open_, *open_pc_, *import_, *commit_counts_, *remove_track_, *eject_, *integrity_,
        *protect_itunes_, *device_info_, *sync_plan_, *playlist_add_, *playlist_remove_, *index_remove_,
        *playback_play_, *playback_pause_, *playback_stop_, *enqueue_next_, *enqueue_last_, *exit_, *copy_, *cancel_,
        *about_;
    // ── menus (podsyncHeader.py:36-133) ────────────────────────────────────
    QMenu *file_menu_ = nullptr, *edit_menu_ = nullptr, *view_menu_ = nullptr, *playback_menu_ = nullptr,
        *device_menu_ = nullptr, *device_tools_menu_ = nullptr, *view_local_menu_ = nullptr,
        *view_device_menu_ = nullptr, *new_menu_ = nullptr, *podcast_view_menu_ = nullptr,
        *playlist_menu_ = nullptr, *marked_menu_ = nullptr, *help_menu_ = nullptr,
        *theme_menu_ = nullptr, *language_menu_ = nullptr, *podcast_menu_ = nullptr,
        // Port-only submenu of "Datei" with the maintenance and the two open commands
        // (the reference picks its sources up by itself, podsyncHeader.py:36-48).
        *library_menu_ = nullptr,
        // "Datei ▸ Geräte ▸" (iTunes): the sync preview and the device backups.
        *devices_menu_ = nullptr,
        // The three smart playlist templates below "Neu ▸" (localPlaylists.py:365).
        *preset_menu_ = nullptr;
    // The bar lives in the header, not in QMainWindow's menu area
    // (podsyncHeader.py:31-33, window_layout.py:16).
    QMenuBar* header_menus_ = nullptr;
    // Bottom playback bar, visible only for active playback (including pause).
    // LocalPlayer drives transport/volume; PlaybackStore owns listening state.
    QAction* show_queue_ = nullptr;
    QWidget* queue_panel_ = nullptr;
    PlaybackQueueModel* queue_model_ = nullptr;
    QListView* queue_view_ = nullptr;
    QWidget* playback_bar_ = nullptr;
    QLabel* playback_artwork_ = nullptr;
    QLabel* playback_title_ = nullptr;
    QLabel* playback_artist_ = nullptr;
    QLabel* playback_position_ = nullptr;
    QLabel* playback_duration_ = nullptr;
    QSlider* playback_timeline_ = nullptr;
    QSlider* playback_volume_ = nullptr;
    QToolButton* playback_previous_ = nullptr;
    QToolButton* playback_toggle_ = nullptr;
    QToolButton* playback_next_ = nullptr;
    // Reference entries whose feature is not ported: visible, never enabled.
    QAction *new_playlist_ = nullptr, *new_smart_playlist_ = nullptr, *add_files_ = nullptr,
        *music_folders_ = nullptr, *library_maintenance_ = nullptr, *delete_selection_ = nullptr,
        *playlist_rules_ = nullptr, *playlist_delete_ = nullptr, *podcast_row_settings_ = nullptr,
        *marked_check_ = nullptr, *marked_uncheck_ = nullptr, *settings_ = nullptr,
        *overview_ = nullptr, *podcast_series_ = nullptr, *podcast_latest_ = nullptr,
        *podcast_loaded_ = nullptr,
        *podcast_unplayed_ = nullptr, *previous_track_ = nullptr,
        *next_track_ = nullptr, *select_device_ = nullptr, *rescan_device_ = nullptr,
        *manual_transfer_ = nullptr, *playlist_transfer_ = nullptr, *backups_ = nullptr,
        *storage_manage_ = nullptr, *tag_normalize_ = nullptr, *photos_ = nullptr,
        *track_edit_ = nullptr, *open_logs_ = nullptr,
        // LocalMusicBrowser.py:380-390 context menu and the transfer access point.
        *library_edit_tags_ = nullptr, *library_remove_ = nullptr, *transfer_to_ipod_ = nullptr;
    std::array<QAction*, kMediaCategoryCount> view_local_actions_{}, view_device_actions_{};
    // "Podcastreihen"/"Neueste Podcasts": one presentation at a time
    // (podsyncHeader.py:201-202).
    QActionGroup* podcast_presentation_group_ = nullptr;
    // "Zähler bei Podcastreihen": two exclusive counter modes
    // (podsyncHeader.py:208-214).
    QMenu* podcast_badge_menu_ = nullptr;
    QAction* podcast_badge_unplayed_ = nullptr, *podcast_badge_not_transferred_ = nullptr;
    QLabel* header_connection_ = nullptr;
    // Settings file of the port (settings_store.hpp) and the page's controls.
    SettingsStore settings_store_;
    std::array<QAction*, 3> theme_actions_{};
    int theme_mode_ = -1;
    QComboBox* settings_language_ = nullptr, *settings_theme_ = nullptr;
    QLineEdit* settings_log_ = nullptr;
    // Ported options of the reference's settings page: artwork column, quick buttons,
    // backup root and snapshots per device.
    QCheckBox* settings_show_art_ = nullptr, *settings_quick_actions_ = nullptr;
    QCheckBox* settings_backup_reminder_ = nullptr;
    QLineEdit* settings_backup_dir_ = nullptr;
    QSpinBox* settings_max_backups_ = nullptr;
    // "Schnell-Buttons in Zeilen" (podsyncHeader.py:80) mirrors the settings row.
    QAction* view_quick_actions_ = nullptr;
    QAction* show_duplicates_ = nullptr;
    // Library page: album/artist grouping (libraryChrome.py:30-33).
    QComboBox* library_group_ = nullptr;
    QListView* library_groups_ = nullptr;
    LibraryGroupModel* library_group_model_ = nullptr;
    AlbumHeader* album_header_ = nullptr;
    QListView* album_gallery_ = nullptr;
    QLineEdit* album_filter_ = nullptr;
    QPushButton* album_back_ = nullptr;
    QLabel* album_no_matches_ = nullptr;
    // The page's list (split with the group pane) and the empty state that replaces it
    // while a category shows no titles.
    QStackedWidget* library_list_ = nullptr;
    QWidget* library_empty_ = nullptr;
    QWidget* library_search_empty_ = nullptr;
    QLabel* library_empty_title_ = nullptr, *library_empty_hint_ = nullptr;
    QPushButton *library_empty_music_folder_ = nullptr, *library_empty_files_ = nullptr,
                *library_empty_folder_ = nullptr, *library_empty_subscribe_ = nullptr,
                *library_empty_restore_ = nullptr, *library_empty_new_playlist_ = nullptr,
                *library_empty_new_smart_ = nullptr, *library_empty_reset_ = nullptr;
    // localPlaylists.py:165 navigation.addWidget(self.list, 1): the playlist list sits
    // in the navigation pane, above it a small heading.
    QListWidget* library_playlists_ = nullptr;
    QPushButton* library_playlists_new_ = nullptr;
    // Device page: the same list panel for the iPod's own playlists
    // (playlistBrowser.py:1795-1815). It only appears for the playlists category - the
    // device's other categories keep the page without it.
    QListWidget* device_playlists_ = nullptr;
    bool device_playlist_mode_ = false;
    QSortFilterProxyModel* library_proxy_ = nullptr;
    // Library sync row of the sync page (sync_policy.py modes and the review).
    QComboBox* library_sync_mode_ = nullptr;
    QPushButton* library_sync_button_ = nullptr;
    // Baseline of the "session" mode for this app run; never persisted.
    SessionInventory library_session_;
    // Playlist sync row of the sync page.
    QComboBox* playlist_sync_scope_ = nullptr;
    QPushButton* playlist_sync_button_ = nullptr;
    // The remembered "Nur Auswahl" answer. `playlist_sync_restrict_` is false
    // while the scope is "all playlists"; an empty selection with the flag set
    // plans nothing, which is a valid choice.
    bool playlist_sync_restrict_ = false;
    std::set<std::string> playlist_sync_selection_;
    // True while the folder scan runs: the progress dialog pumps the event loop,
    // so a second click must not start a second scan.
    bool playlist_scan_active_ = false;
    // "Nur ungespielte Folgen" (localPodcastBrowser.py:53-55) filters both
    // episode tables without touching the catalogue.
    PodcastEpisodeFilter* podcast_episode_filter_ = nullptr;
    // Scrollable device pane around the sidebar (window_layout.py:72-84).
    QScrollArea* device_pane_ = nullptr;
    QTimer poll_, debounce_, transfer_poll_, import_poll_, integrity_poll_;
    // One background import at a time. The worker never touches widgets; it
    // publishes an outcome under the mutex and flips the atomic flag.
    bool import_running_ = false;
    std::thread import_thread_;
    std::shared_ptr<std::atomic<bool>> import_done_;
    std::shared_ptr<ImportOutcome> import_outcome_;
    std::shared_ptr<std::stop_source> import_stop_;
    std::mutex import_mutex_;
    // Same pattern for the read-only device check; it never touches widgets.
    bool integrity_running_ = false;
    std::thread integrity_thread_;
    std::shared_ptr<std::atomic<bool>> integrity_done_;
    std::shared_ptr<IntegrityOutcome> integrity_outcome_;
    std::shared_ptr<std::stop_source> integrity_stop_;
    std::mutex integrity_mutex_;
    QTranslator translation_;
    std::unique_ptr<TransferController> transfer_;
    QString transfer_database_path_;
    // Podcasts: the catalogue owns its worker thread, the dock only shows it.
    std::unique_ptr<PodcastCatalog> podcasts_ = std::make_unique<PodcastCatalog>();
    PodcastFeedModel* podcast_feeds_ = nullptr;
    PodcastEpisodeModel* podcast_episodes_ = nullptr;
    // The grouped browse view of the podcast page (podcastTree.py). The dock
    // keeps the two tables; both read the same catalogue.
    PodcastTreeModel* podcast_tree_ = nullptr;
    QTreeView* podcast_tree_view_ = nullptr;
    QLineEdit* podcast_filter_ = nullptr;
    QString podcast_searches_[2]; // Independent PC/device search state.
    // The library pane's two faces and its subscription list ("Podcastreihen" beside
    // the episode list, localPodcastBrowser.py).
    QStackedWidget* library_pane_stack_ = nullptr;
    QListWidget* library_podcast_shows_ = nullptr;
    QPushButton* library_podcast_back_ = nullptr;
    // Page controls of the podcast view: the two mode buttons, the range box of
    // "Neueste Podcasts" and the "mehr laden"/"alle Folgen laden" entries.
    QPushButton* podcast_mode_shows_ = nullptr, *podcast_mode_latest_ = nullptr,
               *podcast_mode_loaded_ = nullptr;
    QComboBox* podcast_latest_range_ = nullptr;
    QPushButton* podcast_library_back_ = nullptr;
    QPushButton* podcast_more_ = nullptr, *podcast_all_ = nullptr;
    QWidget* podcast_episode_row_ = nullptr;
    // The feed poll follows the list that names the feeds: the subscription list of the
    // left pane for the PC catalogue. It sits in its own row so the button keeps its
    // natural width and stays centred instead of stretching over the whole pane.
    QPushButton* podcast_pane_refresh_ = nullptr;
    QBoxLayout* podcast_pane_layout_ = nullptr;
    QBoxLayout* podcast_episode_actions_ = nullptr;
    QWidget* feed_poll_row_ = nullptr;
    void placeFeedPoll();
    // Show the pane list picked (-1 = none), as a row of the catalogue.
    int podcast_show_row_ = -1;
    // A custom "Neueste Podcasts" range the user typed (0 = the "…" entry is unused).
    // The page's empty state: no stored subscription, so the page offers to add one.
    QWidget* podcast_empty_ = nullptr;
    int podcast_latest_custom_days_ = 0;
    QPushButton* podcast_empty_restore_ = nullptr;
    QTableView* podcast_feed_table_ = nullptr;
    QTableView* podcast_episode_table_ = nullptr;
    QProgressBar* podcast_progress_ = nullptr;
    QLabel* podcast_status_ = nullptr;
    // The settings strip of the selected show (podcastBrowser.py:1984-2021). The page
    // and the device dock each own one: "Podcast-Reiheneinstellungen" toggles the page's
    // (podsyncHeader.py:54-55, :198-199), the dock's button its own.
    PodcastFeedSettings* page_feed_settings_ = nullptr;
    PodcastFeedSettings* dock_feed_settings_ = nullptr;
    QPushButton *podcast_subscribe_button_ = nullptr, *podcast_refresh_button_ = nullptr,
                *podcast_download_button_ = nullptr, *podcast_send_button_ = nullptr,
                *podcast_remove_button_ = nullptr, *podcast_settings_button_ = nullptr,
                *podcast_apply_button_ = nullptr;
    QAction *podcast_subscribe_ = nullptr, *podcast_refresh_ = nullptr,
            *podcast_download_ = nullptr, *podcast_send_ = nullptr, *podcast_remove_ = nullptr,
            *podcast_device_remove_ = nullptr, *podcast_apply_ = nullptr;
    // The show the browser has selected, remembered independently of the view: a page
    // switch resets the view's current row, and the reference's `_selected_feed` keeps
    // the show (podcastBrowser.py).
    int podcast_selected_row_ = -1;
    int podcastSelectedFeedRow() const;
    QTimer podcast_poll_;
    std::filesystem::path podcast_root_;
    // True while the catalogue is the PC's own file (no device open).
    bool podcast_local_ = false;
    // The device folder the browser was last switched to, so mounting an iPod switches
    // the catalogue once and reading a music folder does not.
    std::optional<std::filesystem::path> podcast_device_seen_;
    // Both refresh modes can accept downloads. Only the full run reports feed counts.
    enum class PodcastRefresh { none, single, all };
    PodcastRefresh podcast_refresh_run_ = PodcastRefresh::none;
    // Start of that run (ms since the epoch), so the button can name the running time.
    qint64 podcast_refresh_started_ = 0;
    // "Podcast-Abos importieren…": the addresses still to subscribe, the counts for
    // the closing message and whether the running task belongs to the import.
    QAction* podcast_import_ = nullptr;
    // podsyncHeader.py:196-197 "Downloads…" and "Download-Ordner".
    QAction* podcast_downloads_ = nullptr;
    QAction* podcast_folder_ = nullptr;
    // The status a "mark as played/unplayed" or "remove download" run reports instead of
    // the generic "Fertig: …" (the catalogue returns no title for those tasks).
    QString podcast_change_message_;
    bool podcast_change_running_ = false;
    // The open "Downloads…" table, null while the dialog is closed.
    QTableWidget* podcast_downloads_table_ = nullptr;
    QStringList podcast_import_queue_;
    int podcast_import_total_ = 0;
    int podcast_import_added_ = 0;
    int podcast_import_failed_ = 0;
    bool podcast_import_running_ = false;
    std::set<PodcastKey> failed_downloads_;
    // Row numbers and enclosure URLs can both change during an RSS refresh.
    std::vector<PodcastKey> deferred_downloads_;
    std::vector<PodcastRow> download_rows_;
    std::set<std::string> download_keys_;
    int download_submitted_ = 0, download_offset_ = 0, download_completed_ = 0;
    bool download_cancelling_ = false;
    QPushButton* retry_downloads_ = nullptr;
    std::filesystem::path displayed_podcast_root_;
    bool podcast_download_running_ = false;
    // Local playback: one file at a time, tracked by the host-owned journal.
    std::unique_ptr<LocalPlayer> player_;
    std::unique_ptr<PlaybackStore> playback_store_;
    std::unique_ptr<PlaybackJournal> playback_journal_;
    QTimer playback_poll_;
    bool playback_paused_ = false;
    // Keep the original tracks alive while the user browses other collections.
    std::vector<std::shared_ptr<const LibraryTrack>> playback_queue_;
    int playback_index_ = -1;
    std::shared_ptr<const LibraryTrack> playback_current_;
    QIcon playback_cover_;
};
} // namespace deintunes::desktop::qt
