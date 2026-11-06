// SPDX-License-Identifier: MIT
#include "window.hpp"
#include "deintunes/ipod/device_integrity.hpp"
#include "deintunes/ipod/device_prefs.hpp"
#include "deintunes/ipod/photo_database.hpp"
#include "playlist_store.hpp"
#include "backup_store.hpp"
#include "library_backup.hpp"
#include "chapter_timeline.hpp"
#include "playlist_rules_dialog.hpp"
#include "smart_rules.hpp"
#include "design.hpp"
#include "device_scan.hpp"
#include "host_index.hpp"
#include "library_sync.hpp"
#include "library_sync_exec.hpp"
#include "local_player.hpp"
#include "playback_store.hpp"
#include "playlist_file.hpp"
#include "photo_image.hpp"
#include "podcast_plan.hpp"
#include "podcast_sync.hpp"
#include "storage_report.hpp"
#include "storage_breakdown.hpp"
#include "storage_trim.hpp"
#include "file_tags.hpp"
#include "sync_plan.hpp"
#include "sync_playlist_commit.hpp"
#include "sync_playlist_files.hpp"
#include "sync_playlist_planner.hpp"
#include <algorithm>
#include <set>
#include <tuple>
#include <fstream>
#include <QActionGroup>
#include <fstream>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QSpinBox>
#include <QStringList>
#include <QSysInfo>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QMimeData>
#include <QUrl>
#include <QFont>
#include "deintunes/ipod/artwork_preview.hpp"
#include "deintunes/ipod/eject.hpp"
#include "deintunes/ipod/media_removal.hpp"
#include "host_index_writer.hpp"
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLibraryInfo>
#include <QListWidget>
#include <QMap>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QStandardPaths>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QTableView>
#include <QTreeView>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QDateTime>
#include <ctime>

namespace deintunes::desktop::qt {
namespace {
QString string(std::string_view value) { return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size())); }
QString optional(const std::optional<std::string>& value) { return value ? string(*value) : QString{}; }
QString path(const std::filesystem::path& value) {
#ifdef _WIN32
    return QString::fromStdWString(value.native());
#else
    return QString::fromUtf8(value.native());
#endif
}
std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().toStdString());
#endif
}
std::filesystem::path path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}
const char* categories_de[]{"Musik", "Podcasts", "Hörbücher", "Serien", "Filme", "Videos", "Playlists"};
const char* categories_en[]{"Music", "Podcasts", "Audiobooks", "TV Shows", "Movies", "Videos", "Playlists"};

// Duration as the track table shows it (m:ss, h:mm:ss).
QString duration_text(const std::optional<std::uint64_t>& duration_ms) {
    if (!duration_ms) return {};
    const auto seconds = *duration_ms / 1000;
    if (seconds >= 3600)
        return QStringLiteral("%1:%2:%3")
            .arg(seconds / 3600)
            .arg((seconds / 60) % 60, 2, 10, QLatin1Char('0'))
            .arg(seconds % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}

// Release year from the database's Mac timestamp (seconds since 1904).
QString year_text(const LibraryTrack& track) {
    if (!track.date_released_mac || *track.date_released_mac <= 2082844800ULL) return {};
    const auto unix_seconds = static_cast<qint64>(*track.date_released_mac - 2082844800ULL);
    const auto date = QDateTime::fromSecsSinceEpoch(unix_seconds).date();
    return date.isValid() ? QString::number(date.year()) : QString{};
}
}
TrackModel::TrackModel(QObject* parent) : QAbstractTableModel(parent) {}
int TrackModel::rowCount(const QModelIndex& parent) const { return !parent.isValid() && rows_ ? static_cast<int>(rows_->size()) : 0; }
int TrackModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : 4; }
const LibraryTrack* TrackModel::track(int row) const {
    if (!snapshot_ || !rows_ || row < 0 || static_cast<std::size_t>(row) >= rows_->size()) return nullptr;
    const auto index = (*rows_)[static_cast<std::size_t>(row)];
    return index < snapshot_->tracks.size() ? &snapshot_->tracks[index] : nullptr;
}
QVariant TrackModel::data(const QModelIndex& index, int role) const {
    const auto row = track(index.row()); if (!index.isValid() || !row) return {};
    if (role == Qt::TextAlignmentRole && index.column() == 3) return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
    if (role != Qt::DisplayRole) return {};
    switch (index.column()) {
    case 0: return optional(row->title);
    case 1: return optional(row->artist);
    case 2: return optional(row->album);
    case 3:
        if (row->duration_ms) {
            const auto seconds = *row->duration_ms / 1000;
            if (seconds >= 3600) return QStringLiteral("%1:%2:%3").arg(seconds / 3600).arg((seconds / 60) % 60, 2, 10, QLatin1Char('0')).arg(seconds % 60, 2, 10, QLatin1Char('0'));
            return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
        }
    }
    return {};
}
QVariant TrackModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (role != Qt::DisplayRole || orientation != Qt::Horizontal || section < 0 || section >= 4) return {};
    const char* de[]{"Titel", "Künstler", "Album", "Dauer"}, *en[]{"Title", "Artist", "Album", "Time"};
    return QString::fromUtf8(english_ ? en[section] : de[section]);
}
Qt::ItemFlags TrackModel::flags(const QModelIndex& index) const { return index.isValid() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable : Qt::NoItemFlags; }
void TrackModel::sort(int column, Qt::SortOrder order) { if (requestSort) requestSort(column, order); }
void TrackModel::replace(std::shared_ptr<const LibrarySnapshot> snapshot, std::shared_ptr<const std::vector<std::size_t>> rows) {
    beginResetModel(); snapshot_ = std::move(snapshot); rows_ = std::move(rows); endResetModel();
}
void TrackModel::language(bool english) { english_ = english; emit headerDataChanged(Qt::Horizontal, 0, 3); }
SourceModel::SourceModel(QObject* parent) : QAbstractItemModel(parent) {}
QModelIndex SourceModel::index(int row, int column, const QModelIndex& parent) const {
    if (row < 0 || column < 0 || column >= 2 || (parent.isValid() && parent.column() != 0)) return {};
    if (!parent.isValid()) return snapshot_ && row == 0 ? createIndex(row, column, quintptr{1}) : QModelIndex{};
    if (parent.internalId() == 1 && row < 7) return createIndex(row, column, static_cast<quintptr>(row + 2));
    if (parent.internalId() == 8 && static_cast<std::size_t>(row) < playlists_.size()) return createIndex(row, column, static_cast<quintptr>(row + 9));
    return {};
}
QModelIndex SourceModel::parent(const QModelIndex& index) const {
    if (!index.isValid() || index.internalId() == 1) return {};
    if (index.internalId() <= 8) return createIndex(0, 0, quintptr{1});
    return createIndex(6, 0, quintptr{8});
}
int SourceModel::rowCount(const QModelIndex& parent) const {
    if (!snapshot_ || (parent.isValid() && parent.column() != 0)) return 0;
    if (!parent.isValid()) return 1;
    if (parent.internalId() == 1) return 7;
    return parent.internalId() == 8 ? static_cast<int>(playlists_.size()) : 0;
}
QVariant SourceModel::data(const QModelIndex& index, int role) const {
    if (!snapshot_ || !index.isValid()) return {};
    const auto id = index.internalId();
    if (role == Qt::FontRole && id == 1) { QFont font; font.setBold(true); return font; }
    if (role == Qt::TextAlignmentRole && index.column() == 1) return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
    if (role != Qt::DisplayRole) return {};
    if (id == 1) return index.column() == 0 ? QVariant(snapshot_->host_index ? QString::fromUtf8(english_ ? "On This PC" : "Auf diesem PC") : QFileInfo(path(snapshot_->source_path)).fileName()) : QVariant(static_cast<qulonglong>(snapshot_->tracks.size()));
    if (id >= 2 && id <= 8) {
        if (index.column() == 0) return QString::fromUtf8(english_ ? categories_en[id - 2] : categories_de[id - 2]);
        // A media index contains no local playlist definitions. Unknown is not zero.
        if (snapshot_->host_index && id == 8) return {};
        return QVariant(static_cast<qulonglong>(counts_[id - 2]));
    }
    if (id >= 9 && id - 9 < playlists_.size()) {
        const auto& playlist = snapshot_->playlists[playlists_[id - 9]];
        return index.column() == 0 ? QVariant(optional(playlist.title)) : QVariant(static_cast<qulonglong>(playlist.track_ids.size()));
    }
    return {};
}
Qt::ItemFlags SourceModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) return Qt::NoItemFlags;
    if (snapshot_ && snapshot_->host_index && index.internalId() == 8) return Qt::NoItemFlags;
    return index.internalId() == 8 ? Qt::ItemIsEnabled : Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}
void SourceModel::replace(std::shared_ptr<const LibrarySnapshot> snapshot) {
    beginResetModel(); snapshot_ = std::move(snapshot); playlists_.clear(); counts_.fill(0);
    if (snapshot_) {
        for (const auto& row : snapshot_->tracks) if (row.category < MediaCategory::unknown) ++counts_[static_cast<std::size_t>(row.category)];
        for (std::size_t i = 0; i < snapshot_->playlists.size(); ++i) if (!snapshot_->playlists[i].master) playlists_.push_back(i);
        counts_[6] = playlists_.size();
    }
    endResetModel();
}
void SourceModel::language(bool english) { beginResetModel(); english_ = english; endResetModel(); }
LibraryFilter SourceModel::filter(const QModelIndex& index) const {
    LibraryFilter result;
    if (!snapshot_ || !index.isValid()) return result;
    const auto id = index.internalId();
    if (id >= 2 && id <= 7) result.category = static_cast<MediaCategory>(id - 2);
    else if (id >= 9 && id - 9 < playlists_.size()) result.playlist_id = snapshot_->playlists[playlists_[id - 9]].id;
    return result;
}
QModelIndex SourceModel::indexForFilter(const LibraryFilter& filter) const {
    const auto root = index(0, 0);
    if (filter.category && *filter.category < MediaCategory::unknown) return index(static_cast<int>(*filter.category), 0, root);
    if (filter.playlist_id && snapshot_) {
        for (std::size_t row = 0; row < playlists_.size(); ++row)
            if (snapshot_->playlists[playlists_[row]].id == *filter.playlist_id) return index(static_cast<int>(row), 0, index(6, 0, root));
    }
    return root;
}
Window::Window(bool english) : english_(english) {
    setObjectName("deintunesWindow"); resize(1120, 720); setMinimumSize(720, 420);
    // ── menus (native/src/iopenpod/gui/widgets/podsyncHeader.py:36-133) ─────
    // Order, nesting and titles follow the reference; the labels themselves are
    // assigned in retranslate(). Entries whose feature is not ported stay
    // visible but disabled, so nothing pretends to succeed.
    // The menu bar is a plain widget of the header (podsyncHeader.py:31-33), not
    // the window menu bar of QMainWindow: window_layout.py:16 makes the header
    // the menu widget of the window.
    header_menus_ = new QMenuBar(this);
    header_menus_->setObjectName("headerMenus");
    header_menus_->setNativeMenuBar(false);
    auto file = header_menus_->addMenu(QString{}); file->setObjectName("fileMenu"); file_menu_ = file;
    // Port-only: the reference manages a library, this port opens a database
    // file or the saved PC index.
    open_ = file->addAction(QString{}); open_->setShortcut(QKeySequence::Open); connect(open_, &QAction::triggered, this, &Window::chooseFile);
    open_pc_ = file->addAction(QString{}); open_pc_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O)); connect(open_pc_, &QAction::triggered, this, &Window::chooseHostIndex);
    file->addSeparator();
    new_menu_ = file->addMenu(QString{}); new_menu_->setObjectName("newMenu");              // podsyncHeader.py:38
    new_playlist_ = new_menu_->addAction(QString{}); new_playlist_->setObjectName("newPlaylist");
    connect(new_playlist_, &QAction::triggered, this, &Window::createPlaylist);            // podsyncHeader.py:39
    new_smart_playlist_ = new_menu_->addAction(QString{}); new_smart_playlist_->setObjectName("newSmartPlaylist");
    connect(new_smart_playlist_, &QAction::triggered, this, &Window::createSmartPlaylist);   // :40
    // localPlaylists.py:365-367: the three rule templates below the two entries.
    preset_menu_ = new_menu_->addMenu(QString{}); preset_menu_->setObjectName("smartPlaylistPresets");
    for (const auto& preset : deintunes::desktop::qt::smart_playlist_preset_names()) {
        auto* action = preset_menu_->addAction(preset);
        action->setObjectName("smartPlaylistPreset");
        connect(action, &QAction::triggered, this,
                [this, preset] { createSmartPlaylistFromPreset(preset); });
    }
    auto podcasts = file->addMenu(QString{}); podcasts->setObjectName("podcastMenu"); podcast_menu_ = podcasts;       // podsyncHeader.py:41
    podcast_show_ = podcasts->addAction(QString{}); podcast_show_->setObjectName("podcastShow"); podcast_show_->setCheckable(true);
    connect(podcast_show_, &QAction::toggled, this, [this](bool shown) {
        if (shown) podcast_dock_->show(); else podcast_dock_->hide();
    });
    podcasts->addSeparator();
    podcast_subscribe_ = podcasts->addAction(QString{}); podcast_subscribe_->setObjectName("podcastSubscribeAction");
    connect(podcast_subscribe_, &QAction::triggered, this, &Window::subscribePodcast);
    podcast_refresh_ = podcasts->addAction(QString{}); podcast_refresh_->setObjectName("podcastRefreshAction");
    podcast_refresh_->setShortcut(QKeySequence(Qt::Key_F5));   // podsyncHeader.py:178
    connect(podcast_refresh_, &QAction::triggered, this, &Window::refreshAllPodcasts);
    podcast_download_ = podcasts->addAction(QString{}); podcast_download_->setObjectName("podcastDownloadAction");
    connect(podcast_download_, &QAction::triggered, this, &Window::downloadPodcast);
    podcast_send_ = podcasts->addAction(QString{}); podcast_send_->setObjectName("podcastSendAction");
    connect(podcast_send_, &QAction::triggered, this, &Window::sendPodcastToDevice);
    podcast_remove_ = podcasts->addAction(QString{}); podcast_remove_->setObjectName("podcastRemoveAction");
    connect(podcast_remove_, &QAction::triggered, this, &Window::removePodcast);
    podcasts->addSeparator();
    podcast_settings_ = podcasts->addAction(QString{}); podcast_settings_->setObjectName("podcastSettingsAction");
    connect(podcast_settings_, &QAction::triggered, this, &Window::editPodcastSettings);
    podcast_apply_ = podcasts->addAction(QString{}); podcast_apply_->setObjectName("podcastApplyAction");
    connect(podcast_apply_, &QAction::triggered, this, &Window::applyPodcastSlots);
    file->addSeparator();
    add_files_ = file->addAction(QString{}); add_files_->setObjectName("addLibraryFiles");
    connect(add_files_, &QAction::triggered, this, [this] {                                // podsyncHeader.py:43
        QString start;
        if (host_snapshot_) start = QFileInfo(path(host_snapshot_->source_path)).absolutePath();
        else if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty()) start = portable + "/data/library";
        else start = QDir::homePath();
        const auto selected = QFileDialog::getOpenFileNames(this,
            text("Dateien zur Mediathek hinzufügen", "Add Files to the Library"), start,
            text("Medien (*.mp3 *.m4a *.m4b *.mp4 *.m4v);;Alle Dateien (*)",
                 "Media (*.mp3 *.m4a *.m4b *.mp4 *.m4v);;All files (*)"));
        if (!selected.isEmpty()) importFiles(selected);
    });
    import_ = file->addAction(QString{}); import_->setObjectName("importFolder");
    connect(import_, &QAction::triggered, this, [this] {                                   // podsyncHeader.py:44
        QString start;
        if (host_snapshot_) start = QFileInfo(path(host_snapshot_->source_path)).absolutePath();
        else if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty()) start = portable + "/data/library";
        else start = QDir::homePath();
        const auto selected = QFileDialog::getExistingDirectory(this,
            text("Ordner importieren", "Import Folder"), start,
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (!selected.isEmpty()) importFolder(selected);
    });
    music_folders_ = file->addAction(QString{}); music_folders_->setObjectName("musicFolders");
    connect(music_folders_, &QAction::triggered, this, &Window::chooseMusicFolders);        // podsyncHeader.py:45
    library_maintenance_ = file->addAction(QString{}); library_maintenance_->setObjectName("libraryMaintenance");
    connect(library_maintenance_, &QAction::triggered, this, &Window::showLibraryMaintenance);
    file->addSeparator();
    close_ = file->addAction(QString{}); close_->setShortcut(QKeySequence::Close); connect(close_, &QAction::triggered, this, [this] {
        reader_.cancel(); poll_.stop(); debounce_.stop(); snapshot_.reset(); candidate_.reset(); host_snapshot_.reset(); device_snapshot_.reset(); host_filter_ = {}; device_filter_ = {};
        tracks_->replace({}, {}); sources_->replace({}); pc_sources_->replace({}); pc_tree_->hide(); tree_->hide();
        podcast_poll_.stop(); podcast_progress_->hide(); podcasts_->close(); podcast_root_.clear();
        podcast_refresh_next_ = -1;
        podcast_feeds_->replace({}); podcast_episodes_->replace({}); podcast_status_->clear(); podcast_dock_->hide();
        opening_ = false; committed_ = {}; requested_ = {}; setBusy(false); heading_->clear(); search_->clear(); close_->setEnabled(false); retranslate(); statusBar()->clearMessage();
        // Closing a database shows no device: the card returns to its empty state
        // (app.py:1346 self.sidebar.clearDeviceInfo()).
        sidebar_snapshot_ = nullptr; sidebar_->clearDeviceInfo();
    });
    file->addSeparator();
    exit_ = file->addAction(QString{}); exit_->setShortcut(QKeySequence::Quit); connect(exit_, &QAction::triggered, this, &QWidget::close);  // podsyncHeader.py:48
    auto edit = header_menus_->addMenu(QString{}); edit->setObjectName("editMenu"); edit_menu_ = edit;
    copy_ = edit->addAction(QString{}); copy_->setShortcut(QKeySequence::Copy); connect(copy_, &QAction::triggered, this, &Window::copySelection);
    delete_selection_ = edit->addAction(QString{}); delete_selection_->setObjectName("deleteSelection");
    delete_selection_->setEnabled(false);
    connect(delete_selection_, &QAction::triggered, this, &Window::deleteSelection);
    playlist_menu_ = edit->addMenu(QString{}); playlist_menu_->setObjectName("playlistMenu");  // podsyncHeader.py:51
    playlist_rules_ = playlist_menu_->addAction(QString{}); playlist_rules_->setObjectName("playlistRules");
    connect(playlist_rules_, &QAction::triggered, this, &Window::editPlaylistRules);        // :52
    playlist_delete_ = playlist_menu_->addAction(QString{}); playlist_delete_->setObjectName("playlistDelete");
    playlist_delete_->setEnabled(false);                                                   // :53
    connect(playlist_delete_, &QAction::triggered, this, &Window::deletePlaylist);
    podcast_row_settings_ = edit->addAction(QString{}); podcast_row_settings_->setObjectName("podcastRowSettings");
    podcast_row_settings_->setCheckable(true);                                             // :54-55
    connect(podcast_row_settings_, &QAction::toggled, this, [this](bool shown) {
        if (shown) podcast_dock_->show(); else podcast_dock_->hide();
    });
    marked_menu_ = edit->addMenu(QString{}); marked_menu_->setObjectName("markedMenu");     // :56
    marked_check_ = marked_menu_->addAction(QString{}); marked_check_->setObjectName("markedCheck");
    marked_check_->setEnabled(false);                                                      // :57
    marked_uncheck_ = marked_menu_->addAction(QString{}); marked_uncheck_->setObjectName("markedUncheck");
    marked_uncheck_->setEnabled(false);                                                    // :58
    edit->addSeparator();
    playlist_add_ = edit->addAction(QString{}); playlist_add_->setObjectName("playlistAdd");
    playlist_add_->setEnabled(false);
    connect(playlist_add_, &QAction::triggered, this, &Window::addToPlaylist);
    playlist_remove_ = edit->addAction(QString{}); playlist_remove_->setObjectName("playlistRemove");
    playlist_remove_->setEnabled(false);
    connect(playlist_remove_, &QAction::triggered, this, &Window::removeFromPlaylist);
    index_remove_ = edit->addAction(QString{}); index_remove_->setObjectName("indexRemove");
    index_remove_->setEnabled(false);
    connect(index_remove_, &QAction::triggered, this, &Window::removeFromIndex);
    edit->addSeparator();
    settings_ = edit->addAction(QString{}); settings_->setObjectName("openSettings");      // :61
    connect(settings_, &QAction::triggered, this, [this] { setPage(kPageSettings); });
    auto view = header_menus_->addMenu(QString{}); view->setObjectName("viewMenu"); view_menu_ = view;
    overview_ = view->addAction(QString{}); overview_->setObjectName("viewOverview");        // podsyncHeader.py:63
    connect(overview_, &QAction::triggered, this, [this] { showCategory(kSidebarMusicCategory); });
    view_local_menu_ = view->addMenu(QString{}); view_local_menu_->setObjectName("viewLocalMenu");     // :66
    view_device_menu_ = view->addMenu(QString{}); view_device_menu_->setObjectName("viewDeviceMenu");  // :67
    for (int index = 0; index < kMediaCategoryCount; ++index) {
        auto local = view_local_menu_->addAction(QString{});                                 // :70
        local->setObjectName(QStringLiteral("viewLocal%1").arg(index));
        local->setEnabled(false);                                                            // needs an open PC index
        connect(local, &QAction::triggered, this, [this, index] { openLibraryCategory(index); });
        view_local_actions_[index] = local;
        auto device = view_device_menu_->addAction(QString{});                                // :71
        device->setObjectName(QStringLiteral("viewDevice%1").arg(index));
        device->setEnabled(false);                                                            // needs an open device
        connect(device, &QAction::triggered, this, [this, index] { openDeviceCategory(index); });
        view_device_actions_[index] = device;
    }
    podcast_view_menu_ = view->addMenu(QString{}); podcast_view_menu_->setObjectName("podcastViewMenu"); // :74
    // One presentation at a time: the reference swaps its episode view
    // (podsyncHeader.py:201-202), so the two entries are exclusive and
    // "Podcastreihen" is the default.
    podcast_presentation_group_ = new QActionGroup(this);
    podcast_series_ = podcast_view_menu_->addAction(QString{}); podcast_series_->setObjectName("podcastSeries");
    podcast_series_->setCheckable(true);
    podcast_series_->setChecked(true);
    podcast_series_->setEnabled(false);
    podcast_presentation_group_->addAction(podcast_series_);
    podcast_latest_ = podcast_view_menu_->addAction(QString{}); podcast_latest_->setObjectName("podcastLatest");
    podcast_latest_->setCheckable(true);
    podcast_latest_->setEnabled(false);
    podcast_presentation_group_->addAction(podcast_latest_);
    // "Podcastreihen" keeps the feed's own order, "Neueste Podcasts" sorts the
    // episode list by date; the page's tree follows the same switch
    // (podsyncHeader.py:201-202, podcastTree.py:91).
    connect(podcast_series_, &QAction::triggered, this, [this] {
        if (podcast_episode_filter_) podcast_episode_filter_->sort(-1);
        if (podcast_tree_) podcast_tree_->presentation(PodcastPresentation::shows);
    });
    connect(podcast_latest_, &QAction::triggered, this, [this] {
        // Column 1 carries the ISO date, so a text sort is a date sort.
        if (podcast_episode_filter_) podcast_episode_filter_->sort(1, Qt::DescendingOrder);
        if (podcast_tree_) podcast_tree_->presentation(PodcastPresentation::latest);
    });
    podcast_view_menu_->addSeparator();
    podcast_unplayed_ = podcast_view_menu_->addAction(QString{}); podcast_unplayed_->setObjectName("podcastUnplayed");
    podcast_unplayed_->setCheckable(true); podcast_unplayed_->setEnabled(false);
    // "Nur ungespielte Folgen" (localPodcastBrowser.py:53-55): the two episode
    // tables show only episodes the reference does not consider listened.
    connect(podcast_unplayed_, &QAction::toggled, this, [this](bool only) {
        if (podcast_episode_filter_) podcast_episode_filter_->unplayedOnly(only);
        if (podcast_tree_) podcast_tree_->unplayedOnly(only);
        refreshPodcastViews();
    });
    // "Zähler bei Podcastreihen" (podsyncHeader.py:208-214): "Ungehört" or
    // "Noch nicht auf diesem iPod"; the choice is stored like the reference's
    // podsync_podcast_badge.
    podcast_badge_menu_ = podcast_view_menu_->addMenu(QString{});
    podcast_badge_menu_->setObjectName("podcastBadgeMenu");
    podcast_badge_unplayed_ = podcast_badge_menu_->addAction(QString{});
    podcast_badge_unplayed_->setObjectName("podcastBadgeUnplayed");
    podcast_badge_unplayed_->setCheckable(true);
    podcast_badge_not_transferred_ = podcast_badge_menu_->addAction(QString{});
    podcast_badge_not_transferred_->setObjectName("podcastBadgeNotTransferred");
    podcast_badge_not_transferred_->setCheckable(true);
    auto* badge_group = new QActionGroup(this);
    badge_group->setExclusive(true);
    badge_group->addAction(podcast_badge_unplayed_);
    badge_group->addAction(podcast_badge_not_transferred_);
    connect(podcast_badge_unplayed_, &QAction::triggered, this, [this] {
        applyPodcastBadge(QStringLiteral("unplayed"));
        settings_store_.setPodcastBadge(QStringLiteral("unplayed"));
        commitSettings();
    });
    connect(podcast_badge_not_transferred_, &QAction::triggered, this, [this] {
        applyPodcastBadge(QStringLiteral("not_transferred"));
        settings_store_.setPodcastBadge(QStringLiteral("not_transferred"));
        commitSettings();
    });
    view->addSeparator();
    quick_actions_ = view->addAction(QString{}); quick_actions_->setObjectName("podcastQuickActions");   // :78-82
    quick_actions_->setCheckable(true); quick_actions_->setEnabled(false);
    view->addSeparator();
    // "Erscheinungsbild": the reference offers Light and Dark. The port adds
    // "System" because Qt reports the OS colour scheme to the dark palette.
    auto scheme = view->addMenu(QString{}); scheme->setObjectName("themeMenu"); theme_menu_ = scheme; auto themeGroup = new QActionGroup(this); // :84
    for (int i = 0; i < 3; ++i) {
        auto action = scheme->addAction(QString{}); action->setObjectName(QStringLiteral("theme%1").arg(i)); action->setCheckable(true); themeGroup->addAction(action); action->setChecked(i == 0);
        connect(action, &QAction::triggered, this, [i] { QGuiApplication::styleHints()->setColorScheme(i == 1 ? Qt::ColorScheme::Light : i == 2 ? Qt::ColorScheme::Dark : Qt::ColorScheme::Unknown); });
    }
    auto language = view->addMenu(QString{}); language->setObjectName("languageMenu"); language_menu_ = language; auto languageGroup = new QActionGroup(this); // :85
    for (int i = 0; i < 2; ++i) {
        auto action = language->addAction(i ? "English" : "Deutsch"); action->setObjectName(QStringLiteral("language%1").arg(i)); action->setCheckable(true); languageGroup->addAction(action); action->setChecked(english == (i != 0));
        connect(action, &QAction::triggered, this, [this, i] { setEnglish(i != 0); });
    }
    auto playback = header_menus_->addMenu(QString{}); playback->setObjectName("playbackMenu"); playback_menu_ = playback;
    playback_play_ = playback->addAction(QString{}); playback_play_->setObjectName("playbackPlay");   // :92
    playback_play_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Space));
    playback_play_->setEnabled(false);
    connect(playback_play_, &QAction::triggered, this, [this] {
        // "Wiedergabe / Pause": resume the running file, otherwise start the
        // selected one.
        if (playback_pause_ && playback_pause_->isEnabled()) togglePlaybackPause(); else playSelected();
    });
    previous_track_ = playback->addAction(QString{}); previous_track_->setObjectName("playbackPrevious"); // :93
    previous_track_->setEnabled(false);
    connect(previous_track_, &QAction::triggered, this, &Window::playPrevious);
    next_track_ = playback->addAction(QString{}); next_track_->setObjectName("playbackNext");            // :94
    next_track_->setEnabled(false);
    connect(next_track_, &QAction::triggered, this, &Window::playNext);
    playback_pause_ = playback->addAction(QString{}); playback_pause_->setObjectName("playbackPause");
    playback_pause_->setEnabled(false);
    connect(playback_pause_, &QAction::triggered, this, &Window::togglePlaybackPause);
    playback_stop_ = playback->addAction(QString{}); playback_stop_->setObjectName("playbackStop");
    playback_stop_->setEnabled(false);
    connect(playback_stop_, &QAction::triggered, this, &Window::stopPlayback);

    auto device = header_menus_->addMenu(QString{}); device->setObjectName("deviceMenu"); device_menu_ = device;
    select_device_ = device->addAction(QString{}); select_device_->setObjectName("selectDevice");        // :96
    // The port looks for a mounted iPod itself (device_scan.hpp) instead of a
    // device service, so the entry stays available.
    connect(select_device_, &QAction::triggered, this, &Window::chooseDevice);
    rescan_device_ = device->addAction(QString{}); rescan_device_->setObjectName("rescanDevice");        // :98
    rescan_device_->setEnabled(false);
    connect(rescan_device_, &QAction::triggered, this, &Window::rescanDevice);
    device->addSeparator();
    manual_transfer_ = device->addAction(QString{}); manual_transfer_->setObjectName("manualTransfer");  // :100
    manual_transfer_->setEnabled(false);
    connect(manual_transfer_, &QAction::triggered, this, &Window::chooseManualTransfer);
    playlist_transfer_ = device->addAction(QString{}); playlist_transfer_->setObjectName("playlistTransfer"); // :102
    playlist_transfer_->setEnabled(false);
    sync_plan_ = device->addAction(QString{}); sync_plan_->setObjectName("syncPlan");                    // :103
    sync_plan_->setEnabled(false);
    connect(sync_plan_, &QAction::triggered, this, [this] {
        setPage(kPageSync);
        refreshSyncPlan();
    });
    device->addSeparator();
    backups_ = device->addAction(QString{}); backups_->setObjectName("deviceBackups");                   // :105
    // Plain file snapshots of the database files (backup_store.hpp); the
    // reference's content-addressable repository is not ported.
    backups_->setEnabled(false);
    connect(backups_, &QAction::triggered, this, &Window::showDeviceBackups);
    device_tools_menu_ = device->addMenu(QString{}); device_tools_menu_->setObjectName("deviceToolsMenu"); // :106
    storage_manage_ = device_tools_menu_->addAction(QString{}); storage_manage_->setObjectName("storageManagement"); // :107
    // Read-only report of the device's database files (databaseStorageBrowser.py).
    storage_manage_->setEnabled(false);
    connect(storage_manage_, &QAction::triggered, this, &Window::showStorageManagement);
    tag_normalize_ = device_tools_menu_->addAction(QString{}); tag_normalize_->setObjectName("normalizeTags");       // :108
    tag_normalize_->setEnabled(false);
    connect(tag_normalize_, &QAction::triggered, this, &Window::showTagNormalization);
    photos_ = device_tools_menu_->addAction(QString{}); photos_->setObjectName("openPhotos");             // :109
    photos_->setEnabled(false);
    connect(photos_, &QAction::triggered, this, [this] { showCategory(kSidebarPhotoCategory); });
    device_tools_menu_->addSeparator();
    // Port maintenance commands of the open device; the reference keeps the
    // same operations behind its storage and tag dialogs.
    device_info_ = device_tools_menu_->addAction(QString{}); device_info_->setObjectName("deviceInfo");
    device_info_->setEnabled(false);
    connect(device_info_, &QAction::triggered, this, &Window::showDeviceInfo);
    integrity_ = device_tools_menu_->addAction(QString{}); integrity_->setObjectName("deviceIntegrity");
    integrity_->setEnabled(false);
    connect(integrity_, &QAction::triggered, this, &Window::checkDeviceIntegrity);
    protect_itunes_ = device_tools_menu_->addAction(QString{}); protect_itunes_->setObjectName("protectITunes");
    protect_itunes_->setEnabled(false);
    connect(protect_itunes_, &QAction::triggered, this, &Window::protectITunes);
    commit_counts_ = device_tools_menu_->addAction(QString{}); commit_counts_->setObjectName("commitPlayCounts");
    commit_counts_->setEnabled(false);
    connect(commit_counts_, &QAction::triggered, this, &Window::commitPlayCounts);
    remove_track_ = device_tools_menu_->addAction(QString{}); remove_track_->setObjectName("removeTrack");
    remove_track_->setEnabled(false);
    connect(remove_track_, &QAction::triggered, this, &Window::removeSelectedTrack);
    track_edit_ = device_tools_menu_->addAction(QString{}); track_edit_->setObjectName("editTrackInfo");
    track_edit_->setEnabled(false);
    connect(track_edit_, &QAction::triggered, this, &Window::editSelectedTrack);
    device->addSeparator();
    eject_ = device->addAction(QString{}); eject_->setObjectName("ejectDevice");                          // :111
    eject_->setEnabled(false);
    connect(eject_, &QAction::triggered, this, &Window::ejectDevice);



    auto help = header_menus_->addMenu(QString{}); help->setObjectName("helpMenu"); help_menu_ = help;
    open_logs_ = help->addAction(QString{}); open_logs_->setObjectName("openLogFolder");                 // :115
    connect(open_logs_, &QAction::triggered, this, &Window::openLogFolder);
    help->addSeparator();
    about_ = help->addAction(QString{});                                                                 // :117
    connect(about_, &QAction::triggered, this, [this] { QMessageBox::about(this, text("Über DeinTunes", "About DeinTunes"), text(
        "DeinTunes\nAutor: Michael Förtsch\nEigener Projektcode: MIT License\n\nBasiert auf iOpenPod von John Gibbons (MIT).\nQt 6: LGPL v3 / GPL v3.\n\nMediendateien lassen sich auf Musik, Podcasts oder Hörbücher ziehen; jede Übertragung wird bestätigt und schreibt die Gerätedatenbank nach einer Sicherung neu. PC-Daten stammen aus dem gespeicherten Mediathekindex.",
        "DeinTunes\nAuthor: Michael Förtsch\nProject code: MIT License\n\nBased on iOpenPod by John Gibbons (MIT).\nQt 6: LGPL v3 / GPL v3.\n\nThis C++ database viewer is read-only. PC data comes from the saved library index.")); });
    // Every menu re-derives its states when it opens (podsyncHeader.py:125-126
    // aboutToShow -> refresh_menu_actions).
    for (QMenu* menu : {file, new_menu_, podcasts, edit, playlist_menu_, marked_menu_, view,
                        view_local_menu_, view_device_menu_, podcast_view_menu_, playback, device,
                        device_tools_menu_, help})
        connect(menu, &QMenu::aboutToShow, this, &Window::refreshMenuActions);
    // ── shell (window_layout.py:20-84, podsyncHeader.py:18-30) ─────────────
    // Reference order: a 48 px header with brand and menus, then the library
    // pane, the content pane with its location bar and the device pane (the
    // sidebar) on the right.
    // ── style layer (design.hpp carries the tokens of gui/styles.py and
    // themes/podsync-dark.json; nothing paints itself in this port) ───────
    setStyleSheet(style::style_sheet());
    auto* header = new QWidget(this);
    header->setObjectName(QStringLiteral("podsyncHeader"));
    header->setFixedHeight(style::design::HEADER_HEIGHT);   // podsyncHeader.py:19
    auto* header_layout = new QHBoxLayout(header);
    header_layout->setContentsMargins(style::design::HEADER_MARGIN_H, style::design::HEADER_MARGIN_V,
                                      style::design::HEADER_MARGIN_H, style::design::HEADER_MARGIN_V); // podsyncHeader.py:22
    header_layout->setSpacing(style::design::HEADER_SPACING);  // podsyncHeader.py:23
    auto* brand = new QLabel(QStringLiteral("DeinTunes"), header);
    brand->setObjectName(QStringLiteral("headerBrand"));
    header_layout->addWidget(brand);
    // The menu bar sits in the header itself (podsyncHeader.py:31-33 adds it to
    // the header layout, window_layout.py:16 makes the header the menu widget).
    header_menus_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    header_layout->addWidget(header_menus_);
    header_layout->addStretch(1);
    // Connection indicator, right aligned (podsyncHeader.py:127-132).
    header_connection_ = new QLabel(header);
    header_connection_->setObjectName(QStringLiteral("headerConnection"));
    header_connection_->setAlignment(Qt::AlignCenter);
    header_layout->addWidget(header_connection_);

    auto body = new QWidget(this);
    auto shell = new QVBoxLayout(body);
    shell->setContentsMargins(0, 0, 0, 0); shell->setSpacing(0);
    shell->addWidget(header);
    auto* row = new QWidget;
    auto layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(0);
    shell->addWidget(row, 1);
    // ── library pane (window_layout.py:66, podsyncShell.py:10-48) ──────────
    auto* library_pane = new QWidget; library_pane->setObjectName(QStringLiteral("podsyncLibrary"));
    library_pane->setFixedWidth(style::design::LIBRARY_PANE_WIDTH);          // podsyncShell.py:15
    auto* library_layout = new QVBoxLayout(library_pane);
    library_layout->setContentsMargins(style::design::SIDEBAR_OUTER_MARGIN, style::design::SIDEBAR_OUTER_MARGIN,
                                       style::design::SIDEBAR_OUTER_MARGIN, style::design::SIDEBAR_OUTER_MARGIN); // podsyncShell.py:17
    library_layout->setSpacing(style::design::CONTROL_GAP);                  // podsyncShell.py:19
    auto* local_header = new QLabel; local_header->setObjectName(QStringLiteral("librarySectionLocal"));
    local_header->setTextFormat(Qt::PlainText); library_layout->addWidget(local_header);
    // The categories of "AUF DIESEM PC" open the library page (library_navigation).
    for (int index = 0; index < kSidebarCategoryCount; ++index) {
        auto* row = new QPushButton;
        row->setObjectName(QStringLiteral("libraryCategory%1").arg(index));
        row->setFlat(true); row->setCursor(Qt::PointingHandCursor);
        connect(row, &QPushButton::clicked, this, [this, index] { showCategory(index); });
        library_layout->addWidget(row);
    }
    auto* device_header = new QLabel; device_header->setObjectName(QStringLiteral("librarySectionDevice"));
    device_header->setTextFormat(Qt::PlainText); library_layout->addWidget(device_header);
    library_layout->addStretch(1);
    layout->addWidget(library_pane);
    // ── content pane (window_layout.py:56-62): location bar + page stack ────
    auto* content_pane = new QWidget; content_pane->setObjectName(QStringLiteral("contentPane"));
    auto* content_layout = new QVBoxLayout(content_pane);
    content_layout->setContentsMargins(0, 0, 0, 0); content_layout->setSpacing(0);
    auto* location = new QLabel; location->setObjectName(QStringLiteral("locationBar"));
    location->setTextFormat(Qt::PlainText);
    // libraryChrome.py:16 margins and :27 row height of the reference bar.
    location->setContentsMargins(style::design::PAGE_MARGIN, style::design::LOCATION_BAR_MARGIN_V,
                                 style::design::PAGE_MARGIN, style::design::LOCATION_BAR_MARGIN_V);
    location->setMinimumHeight(style::design::LOCATION_BAR_HEIGHT);
    content_layout->addWidget(location);
    // Reference: self.sidebar (window_layout.py:43/84) sits right of the content
    // inside the scrollable device pane.
    sidebar_ = new Sidebar(english_);
    auto* device_pane = new QScrollArea;                                   // window_layout.py:72
    device_pane->setObjectName(QStringLiteral("podsyncDevicePane"));
    device_pane->setWidgetResizable(true);
    device_pane->setFrameShape(QFrame::NoFrame);
    device_pane->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    device_pane->setFixedWidth(style::metrics::SIDEBAR_WIDTH + 18);        // window_layout.py:81
    device_pane->setWidget(sidebar_);
    device_pane_ = device_pane;
    central_ = new QStackedWidget; central_->setObjectName(QStringLiteral("centralStack"));
    content_layout->addWidget(central_, 1);
    layout->addWidget(content_pane, 1);
    layout->addWidget(device_pane_);

    // ── page 0: the device view (tree, table, filter, cover) ───────────────
    auto device_page = new QWidget; device_page->setObjectName(QStringLiteral("pageDevice"));
    device_page->setProperty("available", true);
    auto device_layout = new QVBoxLayout(device_page);
    device_layout->setContentsMargins(0, 0, 0, 0); device_layout->setSpacing(0);
    auto toolbar = new QWidget; auto top = new QHBoxLayout(toolbar); top->setContentsMargins(12, 8, 12, 8); top->setSpacing(12);
    heading_ = new QLabel; heading_->setObjectName("viewTitle"); heading_->setTextFormat(Qt::PlainText); heading_->setMinimumWidth(0); heading_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred); top->addWidget(heading_, 1);
    search_ = new QLineEdit; search_->setObjectName("librarySearch"); search_->setClearButtonEnabled(true); search_->setMinimumWidth(220); top->addWidget(search_); device_layout->addWidget(toolbar);
    auto split = new QSplitter(Qt::Horizontal); table_ = new QTableView; table_->setObjectName("trackTable"); tracks_ = new TrackModel(this); table_->setModel(tracks_);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows); table_->setSelectionMode(QAbstractItemView::ExtendedSelection); table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true); table_->setShowGrid(false); table_->setWordWrap(false); table_->verticalHeader()->hide(); table_->verticalHeader()->setDefaultSectionSize(28);
    table_->horizontalHeader()->setMinimumSectionSize(70); table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive); table_->horizontalHeader()->setStretchLastSection(false);
    table_->setColumnWidth(0, 320); table_->setColumnWidth(1, 190); table_->setColumnWidth(2, 220); table_->setColumnWidth(3, 82);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->setContextMenuPolicy(Qt::CustomContextMenu); connect(table_, &QWidget::customContextMenuRequested, this, [this](const QPoint& point) {
        if (table_->selectionModel()->selectedRows().isEmpty()) return;
        QMenu menu(this); menu.addAction(copy_); menu.exec(table_->viewport()->mapToGlobal(point));
    });
    tree_ = new QTreeView; tree_->setObjectName("sourceTree"); sources_ = new SourceModel(this); tree_->setModel(sources_); tree_->setHeaderHidden(true);
    tree_->setUniformRowHeights(true); tree_->setEditTriggers(QAbstractItemView::NoEditTriggers); tree_->setMinimumWidth(200); tree_->setMaximumWidth(340);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch); tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    pc_tree_ = new QTreeView; pc_tree_->setObjectName("pcSourceTree"); pc_sources_ = new SourceModel(this); pc_tree_->setModel(pc_sources_); pc_tree_->setHeaderHidden(true);
    pc_tree_->setUniformRowHeights(true); pc_tree_->setEditTriggers(QAbstractItemView::NoEditTriggers); pc_tree_->setMinimumWidth(190); pc_tree_->setMaximumWidth(300);
    pc_tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch); pc_tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    cover_ = new QLabel; cover_->setObjectName("coverPreview"); cover_->setAlignment(Qt::AlignCenter);
    cover_->setFixedSize(150, 150);
    cover_->hide();
    split->addWidget(pc_tree_); split->addWidget(table_); split->addWidget(tree_); split->addWidget(cover_);
    pc_tree_->hide(); tree_->hide();
    split->setStretchFactor(0, 0); split->setStretchFactor(1, 1); split->setStretchFactor(2, 0); split->setStretchFactor(3, 0);
    split->setSizes({210, 660, 250, 160}); device_layout->addWidget(split, 1);
    central_->addWidget(device_page); // kPageDevice

    // ── page 1: library list (reference mainContentStack index 0) ──────────
    // The port keeps one TrackModel for the open collection, so the page shows
    // that model instead of loading a second copy of the library.
    auto library_page = new QWidget; library_page->setObjectName(QStringLiteral("pageLibrary"));
    library_page->setProperty("available", true);
    auto page_layout = new QVBoxLayout(library_page);
    page_layout->setContentsMargins(12, 8, 12, 8); page_layout->setSpacing(6);
    auto* library_title = new QLabel; library_title->setObjectName(QStringLiteral("libraryPageTitle"));
    library_title->setTextFormat(Qt::PlainText); page_layout->addWidget(library_title);
    auto* library_table = new QTableView; library_table->setObjectName(QStringLiteral("libraryTable"));
    // The table sits behind a proxy so the album/artist list can filter it
    // without touching the library query (the source model stays the one virtual
    // TrackModel of the open collection).
    library_proxy_ = new QSortFilterProxyModel(this);
    library_proxy_->setSourceModel(tracks_);
    library_proxy_->setFilterCaseSensitivity(Qt::CaseSensitive);
    library_table->setModel(library_proxy_);
    library_table->setSelectionBehavior(QAbstractItemView::SelectRows); library_table->setSelectionMode(QAbstractItemView::SingleSelection);
    library_table->setEditTriggers(QAbstractItemView::NoEditTriggers); library_table->setAlternatingRowColors(true);
    library_table->setShowGrid(false); library_table->setWordWrap(false); library_table->verticalHeader()->hide();
    library_table->verticalHeader()->setDefaultSectionSize(24); library_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    library_table->setSortingEnabled(false); // the device page owns sorting
    // gui/widgets/MBListView.py: the reference header carries the sort direction
    // and fixed column widths, so the list is readable without stretching.
    library_table->horizontalHeader()->setSortIndicatorShown(true);
    library_table->horizontalHeader()->setSortIndicator(0, Qt::AscendingOrder);
    library_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    {
        const int widths[] = {280, 190, 190, 84};
        for (int column = 0; column < 4 && column < tracks_->columnCount(); ++column)
            library_table->setColumnWidth(column, widths[column]);
    }
    // Context menu of the library list (gui/widgets/trackContextMenu.py): the
    // same actions the device page offers, so both lists behave alike.
    library_table->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(library_table, &QWidget::customContextMenuRequested, this, [this, library_table](const QPoint& point) {
        QMenu menu(this);
        menu.addAction(copy_);
        menu.addSeparator();
        menu.addAction(playlist_add_);
        menu.addAction(playlist_remove_);
        menu.addSeparator();
        menu.addAction(playback_play_);
        menu.exec(library_table->viewport()->mapToGlobal(point));
    });
    // ── filter row of the library page (gui/widgets/gridHeaderBar.py) ──────
    // Search and sort belong to this page; both use the existing filter path
    // (the device page keeps its own field, the two stay in sync).
    auto* filter_row = new QWidget;
    auto* filter_layout = new QHBoxLayout(filter_row);
    filter_layout->setContentsMargins(0, 0, 0, 0); filter_layout->setSpacing(8);
    auto* library_filter = new QLineEdit; library_filter->setObjectName(QStringLiteral("libraryFilter"));
    library_filter->setClearButtonEnabled(true); library_filter->setMinimumWidth(220);
    filter_layout->addWidget(library_filter, 1);
    auto* library_sort = new QComboBox; library_sort->setObjectName(QStringLiteral("librarySort"));
    for (int index = 0; index < 4; ++index) library_sort->addItem(QString{});
    filter_layout->addWidget(library_sort);
    // View of the library list: titles, albums or artists (libraryChrome.py:30-33
    // names Albums and Artists as library categories of the reference).
    library_group_ = new QComboBox; library_group_->setObjectName(QStringLiteral("libraryGroup"));
    for (int index = 0; index < 3; ++index) library_group_->addItem(QString{});
    filter_layout->addWidget(library_group_);
    page_layout->addWidget(filter_row);
    connect(library_filter, &QLineEdit::textChanged, this, [this](const QString& value) {
        if (search_ && search_->text() != value) search_->setText(value);
    });
    connect(search_, &QLineEdit::textChanged, this, [this](const QString& value) {
        if (auto* field = findChild<QLineEdit*>(QStringLiteral("libraryFilter")); field && field->text() != value)
            field->setText(value);
    });
    // The reference sorts through its header bar; the port reuses the model's
    // requestSort so both tables follow one order.
    connect(library_sort, &QComboBox::currentIndexChanged, this, [this, library_table](int index) {
        if (index < 0 || !tracks_->requestSort) return;
        tracks_->requestSort(index, Qt::AscendingOrder);
        library_table->horizontalHeader()->setSortIndicator(index, Qt::AscendingOrder);
    });
    // ── detail column of the library page (gui/widgets/browserTrack) ───────
    auto* library_split = new QSplitter(Qt::Horizontal);
    // Album/artist list beside the table; the title view hides it.
    auto* group_pane = new QWidget; group_pane->setObjectName(QStringLiteral("libraryGroupPane"));
    group_pane->setMinimumWidth(180);
    auto* group_layout = new QVBoxLayout(group_pane);
    group_layout->setContentsMargins(0, 0, 6, 0); group_layout->setSpacing(4);
    library_groups_ = new QListWidget; library_groups_->setObjectName(QStringLiteral("libraryGroups"));
    group_layout->addWidget(library_groups_, 1);
    group_pane->hide();
    library_split->addWidget(group_pane);
    library_split->addWidget(library_table);
    auto* detail_pane = new QWidget; detail_pane->setObjectName(QStringLiteral("browserTrack"));
    detail_pane->setMinimumWidth(260);
    auto* detail_layout = new QVBoxLayout(detail_pane);
    detail_layout->setContentsMargins(8, 2, 8, 8); detail_layout->setSpacing(6);
    const auto detail_label = [&](const char* name, bool bold) {
        auto* label = new QLabel; label->setObjectName(QString::fromLatin1(name));
        label->setTextFormat(Qt::PlainText); label->setWordWrap(true); label->setMinimumWidth(0);
        if (bold) { QFont font = label->font(); font.setBold(true); font.setPointSize(font.pointSize() + 2); label->setFont(font); }
        detail_layout->addWidget(label);
        return label;
    };
    // Cover of the selected track (only a device track can name ArtworkDB art).
    auto* detail_cover = new QLabel; detail_cover->setObjectName(QStringLiteral("libraryDetailCover"));
    detail_cover->setAlignment(Qt::AlignCenter); detail_cover->setFixedSize(150, 150);
    detail_cover->hide(); detail_layout->addWidget(detail_cover);
    // The reference's detail column: every value the snapshot carries. Fields the
    // library does not have stay empty instead of showing a placeholder.
    detail_label("libraryDetailTitle", true);
    detail_label("libraryDetailArtist", false);
    detail_label("libraryDetailAlbum", false);
    detail_label("libraryDetailGenre", false);
    detail_label("libraryDetailYear", false);
    detail_label("libraryDetailDuration", false);
    detail_label("libraryDetailInfo", false);
    detail_label("libraryDetailHint", false);
    detail_layout->addStretch(1);
    library_split->addWidget(detail_pane);
    library_split->setStretchFactor(0, 0); library_split->setStretchFactor(1, 1); library_split->setStretchFactor(2, 0);
    library_split->setSizes({200, 660, 300});
    page_layout->addWidget(library_split, 1);
    connect(library_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex& current, const QModelIndex&) {
                // The proxy maps back to the row of the source model.
                const auto source = library_proxy_->mapToSource(current);
                updateLibraryDetail(source.isValid() ? source.row() : -1);
            });
    // The album/artist list filters the table and follows a new library.
    connect(library_group_, &QComboBox::currentIndexChanged, this, [this](int) {
        refreshLibraryGroups();
        applyLibraryGroup();
    });
    connect(library_groups_, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem*, QListWidgetItem*) { applyLibraryGroup(); });
    connect(tracks_, &QAbstractItemModel::modelReset, this, [this] {
        // A new library makes the queue's row numbers meaningless; a running
        // title keeps its place until it ends.
        if (!player_ || !player_->active()) {
            playback_queue_.clear();
            playback_index_ = -1;
        }
        refreshLibraryGroups();
        applyLibraryGroup();
    });
    central_->addWidget(library_page); // kPageLibrary

    // ── page 2: podcasts ───────────────────────────────────────────────────
    // The reference keeps podcast browsing inside its library pane
    // (window_layout.py:66); the port's pane is the dock of the device view, so
    // this page names it until the pane moves here.
    auto podcast_page = new QWidget; podcast_page->setObjectName(QStringLiteral("pagePodcasts"));
    podcast_page->setProperty("available", true);
    auto podcast_layout = new QVBoxLayout(podcast_page);
    podcast_layout->setContentsMargins(12, 8, 12, 8); podcast_layout->setSpacing(6);
    auto* podcast_title = new QLabel; podcast_title->setObjectName(QStringLiteral("podcastPageTitle"));
    podcast_title->setTextFormat(Qt::PlainText); podcast_layout->addWidget(podcast_title);
    auto* podcast_hint = new QLabel; podcast_hint->setObjectName(QStringLiteral("podcastPageHint"));
    podcast_hint->setTextFormat(Qt::PlainText); podcast_hint->setWordWrap(true); podcast_layout->addWidget(podcast_hint);
    // Manual feed poll (podcastBrowser toolbar): the automatic timer must not be
    // the only way to query an RSS feed. Same slot as the dock button, so both
    // entries behave identically.
    auto* podcast_page_refresh = new QPushButton; podcast_page_refresh->setObjectName(QStringLiteral("podcastPageRefresh"));
    podcast_page_refresh->setMaximumWidth(220);
    connect(podcast_page_refresh, &QPushButton::clicked, this, &Window::refreshAllPodcasts);
    podcast_layout->addWidget(podcast_page_refresh);
    // The subscriptions themselves (podcastBrowser.py lists feeds above their
    // episodes). Both views share the models of the device dock, so one
    // selection and one refresh state drive both places.
    // Models of the podcast lists; the device dock below shows the same data.
    podcast_feeds_ = new PodcastFeedModel(this);
    podcast_episodes_ = new PodcastEpisodeModel(this);
    // Both episode tables share one filter: "Nur ungespielte Folgen".
    podcast_episode_filter_ = new PodcastEpisodeFilter(this);
    podcast_episode_filter_->setSourceModel(podcast_episodes_);
    // The page browses the catalogue as a tree: shows with their episodes below
    // (podcastTree.py). The dock keeps the two tables the row actions read.
    podcast_tree_ = new PodcastTreeModel(this);
    podcast_tree_view_ = new QTreeView;
    podcast_tree_view_->setObjectName(QStringLiteral("podcastPageTree"));
    podcast_tree_view_->setModel(podcast_tree_);
    podcast_tree_view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    podcast_tree_view_->setSelectionMode(QAbstractItemView::SingleSelection);
    podcast_tree_view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    podcast_tree_view_->setAlternatingRowColors(true);
    podcast_tree_view_->setWordWrap(false);
    podcast_tree_view_->setUniformRowHeights(true);
    podcast_tree_view_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    podcast_tree_view_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    podcast_tree_view_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    podcast_tree_view_->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    podcast_layout->addWidget(podcast_tree_view_, 1);
    // One selection for both places: a tree row selects the same feed and episode
    // the dock and the actions read.
    connect(podcast_tree_view_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex& current, const QModelIndex&) {
                selectPodcastTreeRow(current);
            });
    // An expanded episode shows its description as one spanned line
    // (podcastTree.py:161-166).
    connect(podcast_tree_view_, &QTreeView::expanded, this, [this](const QModelIndex& index) {
        if (!podcast_tree_ || !podcast_tree_view_) return;
        const auto place = podcast_tree_->location(index);
        if (place.isShow() || place.episode < 0) return;
        if (podcast_tree_->rowCount(index) > 0)
            podcast_tree_view_->setFirstColumnSpanned(0, index, true);
    });
    podcast_layout->addStretch(1);
    central_->addWidget(podcast_page); // kPagePodcasts

    // ── page 3: the read-only sync preview ─────────────────────────────────
    // The reference shows its review before a sync (gui/syncReview.py); the port
    // previews what the podcast storage rules would change and touches nothing.
    auto sync_page = new QWidget; sync_page->setObjectName(QStringLiteral("pageSync"));
    sync_page->setProperty("available", true);
    auto sync_layout = new QVBoxLayout(sync_page);
    sync_layout->setContentsMargins(12, 8, 12, 8); sync_layout->setSpacing(6);
    auto* sync_title = new QLabel; sync_title->setObjectName(QStringLiteral("syncPageTitle"));
    sync_title->setTextFormat(Qt::PlainText); sync_layout->addWidget(sync_title);
    auto* sync_text = new QLabel; sync_text->setObjectName(QStringLiteral("syncPlanText"));
    sync_text->setTextFormat(Qt::PlainText); sync_text->setWordWrap(true);
    sync_text->setAlignment(Qt::AlignTop); sync_text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sync_layout->addWidget(sync_text, 1);
    // ── library sync (sync_policy.py modes + the read-only review) ─────────
    auto* library_row = new QWidget;
    auto* library_sync_layout = new QHBoxLayout(library_row);
    library_sync_layout->setContentsMargins(0, 4, 0, 0); library_sync_layout->setSpacing(8);
    auto* library_mode_label = new QLabel; library_mode_label->setObjectName(QStringLiteral("librarySyncModeLabel"));
    library_mode_label->setTextFormat(Qt::PlainText);
    library_sync_layout->addWidget(library_mode_label);
    library_sync_mode_ = new QComboBox; library_sync_mode_->setObjectName(QStringLiteral("librarySyncMode"));
    for (int index = 0; index < 3; ++index) library_sync_mode_->addItem(QString{});
    library_sync_mode_->setEnabled(false);
    library_sync_mode_->setToolTip(QStringLiteral("manual | mirror | session"));
    library_sync_layout->addWidget(library_sync_mode_);
    // "Sync-Vorschau" of the reference: compare the folders with the device and
    // show what would change. Applying it belongs to the next slice.
    library_sync_button_ = new QPushButton; library_sync_button_->setObjectName(QStringLiteral("librarySyncReview"));
    library_sync_button_->setEnabled(false);
    library_sync_layout->addWidget(library_sync_button_);
    library_sync_layout->addStretch(1);
    sync_layout->addWidget(library_row);
    auto* library_hint = new QLabel; library_hint->setObjectName(QStringLiteral("librarySyncHint"));
    library_hint->setTextFormat(Qt::PlainText); library_hint->setWordWrap(true); library_hint->setEnabled(false);
    sync_layout->addWidget(library_hint);
    // ── playlist sync (the playlist files of the configured folders) ────────
    // sync_playlist_files.py + sync_playlist_planner.py: the managed playlists
    // are compared with the device and the plan is committed as one database
    // draft. The row mirrors the library sync row above.
    auto* playlist_row = new QWidget;
    auto* playlist_sync_layout = new QHBoxLayout(playlist_row);
    playlist_sync_layout->setContentsMargins(0, 4, 0, 0); playlist_sync_layout->setSpacing(8);
    auto* playlist_scope_label = new QLabel; playlist_scope_label->setObjectName(QStringLiteral("playlistSyncScopeLabel"));
    playlist_scope_label->setTextFormat(Qt::PlainText);
    playlist_sync_layout->addWidget(playlist_scope_label);
    playlist_sync_scope_ = new QComboBox; playlist_sync_scope_->setObjectName(QStringLiteral("playlistSyncScope"));
    for (int index = 0; index < 2; ++index) playlist_sync_scope_->addItem(QString{});
    playlist_sync_scope_->setEnabled(false);
    playlist_sync_scope_->setToolTip(QStringLiteral("all | selected"));
    playlist_sync_layout->addWidget(playlist_sync_scope_);
    playlist_sync_button_ = new QPushButton; playlist_sync_button_->setObjectName(QStringLiteral("playlistSyncReview"));
    playlist_sync_button_->setEnabled(false);
    playlist_sync_layout->addWidget(playlist_sync_button_);
    playlist_sync_layout->addStretch(1);
    sync_layout->addWidget(playlist_row);
    auto* playlist_hint = new QLabel; playlist_hint->setObjectName(QStringLiteral("playlistSyncHint"));
    playlist_hint->setTextFormat(Qt::PlainText); playlist_hint->setWordWrap(true); playlist_hint->setEnabled(false);
    sync_layout->addWidget(playlist_hint);
    connect(playlist_sync_button_, &QPushButton::clicked, this, &Window::showPlaylistSyncReview);
    // Leaving "Nur Auswahl" drops the remembered checklist, so a later switch
    // back starts from "everything" again instead of a stale narrow set.
    connect(playlist_sync_scope_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index != 1) {
            playlist_sync_restrict_ = false;
            playlist_sync_selection_.clear();
        }
        refreshPlaylistSyncControls();
    });
    // The mode is stored per device (sync_policy.py:42-75); the preview itself
    // never writes to the iPod.
    connect(library_sync_mode_, &QComboBox::currentIndexChanged, this, [this](int index) {
        const auto root = deviceRoot();
        if (!root) return;
        QString error;
        const auto key = device_policy_key(*root, error);
        if (key.isEmpty()) return;
        SyncPolicyStore store(sync_policy_database_path(settings_store_.directory()));
        if (!store.open(error)) return;
        auto policy = store.get(key);
        policy.music = index == 1 ? SyncMode::mirror
                                  : (index == 2 ? SyncMode::session : SyncMode::manual);
        if (policy.folders.empty())
            policy.folders = normalize_media_folder_entries(settings_store_.mediaFolders());
        (void)store.save(key, policy, error);
        refreshLibrarySyncControls();
    });
    connect(library_sync_button_, &QPushButton::clicked, this, &Window::showLibrarySyncReview);
    auto* sync_note = new QLabel; sync_note->setObjectName(QStringLiteral("syncPageNote"));
    sync_note->setTextFormat(Qt::PlainText); sync_note->setWordWrap(true); sync_note->setEnabled(false);
    sync_layout->addWidget(sync_note);
    central_->addWidget(sync_page); // kPageSync

    // ── page 4: photos (structure of gui/widgets/photoBrowser.py) ──────────
    // Header with the album action, then the reference's three panes: albums,
    // the photo grid and the inspector. Writing is not ported, so the actions
    // stay visibly disabled.
    auto photo_page = new QWidget; photo_page->setObjectName(QStringLiteral("pagePhotos"));
    photo_page->setProperty("available", true);
    auto photo_layout = new QVBoxLayout(photo_page);
    photo_layout->setContentsMargins(0, 0, 0, 0); photo_layout->setSpacing(0);
    auto photo_header = new QWidget; auto photo_top = new QHBoxLayout(photo_header);
    photo_top->setContentsMargins(12, 8, 12, 8); photo_top->setSpacing(8);
    auto* photo_title = new QLabel; photo_title->setObjectName(QStringLiteral("photoPageTitle"));
    photo_title->setTextFormat(Qt::PlainText); photo_top->addWidget(photo_title);
    auto* photo_new_album = new QPushButton; photo_new_album->setObjectName(QStringLiteral("photoNewAlbum"));
    photo_new_album->setEnabled(false); photo_top->addWidget(photo_new_album);
    // "Fotos hinzufügen" (translations.json): the port imports single pictures
    // into the device instead of a full PC photo sync.
    auto* photo_add = new QPushButton; photo_add->setObjectName(QStringLiteral("photoAdd"));
    photo_add->setEnabled(false); photo_top->addWidget(photo_add);
    photo_top->addStretch(1);
    photo_layout->addWidget(photo_header);
    auto photo_split = new QSplitter(Qt::Horizontal);
    auto* album_pane = new QWidget; album_pane->setMinimumWidth(220);
    auto album_layout = new QVBoxLayout(album_pane);
    album_layout->setContentsMargins(8, 2, 8, 8); album_layout->setSpacing(4);
    auto* album_title = new QLabel; album_title->setObjectName(QStringLiteral("photoAlbumsTitle"));
    album_title->setTextFormat(Qt::PlainText); album_layout->addWidget(album_title);
    auto* album_list = new QListWidget; album_list->setObjectName(QStringLiteral("photoAlbums"));
    album_layout->addWidget(album_list, 1);
    photo_split->addWidget(album_pane);
    auto* grid = new QListWidget; grid->setObjectName(QStringLiteral("photoGrid"));
    grid->setViewMode(QListView::IconMode); grid->setResizeMode(QListView::Adjust);
    grid->setMovement(QListView::Static); grid->setUniformItemSizes(true);
    grid->setIconSize(QSize(96, 96)); grid->setGridSize(QSize(112, 128)); grid->setWordWrap(true);
    grid->setSelectionMode(QAbstractItemView::SingleSelection);
    photo_split->addWidget(grid);
    auto* viewer_pane = new QWidget; viewer_pane->setMinimumWidth(220);
    auto viewer_layout = new QVBoxLayout(viewer_pane);
    viewer_layout->setContentsMargins(8, 2, 8, 8); viewer_layout->setSpacing(6);
    auto* viewer_title = new QLabel; viewer_title->setObjectName(QStringLiteral("photoViewerTitle"));
    viewer_title->setTextFormat(Qt::PlainText); viewer_title->setWordWrap(true);
    viewer_layout->addWidget(viewer_title);
    auto* viewer_preview = new QLabel; viewer_preview->setObjectName(QStringLiteral("photoViewerPreview"));
    viewer_preview->setAlignment(Qt::AlignCenter); viewer_preview->setMinimumHeight(120);
    viewer_layout->addWidget(viewer_preview);
    auto* viewer_summary = new QLabel; viewer_summary->setObjectName(QStringLiteral("photoViewerSummary"));
    viewer_summary->setTextFormat(Qt::PlainText); viewer_summary->setWordWrap(true);
    viewer_layout->addWidget(viewer_summary);
    const auto viewer_button = [&](const char* name) {
        auto* button = new QPushButton; button->setObjectName(QString::fromLatin1(name));
        button->setEnabled(false); viewer_layout->addWidget(button); return button;
    };
    viewer_button("photoExport"); viewer_button("photoAddToAlbum");
    viewer_button("photoRemoveFromAlbum"); viewer_button("photoDelete");
    viewer_layout->addStretch(1);
    photo_split->addWidget(viewer_pane);
    photo_split->setStretchFactor(0, 0); photo_split->setStretchFactor(1, 1); photo_split->setStretchFactor(2, 0);
    photo_split->setSizes({240, 760, 340});
    photo_layout->addWidget(photo_split, 1);
    // Footer note of the page: it names what the port really offers
    // (single-photo import) and what is still missing.
    auto* photo_note = new QLabel; photo_note->setObjectName(QStringLiteral("photoPageNote"));
    photo_note->setTextFormat(Qt::PlainText); photo_note->setWordWrap(true); photo_note->setEnabled(false);
    photo_layout->addWidget(photo_note);
    central_->addWidget(photo_page); // kPagePhotos
    connect(grid, &QListWidget::currentItemChanged, this, [this](QListWidgetItem*, QListWidgetItem*) {
        updatePhotoSelection();
    });
    connect(findChild<QPushButton*>(QStringLiteral("photoExport")), &QPushButton::clicked, this,
            &Window::exportPhoto);
    connect(findChild<QPushButton*>(QStringLiteral("photoNewAlbum")), &QPushButton::clicked, this,
            &Window::createPhotoAlbum);
    connect(findChild<QPushButton*>(QStringLiteral("photoAddToAlbum")), &QPushButton::clicked, this,
            &Window::addPhotoToAlbum);
    connect(findChild<QPushButton*>(QStringLiteral("photoRemoveFromAlbum")), &QPushButton::clicked, this,
            &Window::removePhotoFromAlbum);
    connect(findChild<QPushButton*>(QStringLiteral("photoDelete")), &QPushButton::clicked, this,
            &Window::deletePhoto);
    connect(findChild<QPushButton*>(QStringLiteral("photoAdd")), &QPushButton::clicked, this,
            &Window::addPhotos);
    connect(album_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem*, QListWidgetItem*) {
        updatePhotoSelection();
    });

    // ── page 5: the settings file of the port (settings_store.hpp) ─────────
    // Reference: the settings page writes settings.json through its settings
    // service. The port interprets ui_language, theme_mode and log_dir and keeps
    // every other key of the file (settings_persistence.py:80-145).
    auto settings_page = new QWidget; settings_page->setObjectName(QStringLiteral("pageSettings"));
    settings_page->setProperty("available", true);
    auto settings_layout = new QVBoxLayout(settings_page);
    settings_layout->setContentsMargins(12, 8, 12, 8); settings_layout->setSpacing(6);
    auto* settings_title = new QLabel; settings_title->setObjectName(QStringLiteral("settingsPageTitle"));
    settings_title->setTextFormat(Qt::PlainText); settings_layout->addWidget(settings_title);
    auto* settings_note = new QLabel; settings_note->setObjectName(QStringLiteral("settingsPageNote"));
    settings_note->setTextFormat(Qt::PlainText); settings_note->setWordWrap(true);
    settings_layout->addWidget(settings_note);
    auto* settings_form = new QFormLayout;
    settings_form->setContentsMargins(0, 8, 0, 0); settings_form->setSpacing(8);
    const auto form_label = [](const char* name) {
        auto* label = new QLabel; label->setObjectName(QString::fromLatin1(name));
        label->setTextFormat(Qt::PlainText); label->setMinimumWidth(0);
        return label;
    };
    settings_language_ = new QComboBox; settings_language_->setObjectName(QStringLiteral("settingsLanguage"));
    settings_language_->addItems({QStringLiteral("Deutsch"), QStringLiteral("English")});
    settings_form->addRow(form_label("settingsLanguageLabel"), settings_language_);
    settings_theme_ = new QComboBox; settings_theme_->setObjectName(QStringLiteral("settingsTheme"));
    for (int index = 0; index < 3; ++index) settings_theme_->addItem(QString{});
    settings_form->addRow(form_label("settingsThemeLabel"), settings_theme_);
    settings_log_ = new QLineEdit; settings_log_->setObjectName(QStringLiteral("settingsLogDir"));
    settings_log_->setClearButtonEnabled(true);
    auto* log_row = new QWidget; auto* log_layout = new QHBoxLayout(log_row);
    log_layout->setContentsMargins(0, 0, 0, 0); log_layout->setSpacing(8);
    log_layout->addWidget(settings_log_, 1);
    auto* log_browse = new QPushButton; log_browse->setObjectName(QStringLiteral("settingsLogBrowse"));
    log_layout->addWidget(log_browse);
    settings_form->addRow(form_label("settingsLogLabel"), log_row);
    auto* settings_path_label = new QLabel; settings_path_label->setObjectName(QStringLiteral("settingsPath"));
    settings_path_label->setTextFormat(Qt::PlainText); settings_path_label->setWordWrap(true);
    settings_path_label->setMinimumWidth(0);
    settings_form->addRow(form_label("settingsPathLabel"), settings_path_label);
    settings_layout->addLayout(settings_form);
    auto* settings_status = new QLabel; settings_status->setObjectName(QStringLiteral("settingsStatus"));
    settings_status->setTextFormat(Qt::PlainText); settings_status->setWordWrap(true);
    settings_layout->addWidget(settings_status);
    settings_layout->addStretch(1);
    central_->addWidget(settings_page); // kPageSettings
    // The file is read once; the controls show what the port will apply.
    settings_store_.load();
    settings_path_label->setText(settings_store_.path());
    {
        QSignalBlocker block(settings_language_);
        settings_language_->setCurrentIndex(settings_store_.language() == QLatin1String("en") ? 1 : 0);
    }
    {
        const auto mode = settings_store_.themeMode();
        QSignalBlocker block(settings_theme_);
        settings_theme_->setCurrentIndex(mode == QLatin1String("light") ? 1 : mode == QLatin1String("dark") ? 2 : 0);
    }
    settings_log_->setText(settings_store_.logDirectory());
    // Every change is stored immediately, like the reference's settings service.
    connect(settings_language_, &QComboBox::currentIndexChanged, this, [this](int index) {
        settings_store_.setLanguage(index == 1 ? QStringLiteral("en") : QStringLiteral("de"));
        commitSettings();
        setEnglish(index == 1);
    });
    connect(settings_theme_, &QComboBox::currentIndexChanged, this, [this](int index) {
        const auto mode = index == 1 ? QStringLiteral("light")
                          : index == 2 ? QStringLiteral("dark")
                                       : QStringLiteral("auto");
        settings_store_.setThemeMode(mode);
        commitSettings();
        QGuiApplication::styleHints()->setColorScheme(index == 1 ? Qt::ColorScheme::Light
                                                    : index == 2 ? Qt::ColorScheme::Dark
                                                                 : Qt::ColorScheme::Unknown);
    });
    connect(settings_log_, &QLineEdit::editingFinished, this, [this] {
        settings_store_.setLogDirectory(settings_log_->text().trimmed());
        commitSettings();
    });
    connect(log_browse, &QPushButton::clicked, this, [this] {
        const auto folder = QFileDialog::getExistingDirectory(
            this, text("Protokollordner", "Log folder"), settings_log_->text());
        if (folder.isEmpty()) return;
        settings_log_->setText(folder);
        settings_store_.setLogDirectory(folder);
        commitSettings();
    });
    setCentralWidget(body);

    progress_ = new QProgressBar; progress_->setRange(0, 0); progress_->setMaximumWidth(110); progress_->setMaximumHeight(12); progress_->setTextVisible(false); statusBar()->addPermanentWidget(progress_); progress_->hide();
    transfer_ = std::make_unique<TransferController>();
    // ── podcast pane: subscriptions of the device, their episodes, transfers ──
    podcast_dock_ = new QDockWidget(this); podcast_dock_->setObjectName("podcastDock");
    podcast_dock_->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    auto pane = new QWidget; auto pane_layout = new QVBoxLayout(pane); pane_layout->setContentsMargins(8, 8, 8, 8); pane_layout->setSpacing(6);
    auto buttons = new QHBoxLayout; buttons->setSpacing(8);
    const auto addButton = [&](const char* name) {
        auto* button = new QPushButton; button->setObjectName(name); buttons->addWidget(button); return button;
    };
    podcast_subscribe_button_ = addButton("podcastSubscribe");
    podcast_refresh_button_ = addButton("podcastRefresh");
    podcast_download_button_ = addButton("podcastDownload");
    podcast_send_button_ = addButton("podcastSend");
    podcast_remove_button_ = addButton("podcastRemove");
    podcast_settings_button_ = addButton("podcastSettings");
    podcast_apply_button_ = addButton("podcastApply");
    buttons->addStretch(1); pane_layout->addLayout(buttons);
    // The models live with the podcast page above; the dock only shows them.
    podcast_feed_table_ = new QTableView; podcast_feed_table_->setObjectName("podcastFeeds"); podcast_feed_table_->setModel(podcast_feeds_);
    podcast_episode_table_ = new QTableView; podcast_episode_table_->setObjectName("podcastEpisodes"); podcast_episode_table_->setModel(podcast_episode_filter_);
    for (auto* view : {podcast_feed_table_, podcast_episode_table_}) {
        view->setSelectionBehavior(QAbstractItemView::SelectRows); view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->setEditTriggers(QAbstractItemView::NoEditTriggers); view->setAlternatingRowColors(true); view->setShowGrid(false);
        view->setWordWrap(false); view->verticalHeader()->hide(); view->verticalHeader()->setDefaultSectionSize(24);
        view->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    }
    pane_layout->addWidget(podcast_feed_table_, 1);
    pane_layout->addWidget(podcast_episode_table_, 2);
    podcast_progress_ = new QProgressBar; podcast_progress_->setObjectName("podcastProgress"); podcast_progress_->setRange(0, 0);
    podcast_progress_->setTextVisible(false); podcast_progress_->setMaximumHeight(12); podcast_progress_->hide(); pane_layout->addWidget(podcast_progress_);
    podcast_status_ = new QLabel; podcast_status_->setObjectName("podcastStatus"); podcast_status_->setWordWrap(true);
    podcast_status_->setTextFormat(Qt::PlainText); pane_layout->addWidget(podcast_status_);
    podcast_dock_->setWidget(pane); addDockWidget(Qt::BottomDockWidgetArea, podcast_dock_);
    podcast_dock_->resize(podcast_dock_->width(), 260); podcast_dock_->hide();
    connect(podcast_dock_, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (podcast_show_ && podcast_show_->isChecked() != visible) podcast_show_->setChecked(visible);
        // "Podcast-Reiheneinstellungen" (podsyncHeader.py:54) mirrors the same
        // feed settings pane.
        if (podcast_row_settings_ && podcast_row_settings_->isChecked() != visible)
            podcast_row_settings_->setChecked(visible);
    });
    connect(podcast_feed_table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex&) { refreshPodcastViews(); });
    connect(podcast_subscribe_button_, &QPushButton::clicked, this, &Window::subscribePodcast);
    connect(podcast_refresh_button_, &QPushButton::clicked, this, &Window::refreshPodcast);
    connect(podcast_download_button_, &QPushButton::clicked, this, &Window::downloadPodcast);
    connect(podcast_send_button_, &QPushButton::clicked, this, &Window::sendPodcastToDevice);
    connect(podcast_remove_button_, &QPushButton::clicked, this, &Window::removePodcast);
    connect(podcast_settings_button_, &QPushButton::clicked, this, &Window::editPodcastSettings);
    connect(podcast_apply_button_, &QPushButton::clicked, this, &Window::applyPodcastSlots);
    podcast_poll_.setInterval(120); connect(&podcast_poll_, &QTimer::timeout, this, &Window::pollPodcasts);
    playback_poll_.setInterval(500); connect(&playback_poll_, &QTimer::timeout, this, &Window::pollPlayback);
    cancel_ = new QAction(this); cancel_->setShortcut(QKeySequence(Qt::Key_Escape)); addAction(cancel_); connect(cancel_, &QAction::triggered, this, [this] {
        if (transfer_->progress().active()) { transfer_->cancel(); return; }
        if (podcasts_ && podcasts_->progress().active()) { podcast_refresh_next_ = -1; podcasts_->cancel(); return; }
        if (import_running_) { if (import_stop_) import_stop_->request_stop(); return; }
        debounce_.stop(); reader_.cancel();
    });
    // Media files can be dropped onto "Music", "Podcasts" or "Audiobooks" of the
    // open device. The drop only starts a confirmed, cancelled-safe transfer.
    tree_->viewport()->setAcceptDrops(true);
    tree_->viewport()->installEventFilter(this);
    transfer_poll_.setInterval(120); connect(&transfer_poll_, &QTimer::timeout, this, &Window::pollTransfer);
    import_poll_.setInterval(120); connect(&import_poll_, &QTimer::timeout, this, &Window::pollImport);
    integrity_poll_.setInterval(120); connect(&integrity_poll_, &QTimer::timeout, this, &Window::pollIntegrity);
    debounce_.setSingleShot(true); debounce_.setInterval(180); connect(&debounce_, &QTimer::timeout, this, [this] {
        if (!snapshot_ || opening_) return;
        auto filter = requested_; filter.search = search_->text().toUtf8().toStdString(); submit(std::move(filter));
    });
    connect(search_, &QLineEdit::textChanged, this, [this] { if (snapshot_ && !opening_) debounce_.start(); });
    tracks_->requestSort = [this](int column, Qt::SortOrder order) {
        if (!snapshot_ || opening_ || column < 0 || column > 3) return;
        const TrackSort sorts[]{TrackSort::title, TrackSort::artist, TrackSort::album, TrackSort::duration};
        auto filter = requested_; filter.sort = sorts[column]; filter.ascending = order == Qt::AscendingOrder; submit(std::move(filter));
    };
    table_->horizontalHeader()->setSortIndicator(0, Qt::AscendingOrder); table_->setSortingEnabled(true);
    copy_->setEnabled(false); connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        copy_->setEnabled(table_->selectionModel()->hasSelection());
        updateDeviceActions();
        updatePlaylistActions();
        updatePlaybackActions();
        updateCover(table_->currentIndex().row());
    });
    connect(table_, &QTableView::doubleClicked, this, [this](const QModelIndex&) { playSelected(); });
    connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        activateSource(false, current);
    });
    connect(pc_tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) { activateSource(true, current); });
    poll_.setInterval(20); connect(&poll_, &QTimer::timeout, this, &Window::poll);
    close_->setEnabled(false); search_->setEnabled(false);
    // Nothing is open yet: the podcast actions start disabled instead of
    // offering a subscription that has nowhere to be stored.
    refreshPodcastViews();
    // Sidebar categories select the pages (app.py:1126-1134). The reference
    // starts on "Tracks" (sidebar.py:1083); the port opens its index-0 page.
    sidebar_->category_changed = [this](int category) { showCategory(category); };
    sidebar_->selectCategory(kSidebarDeviceCategory);
    restore_category_ = kSidebarDeviceCategory;
    setEnglish(english_);
    // The stored counter mode of the podcast rows (settings.json).
    applyPodcastBadge(settings_store_.podcastBadge());
}
QString Window::text(const char* german, const char* english) const { return QString::fromUtf8(english_ ? english : german); }
void Window::setEnglish(bool english) {
    QCoreApplication::removeTranslator(&translation_);
    if (!english && (translation_.load("qtbase_de", QCoreApplication::applicationDirPath() + "/translations") || translation_.load("qtbase_de", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))) QCoreApplication::installTranslator(&translation_);
    english_ = english; retranslate();
    QSignalBlocker block(tree_->selectionModel()), pc_block(pc_tree_->selectionModel());
    sources_->language(english); pc_sources_->language(english); tree_->expand(sources_->index(0, 0)); pc_tree_->expand(pc_sources_->index(0, 0));
    if (snapshot_) {
        auto active_tree = snapshot_->host_index ? pc_tree_ : tree_; auto model = snapshot_->host_index ? pc_sources_ : sources_;
        const auto selected = model->indexForFilter(committed_); active_tree->setCurrentIndex(selected); active_tree->expand(selected.parent());
    }
}
void Window::retranslate() {
    // ── menu titles and entries (podsyncHeader.py:36-133; the labels are the
    // German sources of assets/translations.json with their English entries) ──
    file_menu_->setTitle(text("&Datei", "&File"));
    edit_menu_->setTitle(text("&Bearbeiten", "&Edit"));
    view_menu_->setTitle(text("&Ansicht", "&View"));
    playback_menu_->setTitle(text("&Steuerung", "&Playback"));
    device_menu_->setTitle(text("&iPod", "&iPod"));
    help_menu_->setTitle(text("&Hilfe", "&Help"));
    new_menu_->setTitle(text("Neu", "New"));
    new_playlist_->setText(text("Playlist…", "Playlist…"));
    new_smart_playlist_->setText(text("Intelligente Playlist…", "Smart playlist…"));
    if (preset_menu_ != nullptr)
        preset_menu_->setTitle(text("Intelligente Playlist aus Vorlage",
                                    "Smart playlist from template"));
    add_files_->setText(text("Dateien zur Mediathek hinzufügen…", "Add files to library…"));
    import_->setText(text("Ordner zur Mediathek hinzufügen…", "Add folder to library…"));
    music_folders_->setText(text("Musikordner festlegen…", "Choose music folders…"));
    library_maintenance_->setText(text("Lokale Mediathek sichern / übernehmen…", "Back up / import local library…"));
    delete_selection_->setText(text("Auswahl löschen…", "Delete selection…"));
    playlist_menu_->setTitle(text("Playlist", "Playlist"));
    playlist_rules_->setText(text("Regeln bearbeiten…", "Edit rules…"));
    playlist_delete_->setText(text("Playlist löschen…", "Delete playlist…"));
    podcast_row_settings_->setText(text("Podcast-Reiheneinstellungen", "Podcast show settings"));
    marked_menu_->setTitle(text("Lokale Titel für intelligente Playlists", "Local tracks for smart playlists"));
    marked_check_->setText(text("Auswahl markieren", "Check selection"));
    marked_uncheck_->setText(text("Markierung der Auswahl aufheben", "Uncheck selection"));
    settings_->setText(text("Einstellungen…", "Settings…"));
    overview_->setText(text("Bibliotheksübersicht", "Library overview"));
    view_local_menu_->setTitle(text("Auf diesem PC", "On this PC"));
    view_device_menu_->setTitle(text("Auf diesem iPod", "On this iPod"));
    for (int index = 0; index < kMediaCategoryCount; ++index) {
        const QString name = text(categories_de[index], categories_en[index]);
        if (view_local_actions_[index]) view_local_actions_[index]->setText(name);
        if (view_device_actions_[index]) view_device_actions_[index]->setText(name);
    }
    podcast_view_menu_->setTitle(text("Podcastdarstellung", "Podcast view"));
    podcast_series_->setText(text("Podcastreihen", "Podcast shows"));
    podcast_latest_->setText(text("Neueste Podcasts", "Latest podcasts"));
    podcast_unplayed_->setText(text("Nur ungespielte Folgen", "Only unplayed episodes"));
    if (podcast_badge_menu_) podcast_badge_menu_->setTitle(text("Zähler bei Podcastreihen", "Podcast show badges"));
    if (podcast_badge_unplayed_) podcast_badge_unplayed_->setText(text("Ungehört", "Unplayed"));
    if (podcast_badge_not_transferred_)
        podcast_badge_not_transferred_->setText(text("Noch nicht auf diesem iPod", "Not on this iPod"));
    quick_actions_->setText(text("Schnell-Buttons in Zeilen", "Quick actions in rows"));
    theme_menu_->setTitle(text("Erscheinungsbild", "Appearance"));
    const char* de[]{"System", "Hell", "Dunkel"}, *en[]{"System", "Light", "Dark"};
    for (int i = 0; i < 3; ++i) findChild<QAction*>(QStringLiteral("theme%1").arg(i))->setText(QString::fromUtf8(english_ ? en[i] : de[i]));
    language_menu_->setTitle(text("Sprache / Language", "Sprache / Language"));
    findChild<QAction*>(QStringLiteral("language%1").arg(english_ ? 1 : 0))->setChecked(true);
    podcast_menu_->setTitle(text("Podcasts", "Podcasts"));
    podcast_show_->setText(text("Podcast-Abos anzeigen", "Show podcast subscriptions"));
    podcast_subscribe_->setText(text("Podcast abonnieren…", "Subscribe to podcast…"));
    podcast_refresh_->setText(text("Alle Feeds aktualisieren", "Refresh All Feeds"));
    podcast_download_->setText(text("Ausgewählte Folgen laden", "Download selected episodes"));
    podcast_send_->setText(text("Folge auf den iPod übertragen…", "Send episode to the iPod…"));
    podcast_remove_->setText(text("Ausgewählte Abonnements beenden…", "Unsubscribe selected podcasts…"));
    podcast_settings_->setText(text("Ablage-Einstellungen…", "Storage settings…"));
    podcast_apply_->setText(text("Ablage anwenden…", "Apply storage rules…"));
    podcast_subscribe_button_->setText(text("Abo hinzufügen…", "Add…"));
    podcast_refresh_button_->setText(text("Aktualisieren", "Refresh"));
    podcast_download_button_->setText(text("Herunterladen…", "Download…"));
    podcast_send_button_->setText(text("Auf den iPod…", "To the iPod…"));
    podcast_remove_button_->setText(text("Entfernen", "Remove"));
    podcast_settings_button_->setText(text("Einstellungen…", "Settings…"));
    podcast_apply_button_->setText(text("Ablage anwenden…", "Apply…"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("podcastPageRefresh")))
        button->setText(text("Feeds aktualisieren", "Refresh feeds"));
    podcast_dock_->setWindowTitle(text("Podcast-Abos", "Podcast subscriptions"));
    // The page's tree shows Status in the active language as well.
    if (podcast_tree_) podcast_tree_->language(english_);

    podcast_feeds_->language(english_); podcast_episodes_->language(english_);
    open_->setText(text("Datenbank öffnen…", "Open Database…"));
    open_pc_->setText(text("PC-Mediathekindex öffnen…", "Open PC Library Index…"));
    close_->setText(text("Alle Datenbanken schließen", "Close All Databases"));
    exit_->setText(text("Beenden", "Quit"));
    playback_play_->setText(text("Wiedergabe / Pause", "Play / Pause"));
    previous_track_->setText(text("Voriger Titel", "Previous track"));
    next_track_->setText(text("Nächster Titel", "Next track"));
    playback_pause_->setText(playback_paused_ ? text("Fortsetzen", "Resume") : text("Pause", "Pause"));
    playback_stop_->setText(text("Stoppen", "Stop"));
    select_device_->setText(text("iPod auswählen…", "Select iPod…"));
    rescan_device_->setText(text("Neu einlesen", "Rescan"));
    manual_transfer_->setText(text("Medien manuell auswählen und übertragen…", "Select and transfer media manually…"));
    playlist_transfer_->setText(text("Ausgewählte Playlist übertragen…", "Transfer selected playlist…"));
    sync_plan_->setText(text("Sync-Einstellungen und Vorschau…", "Sync settings and preview…"));
    backups_->setText(text("Geräte-Backups…", "Device backups…"));
    device_tools_menu_->setTitle(text("Verwaltung", "Management"));
    storage_manage_->setText(text("Speicherverwaltung…", "Storage management…"));
    tag_normalize_->setText(text("Tags normalisieren…", "Normalize tags…"));
    photos_->setText(text("Fotos…", "Photos…"));
    device_info_->setText(text("Geräteinformationen…", "Device Information…"));
    integrity_->setText(text("Geräteprüfung…", "Check Device…"));
    protect_itunes_->setText(text("iTunes-Schutz anwenden…", "Apply iTunes Protection…"));
    commit_counts_->setText(text("Play Counts übernehmen…", "Commit play counts…"));
    remove_track_->setText(text("Titel vom iPod entfernen…", "Remove track from iPod…"));
    track_edit_->setText(text("Titel bearbeiten…", "Edit track…"));
    eject_->setText(text("Sicher auswerfen", "Safely eject"));
    open_logs_->setText(text("Protokollordner öffnen", "Open log folder"));
    playlist_add_->setText(text("Zu Playlist hinzufügen…", "Add to playlist…"));
    playlist_remove_->setText(text("Aus Playlist entfernen…", "Remove from playlist…"));
    index_remove_->setText(text("Aus dem PC-Index entfernen…", "Remove from PC index…"));
    copy_->setText(text("Kopieren", "Copy")); cancel_->setText(text("Abbrechen", "Cancel"));
    about_->setText(text("Über DeinTunes…", "About DeinTunes…"));
    // Header connection indicator (podsyncHeader.py:129, :313-317).
    updateConnectionLabel();
    search_->setPlaceholderText(text("Suchen", "Search")); tracks_->language(english_);
    // ── sidebar and pages (DESKTOP-PLAN.md §2a) ───────────────────────────
    sidebar_->retranslate(english_);
    const auto page_label = [this](const char* name, const char* german, const char* english) {
        if (auto* label = findChild<QLabel*>(QString::fromLatin1(name))) label->setText(text(german, english));
    };
    page_label("libraryPageTitle", "Bibliothek", "Library");
    // Shell labels of the reference (podsyncShell.py:20/69) and the category rows
    // of "Auf diesem PC" beside the location bar.
    page_label("librarySectionLocal", "AUF DIESEM PC", "ON THIS PC");
    page_label("librarySectionDevice", "AUF DIESEM IPOD", "ON THIS IPOD");
    static const char* const shell_de[] = {"Gerät", "Musik", "Videos", "Podcasts", "Fotos"};
    static const char* const shell_en[] = {"Device", "Music", "Videos", "Podcasts", "Photos"};
    for (int index = 0; index < kSidebarCategoryCount; ++index)
        if (auto* row = findChild<QPushButton*>(QStringLiteral("libraryCategory%1").arg(index)))
            row->setText(text(shell_de[index], shell_en[index]));
    // Filter row of the library page (gridHeaderBar): search + sort.
    if (auto* field = findChild<QLineEdit*>(QStringLiteral("libraryFilter")))
        field->setPlaceholderText(text("Suchen", "Search"));
    if (auto* combo = findChild<QComboBox*>(QStringLiteral("librarySort"))) {
        const char* sort_de[] = {"Titel", "Künstler", "Album", "Dauer"};
        const char* sort_en[] = {"Title", "Artist", "Album", "Duration"};
        for (int index = 0; index < 4 && index < combo->count(); ++index)
            combo->setItemText(index, text(sort_de[index], sort_en[index]));
    }
    if (library_group_) {
        // Titles / Albums / Artists (libraryChrome.py:30-33).
        const char* group_de[] = {"Titel", "Alben", "Künstler"};
        const char* group_en[] = {"Titles", "Albums", "Artists"};
        for (int index = 0; index < 3 && index < library_group_->count(); ++index)
            library_group_->setItemText(index, text(group_de[index], group_en[index]));
    }
    page_label("podcastPageTitle", "Podcast-Abos", "Podcast subscriptions");
    page_label("podcastPageHint",
               "Abos des geöffneten Geräts. Die Auswahl gilt auch für die Geräteansicht.",
               "Subscriptions of the open device. The selection is shared with the device view.");
    page_label("syncPageTitle", "Sync", "Sync");
    // The page renders the real plan (Window::refreshSyncPlan); "Ablage
    // anwenden…" already performs it (per-feed slot rules: removals first, then
    // the queued transfers). Only a full library sync is still missing.
    page_label("syncPageNote",
               "Geändert wird hier nichts. „Ablage anwenden…“ setzt den Podcast-Plan um: erst "
               "entfernen, dann die geladenen Folgen übertragen, nach Bestätigung und "
               "Sicherung. Die Bibliotheks-Vorschau unten vergleicht nur die Musikordner.",
               "Nothing changes here. \"Apply storage rules…\" executes the podcast plan: remove "
               "first, then transfer the downloaded episodes, after a confirmation and a "
               "backup. The library preview below only compares the music folders.");
    // Library sync row: the reference's modes and its "Sync-Vorschau".
    page_label("librarySyncModeLabel", "Bibliotheks-Sync", "Library sync");
    if (library_sync_mode_) {
        library_sync_mode_->setItemText(0, text("Manuell", "Manual"));
        library_sync_mode_->setItemText(1, text("Spiegel", "Mirror"));
        library_sync_mode_->setItemText(2, text("Sitzung", "Session"));
    }
    if (library_sync_button_)
        library_sync_button_->setText(text("Sync-Vorschau…", "Sync preview…"));
    refreshLibrarySyncControls();
    // Playlist sync row: the managed playlist files of the configured folders.
    page_label("playlistSyncScopeLabel", "Playlist-Sync", "Playlist sync");
    if (playlist_sync_scope_) {
        playlist_sync_scope_->setItemText(0, text("Alle Playlists", "All playlists"));
        playlist_sync_scope_->setItemText(1, text("Nur Auswahl", "Selection only"));
    }
    if (playlist_sync_button_)
        playlist_sync_button_->setText(text("Playlist-Vorschau…", "Playlist preview…"));
    refreshPlaylistSyncControls();
    page_label("photoPageTitle", "Fotos", "Photos");
    page_label("photoAlbumsTitle", "Alben", "Albums");
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoNewAlbum")))
        button->setText(text("Neues Album…", "New Album…"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAdd")))
        button->setText(text("Fotos hinzufügen", "Add photos"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoExport")))
        button->setText(text("Exportieren…", "Export…"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAddToAlbum")))
        button->setText(text("Zu Album hinzufügen", "Add to Album"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoRemoveFromAlbum")))
        button->setText(text("Aus Album entfernen", "Remove from Album"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoDelete")))
        button->setText(text("Foto löschen", "Delete Photo"));
    // "Fotos hinzufügen" writes single photos into the device shards
    // (Window::addPhotos); albums, export and the album assignments do not.
    page_label("photoPageNote",
               "„Fotos hinzufügen“ schreibt einzelne Bilder auf das Gerät; Alben anlegen, "
               "Album-Pflege und Export sind noch nicht portiert.",
               "\"Add photos\" writes single pictures to the device; new albums, album "
               "editing and export are not ported yet.");
    page_label("settingsPageTitle", "Einstellungen", "Settings");
    page_label("settingsPageNote",
               "Sprache, Erscheinungsbild und Protokollordner stehen in settings.json im Datenordner; "
               "Felder, die der Port nicht auswertet, bleiben in der Datei erhalten.",
               "Language, appearance and the log folder live in settings.json in the data directory; "
               "keys the port does not interpret stay in the file.");
    page_label("settingsLanguageLabel", "Sprache", "Language");
    page_label("settingsThemeLabel", "Erscheinungsbild", "Appearance");
    page_label("settingsLogLabel", "Protokollordner", "Log folder");
    page_label("settingsPathLabel", "Einstellungsdatei", "Settings file");
    if (auto* button = findChild<QPushButton*>(QStringLiteral("settingsLogBrowse")))
        button->setText(text("Wählen…", "Choose…"));
    if (settings_theme_) {
        // The three appearance entries follow the active language
        // (podsyncHeader.py:86-90).
        const char* theme_de[]{"System", "Hell", "Dunkel"}, *theme_en[]{"System", "Light", "Dark"};
        QSignalBlocker block(settings_theme_);
        for (int index = 0; index < 3 && index < settings_theme_->count(); ++index)
            settings_theme_->setItemText(index, QString::fromUtf8(english_ ? theme_en[index] : theme_de[index]));
    }
    // The detail column of the library page keeps its empty state in the active
    // language; a filled row is refreshed from the same source.
    if (auto* library_table = findChild<QTableView*>(QStringLiteral("libraryTable"))) {
        const auto source = library_proxy_ ? library_proxy_->mapToSource(library_table->currentIndex())
                                           : QModelIndex{};
        updateLibraryDetail(source.isValid() ? source.row() : -1);
    } else {
        updateLibraryDetail(-1);
    }
    if (!snapshot_) setWindowTitle(text("DeinTunes — Datenbankansicht", "DeinTunes — Database Viewer"));
    else {
        // The model comes from SysInfo only, so this never re-reads a database.
        QString suffix;
        if (const auto root = deviceRoot()) {
            if (*root != device_label_root_) {
                device_label_root_ = *root;
                device_label_.clear();
                if (const auto model = ipod::read_device_model(*root / "iPod_Control"))
                    device_label_ = QString::fromStdString(model->family) + QStringLiteral(" · ") +
                                    QString::fromStdString(model->generation);
            }
            if (!device_label_.isEmpty()) suffix = QStringLiteral(" · ") + device_label_;
        } else {
            device_label_root_.clear();
            device_label_.clear();
        }
        setWindowTitle((snapshot_->host_index ? text("PC-Mediathekindex", "PC Library Index")
                                              : QFileInfo(path(snapshot_->source_path)).fileName()) +
                       text(" — DeinTunes · Datenbankansicht", " — DeinTunes · Database Viewer") + suffix);
    }
    // The device card is only re-counted when another library was published;
    // a language change rebuilds its texts from the stored state.
    if (snapshot_.get() != sidebar_snapshot_) {
        sidebar_snapshot_ = snapshot_.get();
        updateSidebarInfo();
    }
    // Keep the current page (clamped) and the selected category (app.py:1216).
    applyPageState();
    refreshSyncPlan();
    refreshLibrarySyncControls();
    refreshPhotoPage();
    updateHeading();
    if (snapshot_ && !busy_) statusBar()->showMessage(QString::number(tracks_->rowCount()) + text(" Titel", " tracks"));
}
void Window::updateLibraryDetail(int row) {
    // Detail column of the library page: every value the loaded library carries.
    // Missing values stay empty and their row is hidden, so nothing is invented.
    const auto track = tracks_->track(row);
    const auto put = [this](const char* name, const QString& value) {
        if (auto* label = findChild<QLabel*>(QString::fromLatin1(name))) {
            label->setText(value);
            label->setVisible(!value.isEmpty());
        }
    };
    if (!track) {
        put("libraryDetailTitle", text("Kein Titel ausgewählt", "No track selected"));
        for (const char* name : {"libraryDetailArtist", "libraryDetailAlbum",
                                 "libraryDetailGenre", "libraryDetailYear",
                                 "libraryDetailDuration", "libraryDetailInfo"})
            put(name, QString{});
        put("libraryDetailHint", text("Wähle einen Titel, um seine Angaben zu sehen.",
                                      "Select a track to see its details."));
        updateCover(-1);
        return;
    }
    put("libraryDetailTitle", optional(track->title));
    put("libraryDetailArtist", optional(track->artist));
    put("libraryDetailAlbum", optional(track->album));
    put("libraryDetailGenre", optional(track->genre));
    put("libraryDetailYear", year_text(*track));
    put("libraryDetailDuration", duration_text(track->duration_ms));
    // A PC track names its file, a device track its artwork record.
    QString info;
    if (track->local_path) info = path(*track->local_path);
    else if (track->artwork_id) info = text("Cover: ", "Cover: ") + QString::number(*track->artwork_id);
    put("libraryDetailInfo", info);
    put("libraryDetailHint", QString{});
    updateCover(row);
}


void Window::refreshLibraryGroups() {
    // One entry per album or artist of the open collection, with its track count.
    auto* pane = findChild<QWidget*>(QStringLiteral("libraryGroupPane"));
    if (!library_groups_ || !library_group_) return;
    const auto mode = library_group_->currentIndex();
    const auto previous = library_groups_->currentItem()
                              ? library_groups_->currentItem()->data(Qt::UserRole).toString()
                              : QString{};
    {
        QSignalBlocker block(library_groups_);
        library_groups_->clear();
        if (mode <= 0) {
            if (pane) pane->hide();
            return;
        }
        const int column = mode == 1 ? 2 : 1; // album or artist
        QMap<QString, int> counts;
        for (int row = 0; row < tracks_->rowCount(); ++row) {
            const auto name = tracks_->data(tracks_->index(row, column), Qt::DisplayRole).toString().trimmed();
            if (!name.isEmpty()) ++counts[name];
        }
        for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
            auto* item = new QListWidgetItem(QStringLiteral("%1 (%2)").arg(it.key()).arg(it.value()));
            item->setData(Qt::UserRole, it.key());
            library_groups_->addItem(item);
            if (it.key() == previous) library_groups_->setCurrentItem(item);
        }
    }
    if (pane) pane->show();
}

void Window::applyLibraryGroup() {
    if (!library_proxy_ || !library_group_ || !library_groups_) return;
    const auto mode = library_group_->currentIndex();
    const auto* item = library_groups_->currentItem();
    if (mode <= 0 || !item) {
        library_proxy_->setFilterFixedString(QString{});
        return;
    }
    library_proxy_->setFilterKeyColumn(mode == 1 ? 2 : 1);
    library_proxy_->setFilterFixedString(item->data(Qt::UserRole).toString());
}

void Window::updateCover(int row) {
    if (!cover_) return;
    // The detail column shows the same picture as the device page's pane.
    auto* detail_cover = findChild<QLabel*>(QStringLiteral("libraryDetailCover"));
    const auto track = tracks_->track(row);
    const auto root = deviceRoot();
    if (!track || !track->artwork_id || !root) {
        cover_key_ = {};
        cover_pixmap_ = {};
        cover_->hide();
        if (detail_cover) detail_cover->hide();
        return;
    }
    const std::pair<std::string, std::uint32_t> key{root->string(), *track->artwork_id};
    if (key != cover_key_) {
        cover_key_ = key;
        cover_pixmap_ = {};
        try {
            if (const auto preview = ipod::read_artwork_preview(*root, *track->artwork_id)) {
                const auto stride = static_cast<std::size_t>(preview->width) * 3;
                if (preview->width && preview->height && preview->rgb.size() == stride * preview->height) {
                    const QImage image(preview->rgb.data(), static_cast<int>(preview->width),
                        static_cast<int>(preview->height), static_cast<int>(stride), QImage::Format_RGB888);
                    cover_pixmap_ = QPixmap::fromImage(image);
                }
            }
        } catch (const std::exception&) {
            cover_pixmap_ = {}; // a broken ArtworkDB only hides the preview
        }
    }
    if (cover_pixmap_.isNull()) {
        cover_->hide();
        if (detail_cover) detail_cover->hide();
        return;
    }
    cover_->setPixmap(cover_pixmap_.scaled(cover_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    cover_->show();
    if (detail_cover) {
        detail_cover->setPixmap(cover_pixmap_.scaled(detail_cover->size(), Qt::KeepAspectRatio,
                                                     Qt::SmoothTransformation));
        detail_cover->show();
    }
}

void Window::updateHeading() {
    syncPodcasts();
    reconcilePodcasts();
    // Opening the subscriptions changes which device actions are available (the
    // sync preview needs them), so the actions follow the loaded state.
    updateDeviceActions();
    if (!snapshot_) { heading_->clear(); return; }
    if (committed_.category && *committed_.category < MediaCategory::unknown) {
        const auto category = static_cast<std::size_t>(*committed_.category);
        heading_->setText(QString::fromUtf8(english_ ? categories_en[category] : categories_de[category]));
    } else if (committed_.playlist_id) {
        const auto item = std::find_if(snapshot_->playlists.begin(), snapshot_->playlists.end(), [&](const auto& value) { return value.id == *committed_.playlist_id; });
        heading_->setText(item == snapshot_->playlists.end() ? QString{} : optional(item->title));
    } else heading_->setText(text("Alle Titel", "All Tracks"));
}
void Window::chooseFile() {
    const auto directory = snapshot_ ? QFileInfo(path(snapshot_->source_path)).absolutePath() : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const auto selected = QFileDialog::getOpenFileName(this, text("iPod-Datenbank öffnen", "Open iPod Database"), directory, text("iPod-Datenbanken (iTunesDB iTunesCDB *.db);;Alle Dateien (*)", "iPod databases (iTunesDB iTunesCDB *.db);;All files (*)"));
    if (!selected.isEmpty()) openDatabase(selected);
}
Window::~Window() {
    // The worker only references members of this window, so it must finish
    // before the window goes away.
    if (import_thread_.joinable()) {
        if (import_stop_) import_stop_->request_stop();
        import_thread_.join();
    }
    if (integrity_thread_.joinable()) {
        if (integrity_stop_) integrity_stop_->request_stop();
        integrity_thread_.join();
    }
}

void Window::importFolder(const QString& folder) { importSources({}, folder); }
void Window::importFiles(const QStringList& files) { importSources(files, QString{}); }

void Window::importSources(const QStringList& files, const QString& folder) {
    if (import_running_) return;
    QString directory;
    if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty())
        directory = portable + "/data/library";
    else
        directory = QDir::homePath() + "/iOpenPod/library";
    const auto index = directory + "/media-index.sqlite3";
    std::error_code error;
    std::filesystem::create_directories(path(directory), error);
    if (error) {
        last_error_ = text("Der Importordner konnte nicht angelegt werden.",
                           "The import folder could not be created.");
        statusBar()->showMessage(last_error_);
        return;
    }
    import_running_ = true;
    import_->setEnabled(false);
    add_files_->setEnabled(false);
    import_done_ = std::make_shared<std::atomic<bool>>(false);
    import_outcome_ = std::make_shared<ImportOutcome>();
    import_stop_ = std::make_shared<std::stop_source>();
    last_error_.clear();
    statusBar()->showMessage(files.isEmpty()
                                 ? text("Ordner wird eingelesen…", "Reading folder…")
                                 : text("Dateien werden eingelesen…", "Reading files…"));
    const auto index_path = path(index), folder_path = path(folder);
    std::vector<std::filesystem::path> picked;
    picked.reserve(static_cast<std::size_t>(files.size()));
    for (const auto& file : files) picked.push_back(path(file));
    auto done = import_done_;
    auto outcome = import_outcome_;
    auto stop = import_stop_;
    import_thread_ = std::thread(
        [this, done, outcome, stop, index_path, folder_path, picked = std::move(picked), index] {
            ImportOutcome result;
            result.index = index;
            try {
                // Files join the collection of their own folder; a folder import
                // scans and replaces one.
                const auto imported = picked.empty()
                                          ? import_media_folder(index_path, folder_path, true,
                                                                stop->get_token(), {"music", "video"})
                                          : import_media_files(index_path, picked,
                                                               stop->get_token(), {"music", "video"});
                result.ok = true;
                result.configuration = imported.configuration;
                result.message =
                    QStringLiteral("%1 / %2").arg(imported.tracks_written).arg(imported.candidates);
            } catch (const std::exception& error) {
                result.ok = false;
                result.message = QString::fromUtf8(error.what());
            }
            {
                std::lock_guard lock(import_mutex_);
                *outcome = std::move(result);
            }
            *done = true;
        });
    import_poll_.start();
}

void Window::pollImport() {
    if (!import_running_ || !import_done_ || !import_done_->load()) return;
    import_poll_.stop();
    if (import_thread_.joinable()) import_thread_.join();
    ImportOutcome outcome;
    {
        std::lock_guard lock(import_mutex_);
        outcome = *import_outcome_;
    }
    const bool cancelled = import_stop_ && import_stop_->stop_requested();
    import_running_ = false;
    import_->setEnabled(true);
    add_files_->setEnabled(true);
    import_done_.reset();
    import_outcome_.reset();
    import_stop_.reset();
    if (cancelled) {
        statusBar()->showMessage(text("Import abgebrochen.", "Import cancelled."));
        return;
    }
    if (!outcome.ok) {
        last_error_ = outcome.message;
        statusBar()->showMessage(outcome.message);
        return;
    }
    statusBar()->showMessage(text("Import abgeschlossen: ", "Import finished: ") + outcome.message);
    openHostIndex(outcome.index, outcome.configuration);
}

void Window::openDatabase(const QString& file) {
    debounce_.stop(); last_error_.clear(); opening_ = true; candidate_.reset();
    ticket_ = reader_.open(path(file)); setBusy(true); statusBar()->showMessage(text("Datenbank einlesen…", "Reading database…")); poll_.start();
}
void Window::chooseHostIndex() {
    QString directory;
    if (host_snapshot_) directory = QFileInfo(path(host_snapshot_->source_path)).absolutePath();
    else if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty()) directory = portable + "/data/library";
    else directory = QDir::homePath() + "/iOpenPod/library";
    const auto selected = QFileDialog::getOpenFileName(this, text("PC-Mediathekindex öffnen", "Open PC Library Index"), directory,
        text("DeinTunes-Mediathekindex (media-index.sqlite3);;SQLite-Datenbanken (*.sqlite3);;Alle Dateien (*)", "DeinTunes library index (media-index.sqlite3);;SQLite databases (*.sqlite3);;All files (*)"));
    if (!selected.isEmpty()) openHostIndex(selected);
}
void Window::openHostIndex(const QString& file, std::string configuration) {
    debounce_.stop(); last_error_.clear(); opening_ = true; candidate_.reset();
    ticket_ = reader_.open_projected(path(file), [configuration = std::move(configuration)](const auto& source, auto limits, auto stop) {
        return read_host_index(source, configuration, limits, stop);
    });
    setBusy(true); statusBar()->showMessage(text("PC-Mediathekindex einlesen…", "Reading PC library index…")); poll_.start();
}
void Window::activateSource(bool host, const QModelIndex& index) {
    const auto source = host ? host_snapshot_ : device_snapshot_; auto model = host ? pc_sources_ : sources_;
    if (!source || opening_ || !index.isValid() || index.internalId() == 8) return;
    debounce_.stop();
    auto filter = model->filter(index);
    filter.search = snapshot_ == source ? search_->text().toUtf8().toStdString() : (host ? host_filter_.search : device_filter_.search);
    filter.sort = filter.playlist_id ? TrackSort::source_order : TrackSort::title;
    opening_ = source != snapshot_;
    requested_ = std::move(filter); last_error_.clear(); ticket_ = reader_.select(source, requested_); setBusy(true); poll_.start();
}
void Window::submit(LibraryFilter filter) {
    if (!snapshot_) return;
    requested_ = std::move(filter); last_error_.clear(); ticket_ = reader_.select(snapshot_, requested_); setBusy(true); poll_.start();
}
void Window::setBusy(bool busy) {
    busy_ = busy; cancel_->setEnabled(busy); progress_->setVisible(busy); search_->setEnabled(snapshot_ && !opening_); tree_->setEnabled(!opening_); pc_tree_->setEnabled(!opening_);
    updateDeviceActions();
    updatePlaylistActions();
    updatePlaybackActions();
}
void Window::updateDeviceActions() {
    const bool device = deviceRoot().has_value() && !busy_;
    // Only a database that sits in an iPod_Control tree can lose a track or be
    // ejected. A PC index or a loose copy stays untouched.
    if (remove_track_ && table_ && table_->selectionModel())
        remove_track_->setEnabled(device && table_->selectionModel()->hasSelection());
    // The track editor needs a selected device row, like the removal does.
    if (track_edit_ && table_ && table_->selectionModel())
        track_edit_->setEnabled(device && snapshot_ && snapshot_->database &&
                                !snapshot_->host_index && table_->selectionModel()->hasSelection());
    if (eject_) eject_->setEnabled(device);
    if (integrity_) integrity_->setEnabled(device && !integrity_running_);
    if (protect_itunes_) protect_itunes_->setEnabled(device);
    if (device_info_) device_info_->setEnabled(device);
    // The storage report needs the sizes below the device root only.
    if (storage_manage_) storage_manage_->setEnabled(device);
    if (backups_) backups_->setEnabled(device);
    if (tag_normalize_) tag_normalize_->setEnabled(device);
    if (commit_counts_) commit_counts_->setEnabled(device);
    if (photos_) photos_->setEnabled(device);          // podsyncHeader.py:271 supports_photo
    // The iPod menu follows the open device (podsyncHeader.py:97-104).
    if (rescan_device_) rescan_device_->setEnabled(device);
    if (manual_transfer_) manual_transfer_->setEnabled(device);
    // "Auswahl löschen…" follows the open view (podsyncHeader.py:296-311).
    if (delete_selection_) {
        const bool selection = table_ && table_->selectionModel() && table_->selectionModel()->hasSelection();
        const bool local_index = snapshot_ && snapshot_->host_index && !busy_ && selection;
        delete_selection_->setEnabled(local_index || (device && selection));
    }
    // The sync preview needs an open device and its subscriptions.
    if (sync_plan_)
        sync_plan_->setEnabled(device && podcasts_ && podcasts_->opened());
    // "Auf diesem iPod" follows the device categories (podsyncHeader.py:270),
    // "Auf diesem PC" needs an open library (podsyncHeader.py:70).
    for (QAction* action : view_device_actions_) if (action) action->setEnabled(device);
    for (QAction* action : view_local_actions_)
        if (action) action->setEnabled(snapshot_ && snapshot_->host_index && !busy_);
    updateConnectionLabel();
}
void Window::updateConnectionLabel() {
    // podsyncHeader.py:313-317 set_connected()
    if (!header_connection_) return;
    const bool connected = deviceRoot().has_value() && !busy_;
    header_connection_->setText(connected ? text("● VERBUNDEN", "● CONNECTED") : text("● GETRENNT", "● DISCONNECTED"));
    header_connection_->setStyleSheet(style::connection_style(connected));
}
void Window::refreshMenuActions() {
    // podsyncHeader.py:216-278 refresh_menu_actions: every menu re-derives its
    // enablement when it opens, so a stale state can never be triggered.
    updateDeviceActions();
    updatePlaylistActions();
    updatePlaybackActions();
    // "Playlist löschen…" needs a stored playlist (the rule editor is not ported).
    if (playlist_delete_) playlist_delete_->setEnabled(localPlaylistCount() > 0);
}
void Window::openDeviceCategory(int category) {
    // podsyncHeader.py:71 window._open_device_category(value): the device
    // browser shows that category. The port reaches it through its source tree.
    if (!snapshot_ || snapshot_->host_index) return;
    showCategory(kSidebarDeviceCategory);
    const auto root = sources_->index(0, 0);
    if (!root.isValid()) return;
    tree_->expand(root);
    tree_->setCurrentIndex(sources_->index(category, 0, root));
}
void Window::openLibraryCategory(int category) {
    // podsyncHeader.py:70 navigate(value) shows that category of the local
    // library; the port selects the matching row of its PC source tree.
    if (!snapshot_ || !snapshot_->host_index) return;
    setPage(kPageLibrary);
    if (category >= 0 && category < kMediaCategoryCount)
        if (auto* location = findChild<QLabel*>(QStringLiteral("locationBar")))
            location->setText(text(categories_de[category], categories_en[category]));
    const auto root = pc_sources_->index(0, 0);
    if (!root.isValid()) return;
    pc_tree_->expand(root);
    pc_tree_->setCurrentIndex(pc_sources_->index(category, 0, root));
}
void Window::openLogFolder() {
    // podsyncHeader.py:205-213 with infrastructure/settings_paths.py: the
    // configured log directory wins, otherwise logs live below the data directory.
    const auto configured = settings_store_.logDirectory();
    const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR");
    const QString base = portable.isEmpty() ? QDir::homePath() + QStringLiteral("/iOpenPod")
                                            : portable + QStringLiteral("/data");
    const QString folder = configured.isEmpty() ? QDir(base).filePath(QStringLiteral("logs")) : configured;
    if (!QDir().mkpath(folder)) {
        statusBar()->showMessage(text("Protokollordner nicht verfügbar", "Log folder is unavailable"));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}
void Window::commitSettings() {
    // settings_persistence.py:53-66: one atomic write per change.
    QString error;
    if (!settings_store_.save(error)) {
        QMessageBox::warning(this, text("Einstellungen nicht gespeichert", "Settings were not saved"), error);
        return;
    }
    if (auto* path = findChild<QLabel*>(QStringLiteral("settingsPath")))
        path->setText(settings_store_.path());
    if (auto* status = findChild<QLabel*>(QStringLiteral("settingsStatus")))
        status->setText(text("Gespeichert: ", "Saved: ") + settings_store_.path());
}
void Window::createPlaylist() {
    // localPlaylists.py:372-377 create_regular(): a regular playlist is a title
    // and an empty path list; the store assigns the reference's id.
    bool accepted = false;
    const auto title = QInputDialog::getText(this, text("Neue Playlist", "New playlist"),
                                             text("Name:", "Name:"), QLineEdit::Normal, QString{},
                                             &accepted).trimmed();
    if (!accepted || title.isEmpty()) return;
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) {
        QMessageBox::warning(this, text("Playlist nicht gespeichert", "Playlist was not saved"),
                             QString::fromStdString(error));
        return;
    }
    const QJsonObject payload{{QStringLiteral("Title"), title},
                              {QStringLiteral("local_paths"), QJsonArray{}},
                              {QStringLiteral("sort_order"), 1}};
    const auto json = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)).toStdString();
    if (store.save(json, error) == 0) {
        QMessageBox::warning(this, text("Playlist nicht gespeichert", "Playlist was not saved"),
                             QString::fromStdString(error));
        return;
    }
    statusBar()->showMessage(text("Playlist angelegt: ", "Playlist created: ") + title, 8000);
}
void Window::createSmartPlaylist() {
    // localPlaylists.py:369-370 create(): the editor starts empty and the user
    // authors the rules; the port opens it with one empty rule row.
    openSmartPlaylistEditor(QJsonObject{});
}

void Window::createSmartPlaylistFromPreset(const QString& preset) {
    // localPlaylists.py:365-367: a template pre-fills the editor.
    openSmartPlaylistEditor(smart_playlist_preset(preset));
}

void Window::editPlaylistRules() {
    // localPlaylists.py:470-476 edit(): only a smart playlist has rules.
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) {
        QMessageBox::warning(this, text("Regeln nicht bearbeitet", "Rules were not edited"),
                             QString::fromStdString(error));
        return;
    }
    QStringList titles;
    std::vector<LocalPlaylist> smart;
    for (const auto& playlist : store.all()) {
        const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload));
        if (!document.isObject() ||
            !document.object().contains(QStringLiteral("smart_playlist_rules")))
            continue;
        smart.push_back(playlist);
        titles << (playlist.title.empty() ? QString::number(playlist.id)
                                          : QString::fromStdString(playlist.title));
    }
    if (smart.empty()) {
        QMessageBox::information(this, text("Keine intelligente Playlist",
                                            "No smart playlist"),
                                 text("Es gibt keine intelligente Playlist mit Regeln.",
                                      "There is no smart playlist with rules."));
        return;
    }
    bool accepted = false;
    const auto chosen = QInputDialog::getItem(this, text("Regeln bearbeiten", "Edit rules"),
                                              text("Playlist:", "Playlist:"), titles, 0, false,
                                              &accepted);
    if (!accepted) return;
    const auto index = titles.indexOf(chosen);
    if (index < 0) return;
    openSmartPlaylistEditor(
        QJsonDocument::fromJson(QByteArray::fromStdString(smart[static_cast<std::size_t>(index)]
                                                               .payload))
            .object());
}

void Window::openSmartPlaylistEditor(const QJsonObject& payload) {
    // A rule may reference a stored playlist, so the editor needs their names.
    std::vector<PlaylistOption> options;
    QJsonObject lookup;
    {
        PlaylistStore store;
        std::string error;
        if (store.open(error)) {
            for (const auto& playlist : store.all()) {
                const auto document =
                    QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload));
                if (!document.isObject()) continue;
                options.push_back(PlaylistOption{
                    playlist.id, playlist.title.empty() ? QString::number(playlist.id)
                                                        : QString::fromStdString(playlist.title)});
                lookup.insert(QString::number(playlist.id), document.object());
            }
        }
    }
    SmartPlaylistDialog dialog(options, [this](const char* german, const char* english) {
        return text(german, english);
    }, this);
    dialog.set_payload(payload);
    if (payload.isEmpty()) {
        // The reference starts a new playlist with one rule row.
        SmartRule first;
        first.field_id = 0x02;
        first.action_id = 0x01000002;
        dialog.add_rule(first);
    }
    if (dialog.exec() != QDialog::Accepted) return;

    const auto result = dialog.payload();
    const auto title = result.value(QStringLiteral("Title")).toString();
    if (title.trimmed().isEmpty()) return;
    // local_playlists.py:186-205: a rule set that refers back to itself would
    // never settle, so the reference refuses it before it stores the playlist.
    const auto rules = parse_smart_rules(
        result.value(QStringLiteral("smart_playlist_rules")).toObject());
    if (const auto cycle = smart_playlist_cycle(rules, lookup)) {
        QMessageBox::warning(this, text("Regeln nicht gespeichert", "Rules were not saved"),
                             text("Die Regeln enthalten einen Zirkelbezug über die Playlist ",
                                  "The rules contain a cycle through the playlist ") +
                                 QString::number(*cycle) + QStringLiteral("."));
        return;
    }
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) {
        QMessageBox::warning(this, text("Regeln nicht gespeichert", "Rules were not saved"),
                             QString::fromStdString(error));
        return;
    }
    const auto json =
        QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact)).toStdString();
    if (store.save(json, error) == 0) {
        QMessageBox::warning(this, text("Regeln nicht gespeichert", "Rules were not saved"),
                             QString::fromStdString(error));
        return;
    }
    statusBar()->showMessage(text("Intelligente Playlist gespeichert: ",
                                  "Smart playlist saved: ") + title, 8000);
}



void Window::deletePlaylist() {
    // localPlaylists.py:638 remove(): the reference deletes the selected
    // playlist; the port asks which stored playlist is meant.
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) {
        QMessageBox::warning(this, text("Playlist nicht gelöscht", "Playlist was not deleted"),
                             QString::fromStdString(error));
        return;
    }
    const auto playlists = store.all();
    if (playlists.empty()) {
        QMessageBox::information(this, text("Keine Playlist", "No playlist"),
                                 text("Es gibt keine lokale Playlist zum Löschen.",
                                      "There is no local playlist to delete."));
        return;
    }
    QStringList titles;
    for (const auto& playlist : playlists)
        titles << (playlist.title.empty() ? QString::number(playlist.id)
                                          : QString::fromStdString(playlist.title));
    bool accepted = false;
    const auto chosen = QInputDialog::getItem(this, text("Playlist löschen", "Delete playlist"),
                                              text("Playlist:", "Playlist:"), titles, 0, false,
                                              &accepted);
    if (!accepted) return;
    const auto index = titles.indexOf(chosen);
    if (index < 0) return;
    if (QMessageBox::question(this, text("Playlist löschen", "Delete playlist"),
                              text("Diese Playlist löschen? Die Musikdateien bleiben erhalten.",
                                   "Delete this playlist? The music files stay.")) != QMessageBox::Yes)
        return;
    if (!store.remove(playlists[static_cast<std::size_t>(index)].id, error)) {
        QMessageBox::warning(this, text("Playlist nicht gelöscht", "Playlist was not deleted"),
                             QString::fromStdString(error));
        return;
    }
    statusBar()->showMessage(text("Playlist gelöscht.", "Playlist deleted."), 8000);
}

void Window::chooseDevice() {
    // podsyncHeader.py:96 window.selectDevice(): the reference lists the devices
    // its service discovered. The port scans the machines' mount points and opens
    // the chosen database through the normal read path.
    const auto devices = scan_for_ipods();
    if (devices.empty()) {
        QMessageBox::information(
            this, text("iPod auswählen", "Select iPod"),
            text("Kein iPod gefunden. Gesucht wird ein Laufwerk mit "
                 "iPod_Control/iTunes/iTunesDB.",
                 "No iPod found. The port looks for a drive that carries "
                 "iPod_Control/iTunes/iTunesDB."));
        return;
    }
    QStringList labels;
    for (const auto& device : devices)
        labels << path(device.root) + QStringLiteral("  ·  ") + path(device.database);
    bool accepted = false;
    const auto chosen = QInputDialog::getItem(this, text("iPod auswählen", "Select iPod"),
                                              text("Gerät:", "Device:"), labels, 0, false, &accepted);
    if (!accepted) return;
    const auto index = labels.indexOf(chosen);
    if (index < 0) return;
    openDatabase(path(devices[static_cast<std::size_t>(index)].database));
}

void Window::showStorageManagement() {
    // databaseStorageBrowser.py:112-156: a component tree with size, limit and
    // details. A classic database is split into its chunks below the iTunesDB
    // row (database_storage.py:382-413); an SQLite device stays file-based.
    const auto report = analyze_database_storage(snapshot_ ? snapshot_->source_path : std::filesystem::path{});
    const bool has_breakdown = snapshot_ && snapshot_->database && !snapshot_->host_index &&
                               report.mode == QStringLiteral("classic");
    StorageBreakdownNode breakdown;
    if (has_breakdown)
        breakdown = build_classic_storage_tree(snapshot_->database->bytes(), report.physical_bytes);
    QDialog dialog(this);
    dialog.setObjectName("storageDialog");
    dialog.setWindowTitle(text("Speicherverwaltung", "Manage Storage"));
    dialog.resize(760, 460);
    auto* layout = new QVBoxLayout(&dialog);
    auto* heading = new QLabel(report.database.isEmpty() ? text("Keine Datenbank geöffnet.", "No database is open.")
                                                         : report.database,
                               &dialog);
    heading->setObjectName("storagePath");
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    heading->setWordWrap(true);
    layout->addWidget(heading);
    auto* tree = new QTreeWidget(&dialog);
    tree->setObjectName("storageTree");
    tree->setColumnCount(5);
    tree->setRootIsDecorated(true);
    tree->setAlternatingRowColors(true);
    tree->setHeaderLabels({text("Komponente", "Component"), text("Größe", "Size"),
                           text("Grenze", "Limit"), text("Details", "Details"),
                           text("Aktion", "Action")});
    // The breakdown rows of one node, with the reference's per-row control
    // (databaseStorageBrowser.py:296-334): only the fields it can shorten get
    // a button, and the button is read-only here.
    const std::function<void(QTreeWidgetItem*, const StorageBreakdownNode&)> add_rows =
        [&](QTreeWidgetItem* parent, const StorageBreakdownNode& node) {
            for (const auto& child : node.children) {
                auto* row = new QTreeWidgetItem(parent);
                row->setText(0, child.label);
                row->setText(1, format_storage_size(child.bytes));
                row->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
                row->setText(3, child.detail);
                row->setData(0, Qt::UserRole, child.kind);
                if (child.mhod_type) {
                    row->setData(0, Qt::UserRole + 1, static_cast<int>(*child.mhod_type));
                    if (is_truncatable_mhod_type(*child.mhod_type)) {
                        auto* inspect = new QPushButton(text("Inspizieren…", "Inspect…"), tree);
                        inspect->setObjectName(QStringLiteral("storageInspectButton"));
                        inspect->setToolTip(text("Feldgrößen und Werte ansehen",
                                                 "Inspect field sizes and values"));
                        const auto type = *child.mhod_type;
                        connect(inspect, &QPushButton::clicked, &dialog,
                                [this, type]() { showStorageFieldInspection(type); });
                        tree->setItemWidget(row, 4, inspect);
                    }
                }
                add_rows(row, child);
            }
        };
    for (const auto& entry : report.entries) {
        auto* item = new QTreeWidgetItem(tree);
        item->setText(0, entry.label);
        item->setText(1, entry.size);
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        item->setText(2, entry.limit);
        item->setText(3, entry.details);
        if (has_breakdown && entry.label == QStringLiteral("iTunesDB")) add_rows(item, breakdown);
    }
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(3, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    layout->addWidget(tree, 1);
    const auto summary = report.capacity_size.isEmpty()
                             ? QString{}
                             : QString(text("Frei: %1 von %2", "Free: %1 of %2"))
                                   .arg(report.free_size, report.capacity_size);
    const auto split_note =
        has_breakdown
            ? text("Die Aufteilung zählt Chunk-Köpfe und MHOD-Nutzlasten der logischen Datenbank; "
                   "„Unattributed bytes“ ist, was der Spaziergang nicht zuordnet.",
                   "The split counts chunk headers and MHOD payloads of the logical database; "
                   "\"Unattributed bytes\" is what the walk cannot attribute.")
            : text("Ohne geöffnete klassische Datenbank bleiben es Dateigrößen.",
                   "Without an open classic database these stay file sizes.");
    auto* footer = new QLabel(QStringList{summary, report.note, split_note}
                                  .join(QStringLiteral("  ·  ")),
                              &dialog);
    footer->setObjectName("storageSummary");
    footer->setWordWrap(true);
    layout->addWidget(footer);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

void Window::showStorageFieldInspection(std::uint32_t mhod_type) {
    // database_storage.py:170-244: every stored value of one field, with the
    // payload bytes it occupies, and the limit that can shorten them.
    const bool loaded = snapshot_ && snapshot_->database && !snapshot_->host_index;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("storageFieldDialog"));
    dialog.setWindowTitle(text("Feldwerte: %1", "Field values: %1")
                              .arg(storage_mhod_label(mhod_type)));
    dialog.resize(640, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* heading = new QLabel;
    heading->setObjectName(QStringLiteral("storageFieldSummary"));
    heading->setTextFormat(Qt::PlainText);
    heading->setWordWrap(true);
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(heading);
    auto* values_view = new QPlainTextEdit;
    values_view->setObjectName(QStringLiteral("storageFieldValues"));
    values_view->setReadOnly(true);
    layout->addWidget(values_view, 1);
    if (!loaded) {
        heading->setText(text("Kein Gerät geöffnet.", "No device is open."));
    } else {
        const auto values = read_storage_field_values(snapshot_->database->bytes(), mhod_type);
        quint64 payload = 0;
        for (const auto& value : values) payload += value.bytes;
        heading->setText(text("%1 Wert(e), zusammen %2 Nutzbytes.",
                              "%1 value(s), %2 payload bytes in total.")
                             .arg(static_cast<qulonglong>(values.size()))
                             .arg(format_storage_size(payload)));
        QStringList lines;
        for (const auto& value : values)
            lines << QStringLiteral("%1   (%2)")
                         .arg(value.value.isEmpty() ? text("(leer)", "(empty)") : value.value,
                              format_storage_size(value.bytes));
        if (lines.isEmpty()) lines << text("Kein Wert gespeichert.", "No value is stored.");
        values_view->setPlainText(lines.join(QLatin1Char('\n')));
    }
    auto* note = new QLabel(text("Kürzen schreibt die Datenbank neu (mit Sicherung); die "
                                 "Musikdateien bleiben unangetastet.",
                                 "Shortening rewrites the database (with a backup); the media "
                                 "files stay untouched."));
    note->setObjectName(QStringLiteral("storageFieldNote"));
    note->setTextFormat(Qt::PlainText);
    note->setWordWrap(true);
    note->setEnabled(false);
    layout->addWidget(note);
    // database_storage.py:247-299: a byte limit per value, 0 removes the field.
    auto* limit_row = new QWidget;
    auto* limit_layout = new QHBoxLayout(limit_row);
    limit_layout->setContentsMargins(0, 0, 0, 0);
    limit_layout->setSpacing(8);
    auto* limit_label = new QLabel(text("Byte-Grenze je Wert:", "Byte limit per value:"));
    limit_layout->addWidget(limit_label);
    auto* limit_box = new QSpinBox;
    limit_box->setObjectName(QStringLiteral("storageTrimBytes"));
    limit_box->setRange(0, 1 << 20);
    limit_box->setSingleStep(64);
    limit_box->setValue(4096);
    limit_box->setSuffix(QStringLiteral(" B"));
    limit_box->setSpecialValueText(text("Feld entfernen", "Remove the field"));
    limit_box->setEnabled(loaded);
    limit_layout->addWidget(limit_box);
    limit_layout->addStretch(1);
    layout->addWidget(limit_row);
    auto* preview = new QLabel;
    preview->setObjectName(QStringLiteral("storageTrimPreview"));
    preview->setTextFormat(Qt::PlainText);
    preview->setWordWrap(true);
    layout->addWidget(preview);
    const auto update_preview = [this, mhod_type, limit_box, preview, loaded]() {
        if (!loaded || !snapshot_ || !snapshot_->database) {
            preview->clear();
            return;
        }
        const auto plan = plan_storage_trim(*snapshot_->database, mhod_type,
                                            static_cast<std::size_t>(limit_box->value()));
        if (plan.empty()) {
            preview->setText(text("Nichts zu kürzen.", "Nothing to shorten."));
            return;
        }
        preview->setText(text("%1 Wert(e) betroffen: %2 → %3.",
                              "%1 value(s) affected: %2 → %3.")
                             .arg(static_cast<qulonglong>(plan.count()))
                             .arg(format_storage_size(plan.bytes_before))
                             .arg(format_storage_size(plan.bytes_after)));
    };
    connect(limit_box, &QSpinBox::valueChanged, preview, [update_preview](int) { update_preview(); });
    update_preview();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto* shorten = new QPushButton(text("Kürzen…", "Shorten…"));
    shorten->setObjectName(QStringLiteral("storageTrimApply"));
    shorten->setEnabled(loaded && is_truncatable_mhod_type(mhod_type));
    buttons->addButton(shorten, QDialogButtonBox::AcceptRole);
    connect(shorten, &QPushButton::clicked, &dialog,
            [this, mhod_type, limit_box, &dialog]() {
                if (!snapshot_ || !snapshot_->database) return;
                const auto plan = plan_storage_trim(*snapshot_->database, mhod_type,
                                                    static_cast<std::size_t>(limit_box->value()));
                if (plan.empty()) {
                    QMessageBox::information(this, text("Kürzen", "Shorten"),
                                             text("Nichts zu kürzen.", "Nothing to shorten."));
                    return;
                }
                const auto question =
                    text("%1 Wert(e) kürzen (%2 → %3)? Die Datenbank wird neu geschrieben.",
                         "Shorten %1 value(s) (%2 → %3)? The database is rewritten.")
                        .arg(static_cast<qulonglong>(plan.count()))
                        .arg(format_storage_size(plan.bytes_before))
                        .arg(format_storage_size(plan.bytes_after));
                if (QMessageBox::question(this, text("Kürzen", "Shorten"), question) !=
                    QMessageBox::Yes)
                    return;
                QString error;
                if (!applyStorageTrim(mhod_type, plan, &error) && !error.isEmpty())
                    QMessageBox::warning(this, text("Kürzen", "Shorten"), error);
                dialog.accept();
            });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

bool Window::applyStorageTrim(std::uint32_t mhod_type, const StorageTrimPlan& plan,
                              QString* error) {
    if (error) error->clear();
    // database_storage.py:247-299: the plan is shortened into one draft and
    // written through the guarded removal path, like the tag fixer.
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return false;
    }
    if (!is_truncatable_mhod_type(mhod_type) || plan.empty()) {
        if (error) *error = text("Nichts zu kürzen.", "Nothing to shorten.");
        return false;
    }
    const auto applied = apply_storage_trim(*snapshot_->database, plan);
    if (!applied.content_changed) {
        if (error) *error = text("Die Änderung schreibt nichts.", "The change writes nothing.");
        return false;
    }
    setBusy(true);
    try {
        const auto device = ipod::inspect_device(*root);
        ipod::RemovalCommitRequest request;
        request.database = applied.bytes;
        (void)ipod::commit_removal(device, request);
    } catch (const std::exception& failure) {
        setBusy(false);
        if (error) *error = QString::fromUtf8(failure.what());
        return false;
    }
    setBusy(false);
    statusBar()->showMessage(text("%1 Wert(e) gekürzt: %2 → %3.",
                                  "%1 value(s) shortened: %2 → %3.")
                                 .arg(static_cast<qulonglong>(plan.count()))
                                 .arg(format_storage_size(plan.bytes_before))
                                 .arg(format_storage_size(plan.bytes_after)), 6000);
    openDatabase(path(snapshot_->source_path));
    return true;
}

void Window::showLibraryMaintenance() {
    // podsyncHeader.py:46 "Lokale Mediathek sichern / übernehmen…". The reference
    // packs the metadata into a ZIP and lets the next start restore it
    // (library_backup.py); the port keeps directory snapshots instead
    // (library_backup.hpp) and defers the restore the same way.
    const auto settings_directory = fs_path(settings_store_.directory().isEmpty()
                                                ? default_settings_directory()
                                                : settings_store_.directory());
    const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR");
    const auto library_directory =
        fs_path(portable.isEmpty() ? QDir::homePath() + "/iOpenPod/library"
                                   : portable + "/data/library");
    const auto root = library_backup_root(settings_directory);

    QDialog dialog(this);
    dialog.setObjectName("libraryMaintenanceDialog");
    dialog.setWindowTitle(text("Lokale Mediathek sichern / übernehmen…",
                               "Back up / import local library…"));
    dialog.resize(720, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(text("Sichert Einstellungen, Abgleichregeln, Wiedergabelisten und den "
                                 "Mediathekindex – ohne Musikdateien.",
                                 "Backs up settings, sync rules, playlists and the library index – "
                                 "without media files."),
                            &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* tree = new QTreeWidget(&dialog);
    tree->setObjectName("libraryBackupList");
    tree->setColumnCount(3);
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setHeaderLabels({text("Zeitpunkt", "Created"), text("Größe", "Size"),
                           text("Dateien", "Files")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    layout->addWidget(tree, 1);
    auto* footer = new QLabel(&dialog);
    footer->setObjectName("libraryBackupSummary");
    footer->setWordWrap(true);
    layout->addWidget(footer);
    auto* buttons = new QDialogButtonBox(&dialog);
    auto* build = buttons->addButton(text("Sicherung anlegen", "Back Up Now"),
                                     QDialogButtonBox::ActionRole);
    build->setObjectName("libraryBackupCreate");
    auto* restore = buttons->addButton(text("Übernehmen", "Restore"), QDialogButtonBox::ActionRole);
    restore->setObjectName("libraryBackupRestore");
    auto* open_folder =
        buttons->addButton(text("Ordner öffnen", "Open"), QDialogButtonBox::ActionRole);
    open_folder->setObjectName("libraryBackupOpen");
    auto* close = buttons->addButton(QDialogButtonBox::Close);
    close->setObjectName("libraryBackupClose");
    layout->addWidget(buttons);

    const auto fill = [&] {
        tree->clear();
        const auto snapshots = list_library_backups(root);
        for (const auto& snapshot : snapshots) {
            auto* item = new QTreeWidgetItem(tree);
            item->setText(0, snapshot.created);
            item->setText(1, snapshot.size);
            item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
            item->setText(2, QString::number(snapshot.files));
            // The directory name is the id the restore takes, as for devices.
            item->setData(0, Qt::UserRole, snapshot.id);
        }
        footer->setText(
            has_pending_library_restore(root)
                ? text("Eine Sicherung ist für den nächsten Start vorgemerkt.",
                       "A backup is queued for the next start.")
                : text("%1 Sicherungen in %2", "%1 backups in %2")
                      .arg(snapshots.size())
                      .arg(path(root)));
    };
    // fill() clears the list and would re-enter the selection signal, so the
    // button state is a step of its own.
    const auto refresh_restore = [&] {
        restore->setEnabled(tree->currentItem() != nullptr && !has_pending_library_restore(root));
    };
    fill();
    refresh_restore();
    connect(tree, &QTreeWidget::itemSelectionChanged, &dialog, [&] { refresh_restore(); });

    connect(build, &QPushButton::clicked, &dialog, [&] {
        const auto outcome = create_library_backup(settings_directory, library_directory);
        if (!outcome.ok) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), outcome.error);
            return;
        }
        fill();
        refresh_restore();
        statusBar()->showMessage(QString(text("Sicherung angelegt: %1", "Backup created: %1"))
                                     .arg(outcome.snapshot.size),
                                 5000);
    });
    connect(restore, &QPushButton::clicked, &dialog, [&] {
        const auto selected = tree->currentItem();
        if (!selected) return;
        // The stores of the running window keep their databases open, so the
        // restore is only marked here and applied at the next start.
        QString error;
        if (!schedule_library_restore(root, selected->data(0, Qt::UserRole).toString(), &error)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), error);
            return;
        }
        fill();
        refresh_restore();
        QMessageBox::information(&dialog, dialog.windowTitle(),
                                 text("Die Sicherung wird beim nächsten Start übernommen.",
                                      "The backup is applied at the next start."));
    });
    connect(open_folder, &QPushButton::clicked, &dialog, [&] {
        std::error_code ignored;
        std::filesystem::create_directories(root, ignored);
        QDesktopServices::openUrl(QUrl::fromLocalFile(path(root)));
    });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.exec();
}

void Window::showDeviceBackups() {



    // gui/widgets/backupBrowser.py:670: a snapshot list with "Backup Now" and
    // "Open". The port keeps plain file snapshots (backup_store.hpp).
    const auto directory = fs_path(device_backup_directory(settings_store_.directory().isEmpty()
                                                               ? default_settings_directory()
                                                               : settings_store_.directory()));
    QDialog dialog(this);
    dialog.setObjectName("backupDialog");
    dialog.setWindowTitle(text("Geräte-Backups", "Device backups"));
    dialog.resize(720, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* tree = new QTreeWidget(&dialog);
    tree->setObjectName("backupList");
    tree->setColumnCount(4);
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setHeaderLabels({text("Zeitpunkt", "Created"), text("Gerät", "Device"),
                           text("Größe", "Size"), text("Dateien", "Files")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    layout->addWidget(tree, 1);
    auto* footer = new QLabel(&dialog);
    footer->setObjectName("backupSummary");
    footer->setWordWrap(true);
    layout->addWidget(footer);
    auto* buttons = new QDialogButtonBox(&dialog);
    auto* backup_now = buttons->addButton(text("Sicherung jetzt anlegen", "Backup Now"),
                                          QDialogButtonBox::ActionRole);
    backup_now->setObjectName("backupNow");
    auto* open_folder = buttons->addButton(text("Ordner öffnen", "Open"), QDialogButtonBox::ActionRole);
    open_folder->setObjectName("backupOpen");
    auto* restore = buttons->addButton(text("Wiederherstellen", "Restore"), QDialogButtonBox::ActionRole);
    restore->setObjectName("backupRestore");
    auto* remove = buttons->addButton(text("Löschen", "Delete"), QDialogButtonBox::ActionRole);
    remove->setObjectName("backupDelete");
    auto* close = buttons->addButton(QDialogButtonBox::Close);
    close->setObjectName("backupClose");
    layout->addWidget(buttons);

    const auto fill = [&] {
        tree->clear();
        const auto snapshots = list_device_backups(directory);
        for (const auto& snapshot : snapshots) {
            auto* item = new QTreeWidgetItem(tree);
            item->setText(0, snapshot.created);
            item->setText(1, snapshot.label);
            item->setText(2, snapshot.size);
            item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
            item->setText(3, QString::number(snapshot.files));
            item->setData(0, Qt::UserRole, snapshot.directory);
            // The directory name is the id the restore and delete functions take.
            item->setData(0, Qt::UserRole + 1, snapshot.id);
        }
        footer->setText(QString(text("%1 Sicherungen in %2", "%1 backups in %2"))
                            .arg(snapshots.size())
                            .arg(path(directory)));
    };
    fill();

    connect(backup_now, &QPushButton::clicked, &dialog, [&] {
        const auto root = deviceRoot();
        if (!root) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     text("Kein Gerät geöffnet.", "No device is open."));
            return;
        }
        const auto outcome = create_device_backup(*root, directory, device_label_.isEmpty()
                                                                         ? QStringLiteral("iPod")
                                                                         : device_label_);
        if (!outcome.ok) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), outcome.error);
            return;
        }
        fill();
        statusBar()->showMessage(QString(text("Sicherung angelegt: %1", "Backup created: %1"))
                                     .arg(outcome.snapshot.size),
                                 5000);
    });
    connect(restore, &QPushButton::clicked, &dialog, [&] {
        const auto selected = tree->currentItem();
        if (!selected) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     text("Keine Sicherung ausgewählt.", "No backup selected."));
            return;
        }
        const auto root = deviceRoot();
        if (!root) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     text("Kein Gerät geöffnet.", "No device is open."));
            return;
        }
        const auto id = selected->data(0, Qt::UserRole + 1).toString();
        if (QMessageBox::question(&dialog, dialog.windowTitle(),
                                  text("Die Dateien der Sicherung überschreiben die Gerätedatenbank. "
                                       "Fortsetzen?",
                                       "The backup files replace the device database. Continue?"))
            != QMessageBox::Yes)
            return;
        const auto outcome = restore_device_backup(*root, directory, id);
        if (!outcome.ok) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), outcome.error);
            return;
        }
        fill();
        if (snapshot_) openDatabase(path(snapshot_->source_path));
        statusBar()->showMessage(text("Sicherung wiederhergestellt: %1",
                                      "Backup restored: %1").arg(outcome.snapshot.created), 5000);
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        const auto selected = tree->currentItem();
        if (!selected) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     text("Keine Sicherung ausgewählt.", "No backup selected."));
            return;
        }
        const auto id = selected->data(0, Qt::UserRole + 1).toString();
        if (QMessageBox::question(&dialog, dialog.windowTitle(),
                                  text("Diese Sicherung wird dauerhaft gelöscht. Fortsetzen?",
                                       "This backup is deleted permanently. Continue?"))
            != QMessageBox::Yes)
            return;
        QString error;
        if (!delete_device_backup(directory, id, &error)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), error);
            return;
        }
        fill();
        statusBar()->showMessage(text("Sicherung gelöscht.", "Backup deleted."), 5000);
    });
    connect(open_folder, &QPushButton::clicked, &dialog, [&] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path(directory)));
    });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.exec();
}

void Window::applyPodcastBadge(const QString& mode) {
    // localPodcastBrowser.py:576-589: which counter a subscription row shows.
    const auto badge = mode == QLatin1String("not_transferred") ? PodcastBadge::notTransferred
                                                                : PodcastBadge::unplayed;
    if (podcast_feeds_) podcast_feeds_->badgeMode(badge);
    if (podcast_badge_unplayed_ && podcast_badge_not_transferred_) {
        const QSignalBlocker block_a(podcast_badge_unplayed_);
        const QSignalBlocker block_b(podcast_badge_not_transferred_);
        podcast_badge_unplayed_->setChecked(badge == PodcastBadge::unplayed);
        podcast_badge_not_transferred_->setChecked(badge == PodcastBadge::notTransferred);
    }
}


int Window::localPlaylistCount() {
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) return 0;
    return static_cast<int>(store.all().size());
}

void Window::chooseMusicFolders() {
    // settings_schema.py:214-215 and infrastructure/media_folders.py: the list
    // holds one {directory, recurse, media_types} entry per folder. The port then
    // runs its normal folder import, so the index gets the collection key the
    // reference would write for the same folder.
    const auto folder = QFileDialog::getExistingDirectory(
        this, text("Musikordner festlegen", "Choose music folders"), QDir::homePath(),
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (folder.isEmpty()) return;
    auto entries = settings_store_.mediaFolders();
    bool known = false;
    for (const auto& value : entries) {
        const auto directory = value.toObject().value(QStringLiteral("directory")).toString();
        if (QString::compare(QDir::cleanPath(directory), QDir::cleanPath(folder),
                             Qt::CaseInsensitive) == 0) {
            known = true;
            break;
        }
    }
    if (!known) {
        QJsonObject entry;
        entry.insert(QStringLiteral("directory"), QDir::toNativeSeparators(QDir::cleanPath(folder)));
        entry.insert(QStringLiteral("recurse"), true);
        entry.insert(QStringLiteral("media_types"),
                     QJsonArray{QStringLiteral("music"), QStringLiteral("video"),
                                QStringLiteral("photo"), QStringLiteral("playlists")});
        entries.append(entry);
        settings_store_.setMediaFolders(entries);
        commitSettings();
    }
    statusBar()->showMessage(text("Musikordner: ", "Music folder: ") + folder, 8000);
    importFolder(folder);
}


void Window::poll() {
    const auto notice = reader_.take_notice(); if (!notice || notice->ticket != ticket_) return;
    if (notice->stage == LibraryLoadStage::failed || notice->stage == LibraryLoadStage::cancelled) {


        last_error_ = notice->stage == LibraryLoadStage::failed ? string(notice->error) : QString{};
        opening_ = false; candidate_.reset(); requested_ = committed_; setBusy(false); poll_.stop();
        if (!debounce_.isActive()) { QSignalBlocker block(search_); search_->setText(string(committed_.search)); }
        { QSignalBlocker block(tree_->selectionModel()), pc_block(pc_tree_->selectionModel());
          tree_->setCurrentIndex(snapshot_ && !snapshot_->host_index ? sources_->indexForFilter(committed_) : QModelIndex{});
          pc_tree_->setCurrentIndex(snapshot_ && snapshot_->host_index ? pc_sources_->indexForFilter(committed_) : QModelIndex{}); }
        statusBar()->showMessage(last_error_.isEmpty() ? text("Abgebrochen", "Cancelled") : last_error_);
        if (!notice->choices.empty()) {
            QStringList titles; for (const auto& choice : notice->choices) titles.push_back(string(choice.title));
            bool accepted = false;
            const auto chosen = QInputDialog::getItem(this, text("PC-Sammlung auswählen", "Choose PC Collection"), QString{}, titles, 0, false, &accepted);
            const auto index = titles.indexOf(chosen);
            if (accepted && index >= 0) openHostIndex(path(notice->path), notice->choices[static_cast<std::size_t>(index)].key);
            else { last_error_.clear(); statusBar()->showMessage(text("Abgebrochen", "Cancelled")); }
        }
        return;
    }
    if (notice->stage != LibraryLoadStage::ready) return;
    if (!notice->selection) {
        candidate_ = notice->snapshot; requested_ = {}; requested_.sort = TrackSort::title;
        if (candidate_->host_index) requested_.category = MediaCategory::music;
        ticket_ = reader_.select(candidate_, requested_); return;
    }
    const bool new_source = snapshot_ != notice->snapshot;
    snapshot_ = notice->snapshot; tracks_->replace(snapshot_, notice->selection); committed_ = requested_; opening_ = false;
    {
        QSignalBlocker block(table_->horizontalHeader());
        table_->horizontalHeader()->setSortIndicatorShown(committed_.sort != TrackSort::source_order);
        const auto column = committed_.sort == TrackSort::artist ? 1 : committed_.sort == TrackSort::album ? 2 : committed_.sort == TrackSort::duration ? 3 : 0;
        table_->horizontalHeader()->setSortIndicator(column, committed_.ascending ? Qt::AscendingOrder : Qt::DescendingOrder);
    }
    if (new_source) {
        candidate_.reset();
        auto& stored = snapshot_->host_index ? host_snapshot_ : device_snapshot_;
        auto model = snapshot_->host_index ? pc_sources_ : sources_; auto source_tree = snapshot_->host_index ? pc_tree_ : tree_;
        if (stored != snapshot_) { stored = snapshot_; QSignalBlocker block(source_tree->selectionModel()); model->replace(snapshot_); }
        source_tree->show(); source_tree->expand(model->index(0, 0));
    }
    (snapshot_->host_index ? host_filter_ : device_filter_) = committed_;
    { QSignalBlocker block(search_); search_->setText(string(committed_.search)); }
    { QSignalBlocker block(tree_->selectionModel()), pc_block(pc_tree_->selectionModel());
      auto active_tree = snapshot_->host_index ? pc_tree_ : tree_; auto inactive_tree = snapshot_->host_index ? tree_ : pc_tree_;
      auto model = snapshot_->host_index ? pc_sources_ : sources_;
      inactive_tree->clearSelection(); inactive_tree->setCurrentIndex({});
      const auto selected = model->indexForFilter(committed_); active_tree->setCurrentIndex(selected); active_tree->expand(selected.parent()); }
    setBusy(false); poll_.stop(); close_->setEnabled(true);
    retranslate();
    statusBar()->showMessage(QString::number(tracks_->rowCount()) + text(" Titel", " tracks"));
}
int Window::currentPage() const { return central_ ? central_->currentIndex() : kPageDevice; }
int Window::pageCount() const { return central_ ? central_->count() : 0; }
void Window::setPage(int page) {
    if (!central_ || central_->count() == 0) return;
    // app.py:1216 clamps a restored page instead of trusting the old index.
    restore_page_ = std::clamp(page, 0, central_->count() - 1);
    central_->setCurrentIndex(restore_page_);
}
void Window::showCategory(int category) {
    // app.py:1126-1134: a category opens its page; the reference then displays
    // the matching library category (library_navigation.py:33-46). The location
    // bar names what is shown (window_layout.py:60).
    restore_category_ = category;
    if (auto* row = findChild<QPushButton*>(QStringLiteral("libraryCategory%1").arg(category)))
        if (auto* location = findChild<QLabel*>(QStringLiteral("locationBar")))
            location->setText(row->text());
    switch (category) {
    case kSidebarMusicCategory: setPage(kPageLibrary); applyCategoryFilter(MediaCategory::music); break;
    case kSidebarVideoCategory: setPage(kPageLibrary); applyCategoryFilter(MediaCategory::videos); break;
    case kSidebarPodcastCategory: setPage(kPagePodcasts); break;
    case kSidebarPhotoCategory: setPage(kPagePhotos); break;
    default: setPage(kPageDevice); break;
    }
}
void Window::applyCategoryFilter(MediaCategory category) {
    // The reference merges films, series and videos under "Videos"; the port's
    // source tree keeps them apart, so the sidebar commits the plain category.
    if (!snapshot_ || busy_) return;
    auto filter = committed_;
    filter.category = category;
    filter.playlist_id.reset();
    submit(std::move(filter));
}
void Window::applyPageState() {
    // app.py:1217-1218 restores page and category after a rebuild.
    if (central_ && central_->count() > 0) central_->setCurrentIndex(std::min(restore_page_, central_->count() - 1));
    restore_page_ = currentPage();
    if (sidebar_) sidebar_->selectCategory(restore_category_);
}
void Window::updateSidebarInfo() {
    if (!sidebar_) return;
    if (!snapshot_ || snapshot_->host_index) {
        // A saved PC index is not a device: the card stays empty (app.py:1346).
        sidebar_->clearDeviceInfo();
        return;
    }
    // app.py:1456-1487 fills the card from the loaded device library.
    QString name;
    for (const auto& playlist : snapshot_->playlists)
        if (playlist.master && playlist.title) { name = QString::fromStdString(*playlist.title); break; }
    // app.py:1456 falls back to the identity name and then to "Unk iPod".
    if (name.isEmpty()) name = device_label_.isEmpty() ? QStringLiteral("Unk iPod") : device_label_;
    std::set<std::string> albums; // build_album_list (app.py:1438)
    std::int64_t duration = 0;
    for (const auto& track : snapshot_->tracks) {
        if (track.duration_ms) duration += static_cast<std::int64_t>(*track.duration_ms);
        if (track.album && !track.album->empty()) albums.insert(*track.album);
    }
    // size_bytes stays 0: the reference only shows it in the card tooltip, which
    // the port has not built yet.
    sidebar_->updateDeviceInfo(name, device_label_, static_cast<int>(snapshot_->tracks.size()),
                               static_cast<int>(albums.size()), 0, duration);
    // library_navigation.py:9-11 shows the video and podcast categories. The
    // photo category follows the reference: it appears for a device that owns a
    // photo database and stays unclickable otherwise.
    bool photo_database = false;
    if (const auto device = deviceRoot(); device) {
        const auto photos = ipod::read_photo_database(*device);
        photo_database = photos.present && photos.valid;
    }
    sidebar_->setVideoVisible(true);
    sidebar_->setPodcastVisible(true);
    sidebar_->setPhotoVisible(true);
    sidebar_->setCategoryEnabled(kSidebarPhotoCategory, photo_database);
    // app.py:1486 would enable the tag-fix row for a non-empty library; that
    // feature is not ported, so the row stays visibly disabled.
    sidebar_->setTagFixesAvailable(false);
}
void Window::copySelection() {
    QStringList lines;
    for (const auto& index : table_->selectionModel()->selectedRows()) {
        const auto row = tracks_->track(index.row()); if (row) lines.push_back(optional(row->title) + QLatin1Char('\t') + optional(row->artist) + QLatin1Char('\t') + optional(row->album));
    }
    if (!lines.empty()) QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}
std::optional<std::filesystem::path> Window::deviceRoot() const {
    if (!snapshot_ || snapshot_->host_index) return std::nullopt;
    const auto itunes = snapshot_->source_path.parent_path();
    if (itunes.filename() != "iTunes") return std::nullopt;
    const auto control = itunes.parent_path();
    if (control.filename() != "iPod_Control") return std::nullopt;
    return control.parent_path();
}
bool Window::eventFilter(QObject* watched, QEvent* event) {
    if (watched != tree_->viewport()) return QMainWindow::eventFilter(watched, event);
    // The device pane shows its accent frame while a drop is over the device
    // (window_layout.py:72-81, property podsyncDropActive).
    const auto set_drop_frame = [this](bool active) {
        if (!device_pane_ || device_pane_->property("podsyncDropActive").toBool() == active) return;
        device_pane_->setProperty("podsyncDropActive", active);
        device_pane_->style()->unpolish(device_pane_);
        device_pane_->style()->polish(device_pane_);
        device_pane_->update();
    };
    const auto target = [this](const QPoint& point) {
        const auto filter = sources_->filter(tree_->indexAt(point));
        return filter.category ? *filter.category : MediaCategory::unknown;
    };
    const auto supported = [](MediaCategory category) {
        return category == MediaCategory::music || category == MediaCategory::podcasts ||
               category == MediaCategory::audiobooks;
    };
    if (event->type() == QEvent::DragEnter) {
        auto* drag = static_cast<QDragEnterEvent*>(event);
        const bool allowed = snapshot_ && !snapshot_->host_index && !transfer_->progress().active() &&
                             supported(target(drag->position().toPoint())) && drag->mimeData()->hasUrls();
        if (allowed) drag->acceptProposedAction(); else drag->ignore();
        set_drop_frame(allowed);
        return true;
    }
    if (event->type() == QEvent::DragMove) {
        auto* drag = static_cast<QDragMoveEvent*>(event);
        if (snapshot_ && !snapshot_->host_index && !transfer_->progress().active() &&
            supported(target(drag->position().toPoint())))
            drag->acceptProposedAction();
        else
            drag->ignore();
        return true;
    }
    if (event->type() == QEvent::DragLeave) {
        set_drop_frame(false);
        return false;
    }
    if (event->type() == QEvent::Drop) {
        set_drop_frame(false);
        auto* drop = static_cast<QDropEvent*>(event);
        const auto category = target(drop->position().toPoint());
        if (!snapshot_ || snapshot_->host_index || !supported(category)) { drop->ignore(); return true; }
        QStringList files;
        for (const auto& url : drop->mimeData()->urls()) {
            const auto file = url.toLocalFile();
            const auto suffix = QFileInfo(file).suffix().toLower();
            if (suffix == "mp3" || suffix == "m4a" || suffix == "m4b") files.push_back(file);
        }
        if (files.isEmpty()) { drop->ignore(); return true; }
        startTransfer(files, category == MediaCategory::music ? ipod::MediaKind::music
                           : category == MediaCategory::podcasts ? ipod::MediaKind::podcast
                                                                 : ipod::MediaKind::audiobook);
        drop->acceptProposedAction();
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}
void Window::startTransfer(const QStringList& files, ipod::MediaKind kind) {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet.", "No device is open."));
        return;
    }
    if (transfer_->progress().active()) return;
    std::uintmax_t bytes = 0;
    for (const auto& file : files) bytes += static_cast<std::uintmax_t>(QFileInfo(file).size());
    const auto category = kind == ipod::MediaKind::music ? text("Musik", "Music")
                        : kind == ipod::MediaKind::podcast ? text("Podcasts", "Podcasts")
                                                           : text("Hörbücher", "Audiobooks");
    QMessageBox confirm(this);
    confirm.setIcon(QMessageBox::Warning);
    confirm.setWindowTitle(text("Übertragung bestätigen", "Confirm transfer"));
    confirm.setText(text("Dateien auf das Gerät übertragen?", "Transfer files to the device?"));
    confirm.setInformativeText(QString::number(files.size()) + text(" Datei(en), ", " file(s), ") +
        QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0), 'f', 1) + " MB → " + category +
        text("\nDie Gerätedatenbank wird neu geschrieben; die vorherige wird gesichert.",
             "\nThe device database will be rewritten; the previous one is backed up."));
    confirm.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes) {
        statusBar()->showMessage(text("Abgebrochen", "Cancelled"));
        return;
    }
    std::vector<std::filesystem::path> paths;
    paths.reserve(static_cast<std::size_t>(files.size()));
    for (const auto& file : files) paths.push_back(fs_path(file));
    transfer_database_path_ = path(snapshot_->source_path);
    try {
        transfer_->start(*root, std::move(paths), kind);
    } catch (const std::exception& error) {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
        return;
    }
    progress_->setRange(0, static_cast<int>(files.size()));
    progress_->setValue(0);
    progress_->show();
    transfer_poll_.start();
    statusBar()->showMessage(text("Übertragung läuft…", "Transferring…"));
}
void Window::pollTransfer() {
    if (!transfer_) return;
    if (const auto finished = transfer_->take_finished()) {
        transfer_poll_.stop();
        progress_->hide();
        progress_->setRange(0, 0);
        statusBar()->showMessage(string(finished->message));
        if (finished->stage == TransferStage::done) {
            if (!transfer_database_path_.isEmpty()) openDatabase(transfer_database_path_);
        } else if (finished->stage == TransferStage::failed) {
            QMessageBox::critical(this, text("Übertragung fehlgeschlagen", "Transfer failed"),
                                  string(finished->error));
        }
        return;
    }
    const auto progress = transfer_->progress();
    if (!progress.active()) return;
    progress_->show();
    progress_->setRange(0, static_cast<int>(progress.files));
    progress_->setValue(static_cast<int>(progress.files_done));
    statusBar()->showMessage(string(progress.message));
}

// ── podcast catalogue ────────────────────────────────────────────────────
void Window::syncPodcasts() {
    if (!podcast_dock_ || !podcasts_) return;
    const auto root = deviceRoot();
    if (!root) {
        if (podcast_root_.empty()) return;
        podcast_poll_.stop();
        podcast_refresh_next_ = -1;
        podcast_progress_->hide();
        podcasts_->close();
        podcast_root_.clear();
        podcast_status_->clear();
        refreshPodcastViews();
        podcast_dock_->hide();
        return;
    }
    if (podcast_root_ == *root && podcasts_->opened()) return;
    podcast_poll_.stop();
    podcast_progress_->hide();
    podcast_root_ = *root;
    std::string error;
    if (!podcasts_->open(*root, error)) {
        // A malformed subscription file is reported, never replaced.
        podcast_status_->setText(text("Die Abo-Datei konnte nicht gelesen werden: ",
                                      "The subscription file could not be read: ") +
                                 QString::fromUtf8(error.c_str()));
    } else if (podcasts_->feeds().empty()) {
        podcast_status_->setText(text("Noch keine Abos. Über „Abo hinzufügen…“ beginnt eines.",
                                      "No subscriptions yet. Start one with \"Add subscription…\"."));
    } else {
        podcast_status_->clear();
    }
    refreshPodcastViews();
    podcast_dock_->show();
}

void Window::applyPodcastFeedSelection(int feed_row) {
    const auto feeds = podcasts_ ? podcasts_->feeds() : std::vector<PodcastFeed>{};
    podcast_episodes_->replace(feed_row >= 0 && feed_row < static_cast<int>(feeds.size())
                                   ? feeds[static_cast<std::size_t>(feed_row)].episodes
                                   : std::vector<PodcastEpisode>{});
    if (feed_row >= 0 && podcast_episode_filter_->rowCount() > 0 &&
        !podcast_episode_table_->currentIndex().isValid())
        podcast_episode_table_->setCurrentIndex(podcast_episode_filter_->index(0, 0));
}

void Window::updatePodcastActions() {
    const auto row = podcast_feed_table_ ? podcast_feed_table_->currentIndex().row() : -1;
    const bool opened = podcasts_ && podcasts_->opened();
    const bool active = podcasts_ && podcasts_->progress().active();
    const bool has_feed = row >= 0;
    const bool has_episode = podcast_episode_table_ && podcast_episode_table_->currentIndex().row() >= 0;
    podcast_subscribe_->setEnabled(opened && !active);
    podcast_subscribe_button_->setEnabled(opened && !active);
    podcast_refresh_->setEnabled(opened && has_feed && !active);
    podcast_refresh_button_->setEnabled(opened && has_feed && !active);
    podcast_remove_->setEnabled(opened && has_feed && !active);
    podcast_remove_button_->setEnabled(opened && has_feed && !active);
    podcast_settings_->setEnabled(opened && has_feed && !active);
    podcast_settings_button_->setEnabled(opened && has_feed && !active);
    const bool can_apply = opened && has_feed && !active && !transfer_->progress().active() &&
                           snapshot_ && snapshot_->database && !snapshot_->host_index;
    podcast_apply_->setEnabled(can_apply);
    podcast_apply_button_->setEnabled(can_apply);
    podcast_download_->setEnabled(opened && has_feed && has_episode && !active);
    podcast_download_button_->setEnabled(opened && has_feed && has_episode && !active);
    podcast_send_->setEnabled(opened && has_feed && has_episode && !active &&
                              !transfer_->progress().active());
    podcast_send_button_->setEnabled(opened && has_feed && has_episode && !active &&
                                     !transfer_->progress().active());
    podcast_show_->setEnabled(opened);
    if (podcast_unplayed_) podcast_unplayed_->setEnabled(opened);
    if (podcast_series_) podcast_series_->setEnabled(opened);
    if (podcast_latest_) podcast_latest_->setEnabled(opened);
}

void Window::restorePodcastTreeExpansion(const std::set<int>& feed_rows) {
    if (!podcast_tree_view_ || !podcast_tree_) return;
    for (const auto row : feed_rows) {
        const auto index = podcast_tree_->index(row, 0);
        if (index.isValid()) podcast_tree_view_->expand(index);
    }
}

void Window::selectPodcastTreeRow(const QModelIndex& index) {
    if (!index.isValid() || !podcast_tree_ || !podcast_feed_table_ || !podcast_feeds_) return;
    const auto place = podcast_tree_->location(index);
    if (place.feed < 0 || place.feed >= podcast_feeds_->rowCount()) return;
    // The dock is the action surface, so a tree pick moves its two selections.
    // The signals stay blocked: the rebuild below is this handler's own work.
    if (podcast_feed_table_->currentIndex().row() != place.feed) {
        {
            QSignalBlocker block(podcast_feed_table_->selectionModel());
            podcast_feed_table_->setCurrentIndex(podcast_feeds_->index(place.feed, 0));
        }
        applyPodcastFeedSelection(place.feed);
    }
    if (place.episode >= 0 && podcast_episode_filter_ && podcast_episode_table_) {
        // The dock lists one show's episodes and its filter may hide some of
        // them, so the catalogue row has to be mapped to the visible one.
        for (int row = 0; row < podcast_episode_filter_->rowCount(); ++row) {
            const auto visible = podcast_episode_filter_->index(row, 0);
            if (podcast_episode_filter_->mapToSource(visible).row() != place.episode) continue;
            QSignalBlocker block(podcast_episode_table_->selectionModel());
            podcast_episode_table_->setCurrentIndex(visible);
            break;
        }
    }
    updatePodcastActions();
}

void Window::refreshPodcastViews() {
    if (!podcast_feeds_ || !podcast_episodes_) return;
    // A refresh must not collapse the grouped tree (PodcastTree.set_rows:94).
    std::set<int> expanded;
    if (podcast_tree_ && podcast_tree_view_)
        for (int row = 0; row < podcast_tree_->rowCount(); ++row) {
            const auto index = podcast_tree_->index(row, 0);
            if (index.isValid() && podcast_tree_view_->isExpanded(index)) expanded.insert(row);
        }
    const auto selected = podcast_feed_table_->currentIndex().row();
    const auto feeds = podcasts_ ? podcasts_->feeds() : std::vector<PodcastFeed>{};
    podcast_feeds_->replace(feeds);
    auto row = selected;
    if (row < 0 || row >= static_cast<int>(feeds.size())) row = feeds.empty() ? -1 : 0;
    {
        QSignalBlocker block(podcast_feed_table_->selectionModel());
        if (row >= 0) podcast_feed_table_->setCurrentIndex(podcast_feeds_->index(row, 0));
        else podcast_feed_table_->clearSelection();
    }
    applyPodcastFeedSelection(row);
    // The tree reads the whole catalogue, the dock's episode table one show.
    if (podcast_tree_) {
        podcast_tree_->replace(feeds);
        restorePodcastTreeExpansion(expanded);
    }
    updatePodcastActions();
}


void Window::pollPodcasts() {
    if (!podcasts_) return;
    if (const auto finished = podcasts_->take_finished()) {
        podcast_poll_.stop();
        podcast_progress_->hide();
        podcast_progress_->setRange(0, 0);
        refreshPodcastViews();
        QString message;
        if (finished->task == PodcastTask::failed && finished->error == "Abgebrochen") {
            message = text("Abgebrochen.", "Cancelled.");
        } else if (finished->task == PodcastTask::failed) {
            message = QString::fromUtf8(finished->error.c_str());
            last_error_ = message;
        } else {
            message = text("Fertig: ", "Finished: ") + QString::fromStdString(finished->message);
        }
        podcast_status_->setText(message);
        statusBar()->showMessage(message);
        // The chain of "Alle Feeds aktualisieren" starts its next subscription
        // now that this run finished; a failed feed does not abort the others.
        if (podcast_refresh_next_ >= 0) {
            const auto feeds = podcasts_->feeds();
            if (podcast_refresh_next_ < static_cast<int>(feeds.size())) {
                const int next = podcast_refresh_next_++;
                podcasts_->refresh(next);
                podcast_status_->setText(text("Feeds werden aktualisiert: ", "Refreshing feeds: ") +
                                         QString::number(next + 1) + QStringLiteral("/") +
                                         QString::number(static_cast<int>(feeds.size())));
                podcast_progress_->show();
                refreshPodcastViews();
                podcast_poll_.start();
            } else {
                podcast_refresh_next_ = -1;
            }
        }
        return;
    }
    const auto progress = podcasts_->progress();
    if (!progress.active()) return;
    podcast_progress_->show();
    if (progress.task == PodcastTask::downloading) {
        if (progress.total > 0) {
            podcast_progress_->setRange(0, 100);
            podcast_progress_->setValue(static_cast<int>(progress.received * 100 / progress.total));
        } else {
            podcast_progress_->setRange(0, 0);
        }
        const auto percent = progress.total > 0 ? QString::number(progress.received * 100 / progress.total) + " %"
                                                : QString::number(progress.received / 1024) + " KB";
        podcast_status_->setText(text("Folge wird geladen: ", "Downloading the episode: ") + percent);
    } else if (progress.task == PodcastTask::saving) {
        podcast_progress_->setRange(0, 0);
        podcast_status_->setText(text("Abo wird auf dem Gerät gespeichert…",
                                      "Saving the subscription on the device…"));
    } else {
        podcast_progress_->setRange(0, 0);
        podcast_status_->setText(text("Feed wird geladen…", "Loading the feed…"));
    }
}

std::optional<std::filesystem::path> Window::podcastDirectory() {
    QString directory;
    if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty())
        directory = portable + "/data/podcasts";
    else
        directory = QDir::homePath() + "/iOpenPod/podcasts";
    std::error_code error;
    std::filesystem::create_directories(path(directory), error);
    if (error) {
        last_error_ = text("Der Podcast-Ordner konnte nicht angelegt werden.",
                           "The podcast folder could not be created.");
        statusBar()->showMessage(last_error_);
        return std::nullopt;
    }
    return path(directory);
}

void Window::subscribePodcast() {
    if (!podcasts_ || !podcasts_->opened() || podcasts_->progress().active()) return;
    bool accepted = false;
    const auto url = QInputDialog::getText(this, text("Podcast abonnieren", "Subscribe to a podcast"),
                                           text("Adresse des RSS-/Atom-Feeds:", "Address of the RSS/Atom feed:"),
                                           QLineEdit::Normal, QString{}, &accepted).trimmed();
    if (!accepted || url.isEmpty()) return;
    podcasts_->subscribe(url.toUtf8().toStdString());
    podcast_status_->setText(text("Feed wird geladen…", "Loading the feed…"));
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    refreshPodcastViews();
    podcast_poll_.start();
}

void Window::refreshPodcast() {
    if (!podcasts_ || podcasts_->progress().active()) return;
    // A manual refresh must also work from the podcast page, where the dock's
    // feed table may have no current row yet: fall back to the first feed.
    if (podcast_feed_table_ && !podcast_feed_table_->currentIndex().isValid() &&
        podcast_feeds_ && podcast_feeds_->rowCount() > 0)
        podcast_feed_table_->setCurrentIndex(podcast_feeds_->index(0, 0));
    const auto row = podcast_feed_table_->currentIndex().row();
    if (row < 0) return;
    podcasts_->refresh(row);
    podcast_status_->setText(text("Feed wird geladen…", "Loading the feed…"));
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    refreshPodcastViews();
    podcast_poll_.start();
}

void Window::refreshAllPodcasts() {
    if (!podcasts_ || !podcasts_->opened() || podcasts_->progress().active()) return;
    // The worker handles exactly one feed, so the chain stores the next index
    // and pollPodcasts() starts it when the current run finished
    // (podsyncHeader.py:176 browser._on_refresh_all).
    const auto feeds = podcasts_->feeds();
    if (feeds.empty()) {
        podcast_status_->setText(text("Noch keine Abos.", "No subscriptions yet."));
        return;
    }
    podcast_refresh_next_ = 1;
    podcasts_->refresh(0);
    podcast_status_->setText(text("Feeds werden aktualisiert: ", "Refreshing feeds: ") +
                             QStringLiteral("1/") + QString::number(static_cast<int>(feeds.size())));
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    refreshPodcastViews();
    podcast_poll_.start();
}

void Window::downloadPodcast() {
    if (!podcasts_ || podcasts_->progress().active()) return;
    const auto feed_row = podcast_feed_table_->currentIndex().row();
    // The episode table is filtered, so the visible row maps back to the feed's
    // episode list before it reaches the catalogue.
    const auto episode_row = podcast_episode_filter_
                                 ? podcast_episode_filter_->mapToSource(podcast_episode_table_->currentIndex()).row()
                                 : -1;
    if (feed_row < 0 || episode_row < 0) return;
    const auto directory = podcastDirectory();
    if (!directory) return;
    podcasts_->download(feed_row, episode_row, *directory);
    podcast_status_->setText(text("Folge wird geladen…", "Downloading the episode…"));
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    refreshPodcastViews();
    podcast_poll_.start();
}

void Window::removePodcast() {
    if (!podcasts_ || podcasts_->progress().active()) return;
    const auto row = podcast_feed_table_->currentIndex().row();
    const auto feed = podcast_feeds_->feed(row);
    if (!feed) return;
    QMessageBox confirm(this);
    confirm.setIcon(QMessageBox::Warning);
    confirm.setWindowTitle(text("Abo entfernen", "Remove subscription"));
    confirm.setText(text("Abo auf dem Gerät entfernen?", "Remove the subscription from the device?"));
    confirm.setInformativeText(QString::fromStdString(feed->title.empty() ? feed->feed_url : feed->title) +
                               text("\nBereits geladene Folgen bleiben erhalten.",
                                    "\nAlready downloaded episodes are kept."));
    confirm.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes) return;
    podcasts_->remove(row);
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    refreshPodcastViews();
    podcast_poll_.start();
}

void Window::deleteSelection() {
    // podsyncHeader.py:296-311: the open view decides. A device track goes
    // through the confirmed removal, a PC track leaves the library index; the
    // media files themselves stay where they are.
    if (!snapshot_ || !table_ || !table_->selectionModel() || !table_->selectionModel()->hasSelection())
        return;
    if (snapshot_->host_index) removeFromIndex();
    else removeSelectedTrack();
}

void Window::rescanDevice() {
    // podsyncHeader.py:98 window.resyncDevice(): the open library is read again
    // from its source file; nothing on the device is written.
    if (!snapshot_ || snapshot_->source_path.empty()) return;
    const auto source = path(snapshot_->source_path);
    if (snapshot_->host_index) openHostIndex(source, snapshot_->configuration);
    else openDatabase(source);
}

void Window::chooseManualTransfer() {
    // podsyncHeader.py:100 window.startPCSync(): the user picks media files and
    // the transfer keeps its preview, confirmation and cancellation.
    if (!deviceRoot()) return;
    const auto files = QFileDialog::getOpenFileNames(
        this, text("Medien auswählen", "Select media"), QDir::homePath(),
        text("Medien (*.mp3 *.m4a *.m4b);;Alle Dateien (*)", "Media (*.mp3 *.m4a *.m4b);;All files (*)"));
    if (files.isEmpty()) return;
    const QStringList targets{text("Musik", "Music"), text("Podcasts", "Podcasts"),
                              text("Hörbücher", "Audiobooks")};
    bool accepted = false;
    const auto target = QInputDialog::getItem(this, text("Medien übertragen", "Transfer media"),
                                              text("Ziel:", "Target:"), targets, 0, false, &accepted);
    if (!accepted) return;
    const auto index = targets.indexOf(target);
    const auto kind = index == 1 ? ipod::MediaKind::podcast
                      : index == 2 ? ipod::MediaKind::audiobook
                                   : ipod::MediaKind::music;
    startTransfer(files, kind);
}



void Window::removeSelectedTrack() {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    if (!snapshot_ || !snapshot_->database || snapshot_->host_index) return;
    const auto* track = tracks_->track(table_->currentIndex().row());
    if (!track) {
        statusBar()->showMessage(text("Keinen Titel gewählt", "No track selected"), 5000);
        return;
    }
    const auto label = track->title ? QString::fromStdString(*track->title) : QString::number(track->id);
    // The draft proves that the database can lose this track and names the
    // device file that goes with it; nothing is written before the consent.
    ipod::MediaRemovalDraft draft;
    try {
        const std::uint32_t id = track->id;
        ipod::MediaRemovalOptions options(static_cast<std::int64_t>(std::time(nullptr)));
        options.device_time = read_device_time(*root, snapshot_->source_path);
        draft = ipod::prepare_media_removal(*snapshot_->database, std::span<const std::uint32_t>(&id, 1), options);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Vom iPod entfernen", "Remove from iPod"), string(error.what()));
        return;
    }
    const auto question = QString(text("%1 wird vom iPod entfernt.\n\nDie Datei wird gelöscht und die "
                                       "Datenbank neu geschrieben. Eine Sicherung bleibt auf dem Gerät.",
                                       "%1 will be removed from the iPod.\n\nThe file is deleted and the "
                                       "database is rewritten. A backup stays on the device.")).arg(label);
    if (QMessageBox::question(this, text("Vom iPod entfernen", "Remove from iPod"), question) != QMessageBox::Yes)
        return;
    setBusy(true);
    try {
        ipod::RemovalCommitRequest request;
        const auto bytes = draft.database->bytes();
        request.database.assign(bytes.begin(), bytes.end());
        for (const auto& removed : draft.removed) request.device_locations.push_back(removed.device_location);
        const auto device = ipod::inspect_device(*root);
        const auto result = ipod::commit_removal(device, request);
        setBusy(false);
        statusBar()->showMessage(QString(text("%1 Titel entfernt, %2 Dateien gelöscht, %3 Playlist-Einträge bereinigt.",
            "%1 tracks removed, %2 files deleted, %3 playlist entries cleaned."))
            .arg(static_cast<qulonglong>(draft.removed.size()))
            .arg(static_cast<qulonglong>(result.files_removed))
            .arg(static_cast<qulonglong>(draft.removed_playlist_entries)), 8000);
        openDatabase(path(snapshot_->source_path));
    } catch (const std::exception& error) {
        setBusy(false);
        QMessageBox::warning(this, text("Vom iPod entfernen", "Remove from iPod"), string(error.what()));
    }
}
void Window::editSelectedTrack() {
    if (!snapshot_ || !snapshot_->database || snapshot_->host_index) return;
    const auto* track = tracks_ && table_ ? tracks_->track(table_->currentIndex().row()) : nullptr;
    if (!track) {
        statusBar()->showMessage(text("Keinen Titel gewählt", "No track selected"), 5000);
        return;
    }
    showTrackEditor(track->id);
}

bool Window::showTrackEditor(std::uint32_t track_id) {
    // trackEditorDialog.py: the fields of one track, grouped, with a filter.
    // The port writes the database and nothing else; file tags are not ported.
    if (!snapshot_ || !snapshot_->database) return false;
    const auto row = find_track_row(*snapshot_->database, track_id);
    if (!row || *row >= snapshot_->database->tracks.size()) return false;
    const auto track_row = *row;
    const auto specs = track_field_specs(*snapshot_->database, track_row);
    const auto values = read_track_fields(*snapshot_->database, track_row);

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("trackEditorDialog"));
    dialog.setWindowTitle(text("Titel bearbeiten", "Edit track"));
    dialog.resize(560, 640);
    auto* layout = new QVBoxLayout(&dialog);
    auto* filter = new QLineEdit;
    filter->setObjectName(QStringLiteral("trackEditorFilter"));
    filter->setPlaceholderText(text("Feld suchen…", "Filter fields…"));
    filter->setClearButtonEnabled(true);
    layout->addWidget(filter);
    auto* area = new QScrollArea;
    area->setWidgetResizable(true);
    auto* body = new QWidget;
    auto* body_layout = new QVBoxLayout(body);
    body_layout->setContentsMargins(8, 8, 8, 8);
    body_layout->setSpacing(4);

    // A row keeps the editor whose value the dialog collects on accept. A
    // chapter row keeps the timeline widget and the list it started from.
    struct Row {
        QString key;
        QString initial;
        QWidget* editor = nullptr;
        QWidget* container = nullptr;
        ChapterTimelineEditor* chapters = nullptr;
        std::vector<ipod::Chapter> chapters_before;
    };
    std::vector<Row> rows;
    QString current_group;
    for (std::size_t index = 0; index < values.size() && index < specs.size(); ++index) {
        const auto& value = values[index];
        const auto& spec = specs[index];
        if (spec.group != current_group) {
            current_group = spec.group;
            auto* heading = new QLabel(current_group);
            QFont heading_font = heading->font();
            heading_font.setBold(true);
            heading->setFont(heading_font);
            body_layout->addWidget(heading);
        }
        auto* container = new QWidget;
        auto* row_layout = new QHBoxLayout(container);
        row_layout->setContentsMargins(0, 0, 0, 0);
        row_layout->setSpacing(8);
        auto* name = new QLabel(spec.label);
        name->setMinimumWidth(180);
        row_layout->addWidget(name);
        QWidget* editor = nullptr;
        ChapterTimelineEditor* timeline = nullptr;
        std::vector<ipod::Chapter> chapters_before;
        if (!spec.editable) {
            auto* locked = new QLabel(value.text.isEmpty() ? QStringLiteral("—") : value.text);
            locked->setEnabled(false);
            locked->setTextInteractionFlags(Qt::TextSelectableByMouse);
            editor = locked;
        } else if (spec.kind == TrackFieldKind::chapters) {
            // trackEditorDialog.py:1046-1360: the timeline is a table of its own.
            timeline = new ChapterTimelineEditor(
                [this](const char* german, const char* english) {
                    return text(german, english);
                });
            chapters_before = read_track_chapters(*snapshot_->database, track_row);
            timeline->set_chapters(chapters_before);
            editor = timeline;
        } else if (spec.kind == TrackFieldKind::flag) {
            auto* box = new QCheckBox;
            box->setChecked(value.text == QStringLiteral("1"));
            editor = box;
        } else {
            auto* line = new QLineEdit(value.text);
            if (spec.long_text) line->setMinimumWidth(320);
            editor = line;
        }
        row_layout->addWidget(editor, 1);
        body_layout->addWidget(container);
        rows.push_back({value.key, value.text, editor, container, timeline,
                        std::move(chapters_before)});
    }
    body_layout->addStretch(1);
    area->setWidget(body);
    layout->addWidget(area, 1);
    const auto apply_filter = [&rows](const QString& needle) {
        for (const auto& row : rows)
            row.container->setVisible(needle.isEmpty() ||
                                      row.key.contains(needle, Qt::CaseInsensitive));
    };
    connect(filter, &QLineEdit::textChanged, area,
            [apply_filter](const QString& text) { apply_filter(text.trimmed()); });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return false;

    // Only what the user really changed reaches the draft.
    std::map<QString, QString> changes;
    for (const auto& row : rows) {
        QString text;
        if (const auto* box = qobject_cast<QCheckBox*>(row.editor))
            text = box->isChecked() ? QStringLiteral("1") : QStringLiteral("0");
        else if (const auto* line = qobject_cast<QLineEdit*>(row.editor))
            text = line->text();
        else
            continue;
        if (text != row.initial) changes[row.key] = text;
    }

    // A chapter timeline is a list, not a text value: it is collected here and
    // travels in the same draft as the text changes.
    std::optional<std::vector<ipod::Chapter>> chapters;
    for (const auto& row : rows) {
        if (row.chapters == nullptr) continue;
        QString error;
        auto edited = row.chapters->chapters(&error);
        if (!error.isEmpty()) {
            // The reference refuses the whole dialog instead of dropping a row.
            QMessageBox::warning(this, text("Kapitel nicht übernommen",
                                            "Chapters were not applied"),
                                 error);
            return false;
        }
        const auto same =
            edited.size() == row.chapters_before.size() &&
            std::equal(edited.begin(), edited.end(), row.chapters_before.begin(),
                       [](const ipod::Chapter& left, const ipod::Chapter& right) {
                           return left.start_ms == right.start_ms && left.title == right.title;
                       });
        if (!same) chapters = std::move(edited);
    }
    if (changes.empty() && !chapters) return false;

    // The reference writes the same values into the media file (jobs.py:1656-1760).
    // The port does that for MP3; a tag changes the file size, so the database
    // receives the new size in the same draft.
    QString tag_note;
    std::optional<std::uint64_t> media_size;
    {
        auto values_after = values;
        for (auto& value : values_after) {
            const auto changed = changes.find(value.key);
            if (changed != changes.end()) value.text = changed->second;
        }
        QString location;
        for (const auto& value : values_after)
            if (value.key == QLatin1String("Location")) location = value.text;
        const auto root = deviceRoot();
        const auto lower = location.toLower();
        const bool is_mp3 = lower.endsWith(QLatin1String(".mp3"));
        const bool is_mp4 = lower.endsWith(QLatin1String(".m4a")) ||
                            lower.endsWith(QLatin1String(".m4v")) ||
                            lower.endsWith(QLatin1String(".mp4")) ||
                            lower.endsWith(QLatin1String(".mov"));
        if (!root || location.isEmpty()) {
            tag_note = text("Kein Dateipfad; nur die Datenbank wurde geschrieben.",
                            "No file path; only the database was written.");
        } else if (!is_mp3 && !is_mp4) {
            tag_note = text("Datei-Tags schreibt der Port nur für MP3 und MP4.",
                            "The port writes file tags for MP3 and MP4 only.");
        } else {
            auto relative = location;
            relative.replace(QLatin1Char(':'), QLatin1Char('/'));
            while (relative.startsWith(QLatin1Char('/'))) relative.remove(0, 1);
            const auto file = *root / fs_path(relative);
            std::error_code exists_error;
            if (!std::filesystem::is_regular_file(file, exists_error) || exists_error) {
                tag_note = text("Die Musikdatei fehlt; nur die Datenbank wurde geschrieben.",
                                "The media file is missing; only the database was written.");
            } else {
                std::ifstream in(file, std::ios::binary);
                std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                                std::istreambuf_iterator<char>());
                const auto tags_for_file = file_tags_from_fields(values_after);
                std::vector<std::uint8_t> tagged_bytes;
                bool tagged_changed = false;
                if (is_mp3) {
                    const auto tagged = write_id3v2_tag(bytes, tags_for_file);
                    tagged_bytes = tagged.bytes;
                    tagged_changed = tagged.changed;
                } else {
                    const auto tagged = write_mp4_tags(bytes, tags_for_file);
                    tagged_bytes = tagged.bytes;
                    tagged_changed = tagged.changed;
                    if (!tagged_changed && !tagged.note.empty())
                        tag_note = QString::fromStdString(tagged.note);
                }
                if (!tagged_changed) {
                    if (tag_note.isEmpty())
                        tag_note = text("Keine Datei-Tags zu schreiben.",
                                        "No file tags to write.");
                } else {
                    auto temp = file;
                    temp += ".tags.tmp";
                    {
                        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                        out.write(reinterpret_cast<const char*>(tagged_bytes.data()),
                                  static_cast<std::streamsize>(tagged_bytes.size()));
                    }
                    std::error_code rename_error;
                    std::filesystem::rename(temp, file, rename_error);
                    if (rename_error) {
                        std::error_code cleanup;
                        std::filesystem::remove(temp, cleanup);
                        tag_note = text("Die Datei-Tags konnten nicht geschrieben werden.",
                                        "The file tags could not be written.");
                    } else {
                        media_size = static_cast<std::uint64_t>(tagged_bytes.size());
                    }
                }
            }
        }
    }

    TrackEditOptions options;
    options.media_size = media_size;
    const auto applied = apply_track_fields(*snapshot_->database, track_row, changes, options);
    if (!applied.warnings.empty()) {
        QStringList warnings;
        for (const auto& warning : applied.warnings) warnings << warning;
        QMessageBox::information(this, text("Titel bearbeiten", "Edit track"),
                                 warnings.join(QLatin1Char('\n')));
    }
    if (!applied.content_changed) return false;

    // One guarded database write, the same path the other editors use.
    const auto root = deviceRoot();
    if (!root) return false;
    setBusy(true);
    try {
        const auto device = ipod::inspect_device(*root);
        ipod::RemovalCommitRequest request;
        request.database = applied.bytes;
        (void)ipod::commit_removal(device, request);
    } catch (const std::exception& failure) {
        setBusy(false);
        QMessageBox::warning(this, text("Titel bearbeiten", "Edit track"),
                             QString::fromUtf8(failure.what()));
        return false;
    }
    setBusy(false);
    auto message = text("%1 Feld(er) geschrieben.", "%1 field(s) written.")
                       .arg(static_cast<qulonglong>(applied.changed_fields));
    if (!tag_note.isEmpty()) message += QStringLiteral("  ") + tag_note;
    statusBar()->showMessage(message, 8000);
    openDatabase(path(snapshot_->source_path));
    return true;
}


void Window::ejectDevice() {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    const auto label = device_label_.isEmpty() ? QString::fromStdString(root->string()) : device_label_;
    const auto question = QString(text("%1 wird ausgeworfen.\n\nDie Ansicht wird geschlossen; danach kann das "
                                       "Gerät entfernt werden.",
                                       "%1 will be ejected.\n\nThe view is closed afterwards and the device can be "
                                       "unplugged.")).arg(label);
    if (QMessageBox::question(this, text("iPod auswerfen", "Eject iPod"), question) != QMessageBox::Yes)
        return;
    setBusy(true);
    try {
        // Nothing may keep the volume busy: stop the reader first, then hand the
        // drive to the operating system.
        reader_.cancel(); poll_.stop();
        const auto result = ipod::eject_device(*root);
        setBusy(false);
        if (!result.ejected) {
            QMessageBox::warning(this, text("iPod auswerfen", "Eject iPod"), QString::fromStdString(result.message));
            return;
        }
        // The source path is gone: close the view exactly like the Close action.
        if (close_->isEnabled()) close_->trigger();
        statusBar()->showMessage(QString::fromStdString(result.message), 8000);
    } catch (const std::exception& error) {
        setBusy(false);
        QMessageBox::warning(this, text("iPod auswerfen", "Eject iPod"), string(error.what()));
    }
}
void Window::checkDeviceIntegrity() {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    if (integrity_running_) return;
    integrity_running_ = true;
    integrity_->setEnabled(false);
    setBusy(true);
    statusBar()->showMessage(text("Gerät wird geprüft…", "Checking the device…"));
    integrity_done_ = std::make_shared<std::atomic<bool>>(false);
    integrity_outcome_ = std::make_shared<IntegrityOutcome>();
    integrity_stop_ = std::make_shared<std::stop_source>();
    auto done = integrity_done_;
    auto outcome = integrity_outcome_;
    auto stop = integrity_stop_;
    auto mutex = &integrity_mutex_;
    const auto device_path = *root;
    integrity_thread_ = std::thread([done, outcome, stop, mutex, device_path] {
        IntegrityOutcome result;
        try {
            const auto report = ipod::check_device_integrity(device_path, {}, stop->get_token());
            result.ok = true;
            result.summary = report.summary();
            constexpr std::size_t limit = 12;
            for (const auto& missing : report.missing_files) {
                if (result.details.size() >= limit) break;
                result.details.push_back((missing.title.empty() ? std::string("(ohne Titel)") : missing.title) +
                                         " \xE2\x80\x94 " + missing.location);
            }
            for (const auto& orphan : report.orphan_files) {
                if (result.details.size() >= limit) break;
                result.details.push_back(orphan.filename().string());
            }
            for (const auto& stale : report.stale_mappings) {
                if (result.details.size() >= limit) break;
                result.details.push_back("iOpenPod.json: " + stale.fingerprint + " \xE2\x86\x92 " +
                                         std::to_string(stale.db_track_id));
            }
            if (report.mapping_rebuild_required && result.details.size() < limit)
                result.details.push_back("iOpenPod.json: needs a guarded rebuild");
        } catch (const std::exception& error) {
            result.ok = false;
            result.error = error.what();
        }
        {
            std::lock_guard lock(*mutex);
            *outcome = std::move(result);
        }
        *done = true;
    });
    integrity_poll_.start();
}
void Window::pollIntegrity() {
    if (!integrity_running_ || !integrity_done_ || !integrity_done_->load()) return;
    integrity_poll_.stop();
    if (integrity_thread_.joinable()) integrity_thread_.join();
    IntegrityOutcome outcome;
    {
        std::lock_guard lock(integrity_mutex_);
        outcome = *integrity_outcome_;
    }
    integrity_running_ = false;
    integrity_done_.reset();
    integrity_outcome_.reset();
    integrity_stop_.reset();
    setBusy(false);
    updateDeviceActions();
    if (!outcome.ok) {
        QMessageBox::warning(this, text("Geräteprüfung", "Device check"), QString::fromStdString(outcome.error));
        return;
    }
    QString message = QString::fromStdString(outcome.summary);
    if (!outcome.details.empty()) {
        message += QStringLiteral("\n\n");
        for (const auto& detail : outcome.details)
            message += QString::fromStdString(detail) + QStringLiteral("\n");
        if (outcome.details.size() >= 12)
            message += text("… (gekürzt)", "… (shortened)");
    }
    QMessageBox box(QMessageBox::Information, text("Geräteprüfung", "Device check"), message,
                    QMessageBox::Ok, this);
    box.exec();
    statusBar()->showMessage(QString::fromStdString(outcome.summary), 8000);
}

QString Window::deviceSummary() const {
    const auto root = deviceRoot();
    if (!root) return text("Kein Gerät geöffnet.", "No device open.");
    const auto separator = QStringLiteral(" · ");
    const auto gib = [](std::uintmax_t bytes) {
        return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 'f', 1) +
               QStringLiteral(" GB");
    };
    QStringList lines;
    try {
        const auto info = ipod::inspect_device(*root);
        QString model = text("nicht in der Modelltabelle", "not in the model table");
        if (info.model) {
            model = QString::fromStdString(info.model->family);
            if (!info.model->generation.empty())
                model += QLatin1Char(' ') + QString::fromStdString(info.model->generation);
            if (!info.model->capacity.empty())
                model += separator + QString::fromStdString(info.model->capacity);
            if (!info.model->color.empty())
                model += separator + QString::fromStdString(info.model->color);
        }
        lines << text("Modell: ", "Model: ") + model;
        if (!info.identity.model_number.empty())
            lines << text("Modellnummer: ", "Model number: ") +
                         QString::fromStdString(info.identity.model_number);
        if (!info.identity.serial_number.empty())
            lines << text("Seriennummer: ", "Serial number: ") +
                         QString::fromStdString(info.identity.serial_number);
        if (!info.identity.firewire_guid_hex.empty())
            lines << QStringLiteral("FireWire: ") + QString::fromStdString(info.identity.firewire_guid_hex);
        const auto scheme = info.hashing_scheme == 1   ? QStringLiteral("HASH58")
                            : info.hashing_scheme == 2 ? QStringLiteral("HASH72")
                            : info.hashing_scheme == 3 ? QStringLiteral("HASHAB")
                                                       : text("keine", "none");
        lines << text("Signatur: ", "Checksum: ") + scheme;
        lines << text("Datenbank: ", "Database: ") + QString::number(info.database_version) +
                     (info.compressed ? text(" (komprimiert)", " (compressed)") : QString{});
    } catch (const std::exception& error) {
        lines << QString::fromStdString(error.what());
    }
    std::error_code error;
    const auto space = std::filesystem::space(*root, error);
    if (!error)
        lines << text("Speicher: ", "Storage: ") + gib(space.capacity - space.available) +
                     text(" belegt von ", " used of ") + gib(space.capacity) + text(", ", ", ") +
                     gib(space.available) + text(" frei", " free");
    if (snapshot_) {
        lines << text("Titel: ", "Tracks: ") + QString::number(snapshot_->tracks.size());
        lines << text("Playlists: ", "Playlists: ") + QString::number(snapshot_->playlists.size());
    }
    const auto photos = ipod::read_photo_database(*root);
    if (photos.present) {
        if (!photos.valid)
            lines << text("Fotos: Datenbank nicht lesbar", "Photos: database unreadable");
        else
            lines << text("Fotos: ", "Photos: ") + QString::number(photos.photos.size()) +
                         text(" in ", " in ") + QString::number(photos.albums.size()) +
                         text(" Alben", " albums");
    }
    // EstimatedDeviceTotals the device itself reports (itunes_prefs.py:65-102).
    if (const auto totals = ipod::read_device_totals(*root)) {
        lines << text("Gerätetotals: ", "Device totals: ") +
                     QString::number(totals->total_music_tracks) + text(" Musik, ", " music, ") +
                     QString::number(totals->total_video_tracks) + text(" Video, ", " video, ") +
                     QString::number(totals->total_podcast_tracks) + text(" Podcasts", " podcasts") +
                     text(" · laut iTunesPrefs.plist belegt: ", " · used per iTunesPrefs.plist: ") +
                     gib(static_cast<std::uintmax_t>(std::max<std::int64_t>(0, totals->used_bytes())));
    } else {
        lines << text("Gerätetotals: keine iTunesPrefs.plist", "Device totals: no iTunesPrefs.plist");
    }
    return lines.join(QLatin1Char('\n'));
}

void Window::showDeviceInfo() {
    if (!deviceRoot()) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    QMessageBox box(QMessageBox::Information, text("Geräteinformationen", "Device information"),
                    deviceSummary(), QMessageBox::Ok, this);
    box.exec();
}


ipod::DeviceTotalsInput Window::deviceTotals() const {
    // database_commit.py:215-237 buckets every track by its media type and sums
    // size, whole seconds and count; the port has the category and the duration.
    ipod::DeviceTotalsInput totals;
    if (!snapshot_) return totals;
    for (const auto& track : snapshot_->tracks) {
        const auto seconds = track.duration_ms ? static_cast<std::int64_t>(*track.duration_ms / 1000) : 0;
        switch (track.category) {
        case MediaCategory::podcasts: ++totals.podcast_tracks; totals.podcast_seconds += seconds; break;
        case MediaCategory::audiobooks: ++totals.audiobook_tracks; totals.audiobook_seconds += seconds; break;
        case MediaCategory::tv_shows: ++totals.tv_show_tracks; totals.tv_show_seconds += seconds; break;
        case MediaCategory::videos: ++totals.music_video_tracks; totals.music_video_seconds += seconds; break;
        case MediaCategory::movies: ++totals.video_tracks; totals.video_seconds += seconds; break;
        default: ++totals.track_count; totals.total_music_seconds += seconds; break;
        }
    }
    return totals;
}

void Window::refreshSyncPlan() {
    auto* label = findChild<QLabel*>(QStringLiteral("syncPlanText"));
    if (!label) return;
    const auto root = deviceRoot();
    if (!root || !podcasts_ || !podcasts_->opened() || !snapshot_ || !snapshot_->database) {
        label->setText(text("Kein Gerät geöffnet.", "No device open."));
        return;
    }
    // Same inputs as "Ablage anwenden…": the device tracks, the subscriptions and
    // the volume's free space. Nothing is written here.
    const auto time = read_device_time(*root, snapshot_->source_path);
    const auto tracks = read_device_podcast_tracks(*snapshot_->database, time);
    std::error_code error;
    const auto space = std::filesystem::space(*root, error);
    const auto free_bytes = error ? 0 : static_cast<std::uint64_t>(space.available);
    const auto plan = plan_podcast_sync(podcasts_->feeds(), tracks,
                                        static_cast<std::int64_t>(std::time(nullptr)), free_bytes);
    QStringList lines{QString::fromStdString(sync_plan_summary(plan, english_))};
    if (plan.empty()) lines << text("Die Ablage-Regeln ändern nichts.", "The storage rules change nothing.");
    for (const auto& line : sync_plan_lines(plan, english_)) lines << QString::fromStdString(line);
    label->setText(lines.join(QLatin1Char('\n')));
}
void Window::refreshLibrarySyncControls() {
    const auto root = deviceRoot();
    // The preview needs an opened device database, not a PC index.
    const bool usable = root && snapshot_ && snapshot_->database && !snapshot_->host_index &&
                        transfer_ && !transfer_->progress().active();
    if (library_sync_mode_) library_sync_mode_->setEnabled(usable);
    if (library_sync_button_) library_sync_button_->setEnabled(usable);
    auto* hint = findChild<QLabel*>(QStringLiteral("librarySyncHint"));
    if (!hint) return;
    if (!usable) {
        hint->setText(text("Die Bibliotheks-Vorschau braucht ein geöffnetes Gerät.",
                           "The library preview needs an open device."));
        return;
    }
    QString error;
    const auto key = device_policy_key(*root, error);
    if (key.isEmpty()) {
        hint->setText(error);
        return;
    }
    SyncPolicyStore store(sync_policy_database_path(settings_store_.directory()));
    if (!store.open(error)) {
        hint->setText(error);
        return;
    }
    const auto policy = store.get(key);
    // The combo shows the stored mode; the guard keeps the signal from writing
    // the value back while the row is being filled.
    if (library_sync_mode_) {
        const QSignalBlocker blocker(library_sync_mode_);
        const int index = policy.music == SyncMode::mirror ? 1
                          : (policy.music == SyncMode::session ? 2 : 0);
        library_sync_mode_->setCurrentIndex(index);
    }
    hint->setText(text("Gerät: %1 · Modus: %2 · Ordner: %3",
                       "Device: %1 · mode: %2 · folders: %3")
                      .arg(key, sync_mode_name(policy.music))
                      .arg(static_cast<qulonglong>(policy.folders.size())));
}

void Window::showLibrarySyncReview() {
    QString error;
    auto outcome = librarySyncPreview(&error);
    if (!outcome) {
        if (!error.isEmpty()) {
            const auto open = deviceRoot() && snapshot_ && snapshot_->database;
            if (open) QMessageBox::information(this, text("Bibliotheks-Sync", "Library sync"), error);
            else statusBar()->showMessage(error, 6000);
        }
        return;
    }
    if (!showLibrarySyncDialog(*outcome)) return;
    QString apply_error;
    if (!applyLibrarySync(plan_library_sync_actions(outcome->review), &apply_error) &&
        !apply_error.isEmpty()) {
        QMessageBox::warning(this, text("Bibliotheks-Sync", "Library sync"), apply_error);
    }
}

bool Window::applyLibrarySync(const LibrarySyncActions& actions, QString* error) {
    if (error) error->clear();
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return false;
    }
    if (actions.empty()) {
        if (error) *error = text("Der Plan ändert nichts.", "The plan changes nothing.");
        return false;
    }
    if (transfer_->progress().active() || busy_) {
        if (error) *error = text("Es läuft bereits eine Übertragung.",
                                 "A transfer is already running.");
        return false;
    }
    // 1. sync_executor.py removes first: the rows leave the database (one guarded
    // commit with a backup), the payload files follow.
    if (!actions.remove_track_ids.empty()) {
        setBusy(true);
        LibrarySyncRemovalResult result;
        try {
            const auto device = ipod::inspect_device(*root);
            const auto time = read_device_time(*root, snapshot_->source_path);
            const auto now = static_cast<std::int64_t>(std::time(nullptr));
            result = apply_library_sync_removals(device, *snapshot_->database,
                                                actions.remove_track_ids, now, time);
        } catch (const std::exception& failure) {
            setBusy(false);
            if (error) *error = QString::fromUtf8(failure.what());
            return false;
        }
        setBusy(false);
        if (!result.ok) {
            if (error) *error = result.error;
            return false;
        }
        statusBar()->showMessage(text("%1 Zeile(n) entfernt.", "%1 row(s) removed.")
                                     .arg(static_cast<qulonglong>(result.removed)), 6000);
    }
    // 2. The copy runs through the proven transfer controller: probe, stage,
    // author, one database write with backup, cancellable from the progress bar.
    if (!actions.add_files.isEmpty()) {
        // The sources carry the tags the files really have (title fallback: the
        // file name), so the device rows are complete before they are written.
        auto sources = library_sync_transfer_sources(actions);
        if (sources.empty()) {
            if (error) *error = text("Keine der Dateien ist mehr lesbar; nichts übertragen.",
                                     "None of the files is readable any more; nothing transferred.");
            return false;
        }
        // The transfer reads the database from disk, so it sees the removal above.
        transfer_database_path_ = path(snapshot_->source_path);
        try {
            transfer_->start(*root, std::move(sources));
        } catch (const std::exception& failure) {
            if (error) *error = QString::fromUtf8(failure.what());
            return false;
        }
        progress_->setRange(0, 1); progress_->setValue(0);
        progress_->show();
        transfer_poll_.start();
    } else {
        // Nothing to copy: reload so the removals become visible.
        openDatabase(path(snapshot_->source_path));
    }
    return true;
}

namespace {

// The playlist folder entries of the settings file (media_folders.py:20-32).
std::vector<MediaFolderEntry> playlist_folder_entries(const QJsonArray& stored) {
    std::vector<MediaFolderEntry> roots;
    for (const auto& entry : normalize_media_folder_entries(stored))
        if (entry.mediaTypes.contains(QStringLiteral("playlists"))) roots.push_back(entry);
    return roots;
}

// Maps the PC media paths of the discovered playlists to device track ids by
// file name: the device stores ":iPod_Control:Music:F00:Name.mp3", the playlist
// file names the PC file. A name that matches more than one device track is
// ambiguous and stays unmapped rather than guessing.
std::map<std::string, std::uint32_t> playlist_source_map(
    const ipod::DatabaseContent& database, const std::vector<std::string>& media_paths) {
    std::map<std::string, std::uint32_t> result;
    if (media_paths.empty()) return result;
    // Device file name -> track id; ambiguous names are dropped.
    std::map<std::string, std::uint32_t> by_name;
    std::set<std::string> ambiguous;
    for (const auto& track : database.tracks) {
        std::string location;
        for (const auto& object : track.metadata)
            if (object.type && *object.type == 2 && object.text) { location = *object.text; break; }
        if (location.empty()) continue;
        const auto colon = location.find_last_of(':');
        const auto name = colon == std::string::npos ? location : location.substr(colon + 1);
        if (name.empty()) continue;
        const auto value = database.field(track.chunk, "track_id");
        if (!value || !std::holds_alternative<std::uint64_t>(*value)) continue;
        const auto id = static_cast<std::uint32_t>(std::get<std::uint64_t>(*value));
        if (by_name.find(name) != by_name.end()) ambiguous.insert(name);
        by_name[name] = id;
    }
    for (const auto& path : media_paths) {
        const auto slash = path.find_last_of("\\/");
        const auto name = slash == std::string::npos ? path : path.substr(slash + 1);
        if (ambiguous.count(name)) continue;
        const auto found = by_name.find(name);
        if (found != by_name.end()) result[path] = found->second;
    }
    return result;
}

} // namespace

void Window::refreshPlaylistSyncControls() {
    const auto root = deviceRoot();
    const bool usable = root && snapshot_ && snapshot_->database && !snapshot_->host_index &&
                        transfer_ && !transfer_->progress().active();
    if (playlist_sync_scope_) playlist_sync_scope_->setEnabled(usable);
    if (playlist_sync_button_) playlist_sync_button_->setEnabled(usable);
    auto* hint = findChild<QLabel*>(QStringLiteral("playlistSyncHint"));
    if (!hint) return;
    if (!usable) {
        hint->setText(text("Die Playlist-Vorschau braucht ein geöffnetes Gerät.",
                           "The playlist preview needs an open device."));
        return;
    }
    const auto roots = playlist_folder_entries(settings_store_.mediaFolders());
    if (roots.empty()) {
        hint->setText(text("Keine Ordner mit dem Medientyp „Playlists“ konfiguriert.",
                           "No folders with the \"playlists\" media type configured."));
        return;
    }
    if (playlist_sync_restrict_)
        hint->setText(text("%1 Ordner mit Playlists konfiguriert — Auswahl: %2 Playlist(s).",
                           "%1 folder(s) with playlists configured — selection: %2 playlist(s).")
                          .arg(static_cast<qulonglong>(roots.size()))
                          .arg(static_cast<qulonglong>(playlist_sync_selection_.size())));
    else
        hint->setText(text("%1 Ordner mit Playlists konfiguriert.",
                           "%1 folder(s) with playlists configured.")
                          .arg(static_cast<qulonglong>(roots.size())));
}

bool Window::showPlaylistSyncDialog(const SyncPlaylistPlan& plan) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("playlistSyncDialog"));
    dialog.setWindowTitle(text("Playlist-Vorschau", "Playlist preview"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(12, 8, 12, 8); layout->setSpacing(6);
    auto* summary = new QLabel(text("Der Plan ändert %1 Playlist(s).",
                                    "The plan changes %1 playlist(s).")
                                   .arg(static_cast<qulonglong>(plan.count())));
    summary->setObjectName(QStringLiteral("playlistSyncSummary"));
    summary->setTextFormat(Qt::PlainText); summary->setWordWrap(true);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(summary);
    QStringList lines;
    if (!plan.toAdd.empty()) {
        lines << text("Hinzufügen:", "Add:");
        for (const auto& row : plan.toAdd)
            lines << QStringLiteral("  + %1 (%2)")
                         .arg(QString::fromStdString(row.title))
                         .arg(static_cast<qulonglong>(row.items.size()));
    }
    if (!plan.toEdit.empty()) {
        lines << text("Bearbeiten:", "Edit:");
        for (const auto& row : plan.toEdit)
            lines << QStringLiteral("  ~ %1 (%2)")
                         .arg(QString::fromStdString(row.title))
                         .arg(static_cast<qulonglong>(row.items.size()));
    }
    if (!plan.toRemove.empty()) {
        lines << text("Entfernen:", "Remove:");
        for (const auto& row : plan.toRemove)
            lines << QStringLiteral("  - %1").arg(QString::fromStdString(row.title));
    }
    auto* rows = new QPlainTextEdit(lines.join(QLatin1Char('\n')));
    rows->setObjectName(QStringLiteral("playlistSyncRows"));
    rows->setReadOnly(true); rows->setMinimumSize(520, 240);
    layout->addWidget(rows, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* apply = new QPushButton(text("Jetzt anwenden", "Apply now"));
    apply->setObjectName(QStringLiteral("playlistSyncApply"));
    buttons->addButton(apply, QDialogButtonBox::AcceptRole);
    bool confirmed = false;
    connect(apply, &QPushButton::clicked, &dialog, [&dialog, &confirmed]() {
        confirmed = true;
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
    return confirmed;
}

void Window::applyPlaylistSyncScope(SyncPlaylistPlannerInput* input) const {
    if (!input || !playlist_sync_restrict_) return;
    input->restrictToSelection = true;
    input->selectedPlaylistSourceKeys = playlist_sync_selection_;
}

bool Window::showPlaylistSelectionDialog(const SyncPlaylistDiscovery& discovery) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("playlistSyncSelectDialog"));
    dialog.setWindowTitle(text("Playlists auswählen", "Choose playlists"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(12, 8, 12, 8); layout->setSpacing(6);
    auto* summary = new QLabel(text("Nur die angehakten Playlist-Dateien werden geplant. "
                                    "Ein bereits auf dem Gerät liegender Eintrag bleibt "
                                    "unangetastet, solange seine Datei gefunden wird.",
                                    "Only the checked playlist files are planned. A row "
                                    "already on the device stays untouched as long as its "
                                    "file is still found."));
    summary->setObjectName(QStringLiteral("playlistSyncSelectSummary"));
    summary->setTextFormat(Qt::PlainText); summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* list = new QListWidget;
    list->setObjectName(QStringLiteral("playlistSyncSelectList"));
    list->setMinimumSize(540, 300);
    // Without a remembered answer everything starts checked, like the reference
    // selective browser, which begins with the whole tree selected.
    const bool remembered = playlist_sync_restrict_;
    for (const auto& playlist : discovery.playlists) {
        const auto key = QString::fromStdString(playlist.source_path);
        // The path is a stable key: absolute, lower-cased, backslash-separated.
        // The last two components still name the file and its folder.
        const auto parts = key.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
        const auto tail = parts.size() >= 2
                              ? parts.mid(parts.size() - 2).join(QLatin1Char('\\'))
                              : key;
        auto* item = new QListWidgetItem(QStringLiteral("%1  —  %2")
                                             .arg(QString::fromStdString(playlist.title), tail));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setData(Qt::UserRole, key);
        item->setToolTip(key);
        item->setCheckState(!remembered || playlist_sync_selection_.count(playlist.source_path)
                                ? Qt::Checked
                                : Qt::Unchecked);
        list->addItem(item);
    }
    layout->addWidget(list, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* all = new QPushButton(text("Alle", "All"));
    all->setObjectName(QStringLiteral("playlistSyncSelectAll"));
    buttons->addButton(all, QDialogButtonBox::ResetRole);
    auto* none = new QPushButton(text("Keine", "None"));
    none->setObjectName(QStringLiteral("playlistSyncSelectNone"));
    buttons->addButton(none, QDialogButtonBox::ResetRole);
    auto* accept = new QPushButton(text("Übernehmen", "Use selection"));
    accept->setObjectName(QStringLiteral("playlistSyncSelectAccept"));
    buttons->addButton(accept, QDialogButtonBox::AcceptRole);
    const auto set_all = [list](Qt::CheckState state) {
        for (int row = 0; row < list->count(); ++row) list->item(row)->setCheckState(state);
    };
    connect(all, &QPushButton::clicked, list, [set_all]() { set_all(Qt::Checked); });
    connect(none, &QPushButton::clicked, list, [set_all]() { set_all(Qt::Unchecked); });
    connect(accept, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return false;
    playlist_sync_selection_.clear();
    for (int row = 0; row < list->count(); ++row) {
        const auto* item = list->item(row);
        if (item->checkState() == Qt::Checked)
            playlist_sync_selection_.insert(item->data(Qt::UserRole).toString().toStdString());
    }
    playlist_sync_restrict_ = true;
    return true;
}

SyncPlaylistDiscovery Window::scanPlaylists(const std::vector<MediaFolderEntry>& roots) {
    // planning_stages.py:159-205 reports the playlist scan in two steps; a large
    // library needs a cancel button instead of a frozen window.
    SyncPlaylistDiscovery discovery;
    if (playlist_scan_active_) return discovery;
    playlist_scan_active_ = true;
    std::stop_source stop;
    QProgressDialog dialog(text("Playlists werden gelesen…", "Reading playlist files…"),
                           text("Abbrechen", "Cancel"), 0, 100, this);
    dialog.setObjectName(QStringLiteral("playlistSyncProgress"));
    dialog.setWindowTitle(text("Playlist-Sync", "Playlist sync"));
    dialog.setWindowModality(Qt::WindowModal);
    dialog.setMinimumDuration(400);
    dialog.setAutoClose(false);
    dialog.setAutoReset(false);
    connect(&dialog, &QProgressDialog::canceled, &dialog, [&stop]() { stop.request_stop(); });
    discovery = discover_sync_playlist_files(
        roots, true, stop.get_token(),
        [&dialog](std::string_view, std::size_t done, std::size_t total) {
            if (dialog.wasCanceled()) return;
            dialog.setMaximum(total == 0 ? 1 : static_cast<int>(total));
            dialog.setValue(static_cast<int>(done));
            // The dialog draws and the cancel button reacts only if the loop
            // gives the event system a turn.
            QCoreApplication::processEvents();
        });
    playlist_scan_active_ = false;
    return discovery;
}

void Window::showPlaylistSyncReview() {
    if (playlist_scan_active_) return;
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        statusBar()->showMessage(text("Kein Gerät geöffnet.", "No device open."), 6000);
        return;
    }
    const auto roots = playlist_folder_entries(settings_store_.mediaFolders());
    if (roots.empty()) {
        QMessageBox::information(this, text("Playlist-Sync", "Playlist sync"),
                                 text("Keine Ordner mit dem Medientyp „Playlists“ konfiguriert.",
                                      "No folders with the \"playlists\" media type configured."));
        return;
    }
    const auto discovery = scanPlaylists(roots);
    if (discovery.incomplete)
        statusBar()->showMessage(
            text("Der Ordner-Scan wurde abgebrochen; die Vorschau zeigt nur den gelesenen Teil.",
                 "The folder scan was cancelled; the preview only shows what was read."),
            8000);
    if (discovery.playlists.empty()) {
        QMessageBox::information(this, text("Playlist-Sync", "Playlist sync"),
                                 text("Keine Playlist-Dateien gefunden.",
                                      "No playlist files found."));
        return;
    }
    // The scope decides whether every discovered playlist is planned or only
    // the checked ones (sync_session.py:354-365 builds the same restriction from
    // the selective-sync selection). A cancelled checklist plans nothing.
    const bool selection_only = playlist_sync_scope_ && playlist_sync_scope_->currentIndex() == 1;
    if (selection_only) {
        if (!showPlaylistSelectionDialog(discovery)) return;
        if (playlist_sync_selection_.empty()) {
            QMessageBox::information(this, text("Playlist-Sync", "Playlist sync"),
                                     text("Keine Playlist ausgewählt.",
                                          "No playlist selected."));
            return;
        }
    } else {
        playlist_sync_restrict_ = false;
        playlist_sync_selection_.clear();
    }
    const auto existing = read_device_playlists(*snapshot_->database);
    SyncPlaylistPlannerInput input;
    input.discovery = &discovery;
    input.existingPlaylists = existing;
    input.sourcePathToDbTrackId = playlist_source_map(*snapshot_->database, discovery.media_paths);
    for (const auto& path : discovery.media_paths) input.validSourcePaths.insert(path);
    applyPlaylistSyncScope(&input);
    const auto plan = build_sync_playlist_plan(input);
    if (plan.empty()) {
        QMessageBox::information(this, text("Playlist-Sync", "Playlist sync"),
                                 text("Alle Playlists sind aktuell; nichts zu tun.",
                                      "All playlists are up to date; nothing to do."));
        return;
    }
    if (!showPlaylistSyncDialog(plan)) return;
    QString apply_error;
    if (!applyPlaylistSync(&apply_error) && !apply_error.isEmpty())
        QMessageBox::warning(this, text("Playlist-Sync", "Playlist sync"), apply_error);
}

bool Window::applyPlaylistSync(QString* error) {
    if (error) error->clear();
    if (playlist_scan_active_) {
        if (error) *error = text("Der Ordner-Scan läuft noch.", "The folder scan is still running.");
        return false;
    }
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return false;
    }
    if (transfer_->progress().active() || busy_) {
        if (error) *error = text("Es läuft bereits eine Übertragung.",
                                 "A transfer is already running.");
        return false;
    }
    // Re-discover and re-plan: the device may have changed since the preview.
    const auto roots = playlist_folder_entries(settings_store_.mediaFolders());
    if (roots.empty()) {
        if (error) *error = text("Keine Ordner mit dem Medientyp „Playlists“ konfiguriert.",
                                 "No folders with the \"playlists\" media type configured.");
        return false;
    }
    const auto discovery = scanPlaylists(roots);
    const auto existing = read_device_playlists(*snapshot_->database);
    SyncPlaylistPlannerInput input;
    input.discovery = &discovery;
    input.existingPlaylists = existing;
    input.sourcePathToDbTrackId = playlist_source_map(*snapshot_->database, discovery.media_paths);
    for (const auto& path : discovery.media_paths) input.validSourcePaths.insert(path);
    applyPlaylistSyncScope(&input);
    const auto plan = build_sync_playlist_plan(input);
    if (plan.empty()) {
        if (error) *error = text("Der Plan ändert nichts.", "The plan changes nothing.");
        return false;
    }
    // Build the database draft.
    SyncPlaylistCommitInput commit_input;
    commit_input.database = snapshot_->database.get();
    commit_input.plan = &plan;
    commit_input.databaseId = static_cast<std::uint32_t>(snapshot_->database->index.database_id);
    commit_input.timestampUnix = static_cast<std::int64_t>(std::time(nullptr));
    commit_input.deviceTime = read_device_time(*root, snapshot_->source_path);
    for (const auto& dataset : snapshot_->database->index.datasets)
        if (dataset.type == 3) { commit_input.mirrorIntoDataset3 = true; break; }
    const auto draft = build_sync_playlist_commit(commit_input);
    if (!draft) {
        if (error) *error = text("Der Datenbank-Entwurf konnte nicht gebaut werden.",
                                 "The database draft could not be built.");
        return false;
    }
    // Commit the database draft; no payload files travel with a playlist-only
    // change, so the removal path applies with an empty device list.
    setBusy(true);
    try {
        const auto device = ipod::inspect_device(*root);
        ipod::RemovalCommitRequest request;
        request.database = draft->database;
        (void)ipod::commit_removal(device, request);
    } catch (const std::exception& failure) {
        setBusy(false);
        if (error) *error = QString::fromUtf8(failure.what());
        return false;
    }
    setBusy(false);
    statusBar()->showMessage(text("%1 hinzugefügt, %2 bearbeitet, %3 entfernt.",
                                 "%1 added, %2 edited, %3 removed.")
                                .arg(static_cast<qulonglong>(draft->added.size()))
                                .arg(static_cast<qulonglong>(draft->edited.size()))
                                .arg(static_cast<qulonglong>(draft->removed.size())), 6000);
    openDatabase(path(snapshot_->source_path));
    return true;
}

void Window::showTagNormalization() {
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        statusBar()->showMessage(text("Kein Gerät geöffnet.", "No device open."), 6000);
        return;
    }
    // The profile of the open device: family and generation come from SysInfo,
    // SQLite from the iTunes Library.itlp directory, shuffle from the family.
    const auto device = ipod::inspect_device(*root);
    const auto family = device.model ? device.model->family : std::string{};
    const auto generation = device.model ? device.model->generation : std::string{};
    std::error_code directory_error;
    const bool uses_sqlite = std::filesystem::is_directory(
        *root / "iPod_Control" / "iTunes" / "iTunes Library.itlp", directory_error) && !directory_error;
    const bool is_shuffle = family.find("shuffle") != std::string::npos;
    const auto profile = ipod_tag_profile(family, generation, uses_sqlite, is_shuffle);
    const auto scanned = read_tag_scan_tracks(*snapshot_->database);
    const auto suggestion = suggest_ipod_library_tag_fixes(scanned, profile);
    // The sidebar row shows the counts the reference would show.
    sidebar_->setTagFixesAvailable(!scanned.empty());
    sidebar_->setTagFixCount(static_cast<int>(suggestion.changed_field_count()),
                             static_cast<int>(suggestion.changed_track_count()));
    if (suggestion.changes_by_index.empty()) {
        QMessageBox::information(this, text("Tags normalisieren", "Normalize tags"),
                                 text("Keine iPod-spezifischen Tag-Korrekturen gefunden.",
                                      "No iPod-specific tag fixes were found."));
        return;
    }
    if (!showTagNormalizationDialog(suggestion)) return;
    // Apply the accepted changes as one database draft.
    const auto applied = apply_ipod_tag_fixes(*snapshot_->database, scanned, suggestion);
    if (!applied.draft.content_changed) {
        statusBar()->showMessage(text("Der Plan ändert nichts.", "The plan changes nothing."), 6000);
        return;
    }
    setBusy(true);
    try {
        const auto info = ipod::inspect_device(*root);
        ipod::RemovalCommitRequest request;
        request.database = applied.draft.bytes;
        (void)ipod::commit_removal(info, request);
    } catch (const std::exception& failure) {
        setBusy(false);
        QMessageBox::warning(this, text("Tags normalisieren", "Normalize tags"),
                             QString::fromUtf8(failure.what()));
        return;
    }
    setBusy(false);
    statusBar()->showMessage(text("%1 Feld(er) in %2 Titel(n) normalisiert.",
                                 "%1 field(s) in %2 track(s) normalized.")
                                .arg(static_cast<qulonglong>(suggestion.changed_field_count()))
                                .arg(static_cast<qulonglong>(suggestion.changed_track_count())), 6000);
    openDatabase(path(snapshot_->source_path));
}

bool Window::showTagNormalizationDialog(const TagFixSuggestion& suggestion) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("tagNormalizeDialog"));
    dialog.setWindowTitle(text("Tags normalisieren", "Normalize iPod Tags"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(12, 8, 12, 8); layout->setSpacing(6);
    auto* summary = new QLabel(text("Profil: %1 — %2 Änderung(en) an %3 Titel(n).",
                                    "Profile: %1 — %2 edit(s) across %3 track(s).")
                                   .arg(QString::fromStdString(suggestion.profile.label))
                                   .arg(static_cast<qulonglong>(suggestion.changed_field_count()))
                                   .arg(static_cast<qulonglong>(suggestion.changed_track_count())));
    summary->setObjectName(QStringLiteral("tagNormalizeSummary"));
    summary->setTextFormat(Qt::PlainText); summary->setWordWrap(true);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(summary);
    // Every edit with track position, field key and the new value.
    QStringList lines;
    for (const auto& [index, changes] : suggestion.changes_by_index) {
        for (const auto& [field, value] : changes.text) {
            const auto key = tag_field_key(field);
            lines << QStringLiteral("#%1 %2 = %3")
                         .arg(static_cast<qulonglong>(index + 1))
                         .arg(QString::fromUtf8(key.data(), static_cast<int>(key.size())))
                         .arg(QString::fromStdString(value));
        }
        if (changes.compilation_flag.has_value())
            lines << QStringLiteral("#%1 compilation_flag = 1").arg(static_cast<qulonglong>(index + 1));
    }
    auto* rows = new QPlainTextEdit(lines.join(QLatin1Char('\n')));
    rows->setObjectName(QStringLiteral("tagNormalizeRows"));
    rows->setReadOnly(true); rows->setMinimumSize(520, 280);
    layout->addWidget(rows, 1);
    if (!suggestion.warnings.empty()) {
        QStringList warnings;
        for (const auto& warning : suggestion.warnings) warnings << QString::fromStdString(warning);
        auto* warning_label = new QLabel(warnings.join(QStringLiteral(" · ")));
        warning_label->setObjectName(QStringLiteral("tagNormalizeWarnings"));
        warning_label->setTextFormat(Qt::PlainText); warning_label->setWordWrap(true);
        warning_label->setEnabled(false);
        layout->addWidget(warning_label);
    }
    auto* note = new QLabel(text("Die Änderungen werden als eine Datenbank-Schreibung übernommen "
                                 "(Sicherung inklusive).",
                                 "The edits are written as one database commit (backup included)."));
    note->setObjectName(QStringLiteral("tagNormalizeNote"));
    note->setTextFormat(Qt::PlainText); note->setWordWrap(true); note->setEnabled(false);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* apply = new QPushButton(text("Jetzt anwenden", "Apply now"));
    apply->setObjectName(QStringLiteral("tagNormalizeApply"));
    buttons->addButton(apply, QDialogButtonBox::AcceptRole);
    bool confirmed = false;
    connect(apply, &QPushButton::clicked, &dialog, [&dialog, &confirmed]() {
        confirmed = true;
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
    return confirmed;
}

std::optional<LibrarySyncOutcome> Window::librarySyncPreview(QString* error) {
    if (error) error->clear();
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return std::nullopt;
    }
    QString key_error;
    const auto key = device_policy_key(*root, key_error);
    if (key.isEmpty()) {
        if (error) *error = key_error;
        return std::nullopt;
    }
    SyncPolicyStore store(sync_policy_database_path(settings_store_.directory()));
    if (!store.open(key_error)) {
        if (error) *error = key_error;
        return std::nullopt;
    }
    auto policy = store.get(key);
    // The reference falls back to the scanned folders of the settings file.
    if (policy.folders.empty())
        policy.folders = normalize_media_folder_entries(settings_store_.mediaFolders());
    if (library_sync_mode_) {
        policy.music = library_sync_mode_->currentIndex() == 1
                           ? SyncMode::mirror
                           : (library_sync_mode_->currentIndex() == 2 ? SyncMode::session
                                                                     : SyncMode::manual);
    }
    // "session" starts with the first preview of this run; the baseline is kept
    // for the rest of it (sync_policy.py:109-134).
    if (policy.music == SyncMode::session &&
        !library_session_.observe(policy.folders, true, key_error)) {
        if (error) *error = key_error;
        return std::nullopt;
    }
    LibrarySyncRequest request;
    request.policy = policy;
    request.deviceKey = key;
    request.devicePath = QString::fromStdString(root->string());
    try {
        auto outcome = build_library_sync(request, *snapshot_->database, library_session_);
        if (!outcome.ok()) {
            if (error) *error = outcome.error;
            return std::nullopt;
        }
        return outcome;
    } catch (const std::exception& failure) {
        if (error) *error = QString::fromUtf8(failure.what());
        return std::nullopt;
    }
}

bool Window::showLibrarySyncDialog(const LibrarySyncOutcome& outcome) {
    // The rows and the confirmation copy are the reference's (syncSummary.py,
    // syncConfirmation.py); accepting the dialog runs Window::applyLibrarySync.
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("librarySyncDialog"));
    dialog.setWindowTitle(text("Sync-Vorschau", "Sync preview"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(12, 8, 12, 8); layout->setSpacing(6);
    auto* summary = new QLabel(review_summary(outcome.review, english_));
    summary->setObjectName(QStringLiteral("librarySyncSummary"));
    summary->setTextFormat(Qt::PlainText); summary->setWordWrap(true);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(summary);
    const auto lines = review_lines(outcome.review, english_);
    auto* rows = new QPlainTextEdit(QStringList(lines.begin(), lines.end()).join(QLatin1Char('\n')));
    rows->setObjectName(QStringLiteral("librarySyncRows"));
    rows->setReadOnly(true); rows->setMinimumSize(520, 240);
    layout->addWidget(rows, 1);
    const auto destructive = review_destructive_actions(outcome.review, english_);
    if (!destructive.isEmpty()) {
        auto* warning = new QLabel(text("Bestehende Inhalte betroffen:", "Existing content affected:") +
                                   QLatin1Char(' ') + destructive.join(QStringLiteral(" · ")));
        warning->setObjectName(QStringLiteral("librarySyncDestructive"));
        warning->setTextFormat(Qt::PlainText); warning->setWordWrap(true);
        layout->addWidget(warning);
    }
    if (!outcome.unreadable.isEmpty()) {
        auto* unreadable = new QLabel(text("%1 Dateien ohne lesbare Tags wurden übersprungen.",
                                           "%1 files without readable tags were skipped.")
                                          .arg(static_cast<qulonglong>(outcome.unreadable.size())));
        unreadable->setObjectName(QStringLiteral("librarySyncUnreadable"));
        unreadable->setTextFormat(Qt::PlainText); unreadable->setWordWrap(true);
        unreadable->setEnabled(false);
        layout->addWidget(unreadable);
    }
    auto* note = new QLabel(text("„Jetzt übertragen“ entfernt zuerst die aufgeführten Zeilen "
                                 "(die Datenbank wird dabei gesichert) und überträgt danach die "
                                 "neuen Dateien.",
                                 "\"Transfer now\" removes the listed rows first (the database is "
                                 "backed up on the way) and then copies the new files."));
    note->setObjectName(QStringLiteral("librarySyncApplyNote"));
    note->setTextFormat(Qt::PlainText); note->setWordWrap(true); note->setEnabled(false);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* apply = new QPushButton(text("Jetzt übertragen", "Transfer now"));
    apply->setObjectName(QStringLiteral("librarySyncApply"));
    // syncConfirmation.py:54-58 — a plan that touches existing content needs an
    // explicit consent before the action becomes available.
    const auto actions = plan_library_sync_actions(outcome.review);
    apply->setEnabled(!actions.empty() && destructive.isEmpty());
    if (!destructive.isEmpty()) {
        auto* consent = new QCheckBox(text("Ich bestätige die oben aufgeführten Änderungen und "
                                           "Löschungen.",
                                           "I confirm the changes and deletions listed above."));
        consent->setObjectName(QStringLiteral("librarySyncConsent"));
        connect(consent, &QCheckBox::toggled, apply, &QPushButton::setEnabled);
        layout->addWidget(consent);
    }
    apply->setToolTip(text("Entfernen läuft über den geschützten Datenbank-Schreibweg, danach "
                           "werden die neuen Dateien übertragen.",
                           "Removals go through the guarded database writer, then the new files "
                           "are transferred."));
    buttons->addButton(apply, QDialogButtonBox::ActionRole);
    connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    return dialog.exec() == QDialog::Accepted;
}


void Window::refreshPhotoPage() {
    // Reference: gui/widgets/photoBrowser.py — the albums pane lists the device
    // albums, the grid shows every photo of the open device.
    auto* albums = findChild<QListWidget*>(QStringLiteral("photoAlbums"));
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    if (!albums || !grid) return;
    albums->clear();
    grid->clear();
    albums->addItem(text("Alle Fotos", "All Photos"));
    const auto root = deviceRoot();
    if (!root) {
        if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAdd")))
            button->setEnabled(false);
        resetPhotoSelection();
        return;
    }
    const auto photos = ipod::read_photo_database(*root);
    // Importing needs a readable database that names its formats
    // (see Window::addPhotos).
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAdd")))
        button->setEnabled(photos.present && photos.valid && !photos.model.format_sizes.empty());
    for (const auto& album : photos.albums) {
        if (album.album_type == 1) continue; // the master album is "All Photos"
        albums->addItem(QString::fromStdString(album.name));
    }
    for (const auto& photo : photos.photos) {
        auto* item = new QListWidgetItem(QString::number(photo.image_id));
        item->setData(Qt::UserRole, static_cast<qulonglong>(photo.image_id));
        item->setToolTip(text("Foto %1", "Photo %1").arg(photo.image_id));
        const auto format_id = photo_tile_format(photo);
        if (format_id != 0) {
            const auto pixmap = photo_tile(*root, photo, format_id);
            if (!pixmap.isNull()) item->setIcon(QIcon(pixmap));
        }
        grid->addItem(item);
    }
    resetPhotoSelection();
}

void Window::resetPhotoSelection() {
    if (auto* title = findChild<QLabel*>(QStringLiteral("photoViewerTitle")))
        title->setText(text("Kein Foto ausgewählt", "No photo selected"));
    if (auto* preview = findChild<QLabel*>(QStringLiteral("photoViewerPreview")))
        preview->clear();
    if (auto* summary = findChild<QLabel*>(QStringLiteral("photoViewerSummary")))
        summary->setText(text("Wähle ein Foto, um Vorschau und Albumdetails zu sehen.",
                              "Select a photo to inspect its preview and album details."));
    // _update_action_states (photoBrowser.py:1528-1535): without a photo every
    // viewer action is disabled.
    for (const char* name : {"photoExport", "photoAddToAlbum", "photoRemoveFromAlbum", "photoDelete"})
        if (auto* button = findChild<QPushButton*>(QString::fromLatin1(name))) button->setEnabled(false);
}

void Window::updatePhotoSelection() {
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root || !grid->currentItem()) {
        resetPhotoSelection();
        return;
    }
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto photos = ipod::read_photo_database(*root);
    const auto photo = std::find_if(photos.photos.begin(), photos.photos.end(),
                                    [image_id](const ipod::PhotoEntry& entry) { return entry.image_id == image_id; });
    if (photo == photos.photos.end()) {
        resetPhotoSelection();
        return;
    }
    if (auto* title = findChild<QLabel*>(QStringLiteral("photoViewerTitle")))
        title->setText(text("Foto %1", "Photo %1").arg(image_id));
    if (auto* preview = findChild<QLabel*>(QStringLiteral("photoViewerPreview"))) {
        const auto format_id = photo_tile_format(*photo);
        const auto pixmap = format_id == 0 ? QPixmap{} : photo_tile(*root, *photo, format_id);
        if (pixmap.isNull()) preview->clear();
        else preview->setPixmap(pixmap.scaled(preview->width() > 0 ? preview->width() : 240, 240,
                                             Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    if (auto* summary = findChild<QLabel*>(QStringLiteral("photoViewerSummary")))
        summary->setText(text("%1 Byte · %2 Thumbnail-Formate", "%1 bytes · %2 thumbnail formats")
                             .arg(photo->original_size)
                             .arg(photo->thumbs.size()));
    // The reference enables these actions with a selection
    // (photoBrowser.py:1528-1535).
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoExport")))
        button->setEnabled(true);
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoDelete")))
        button->setEnabled(true);
    // _update_action_states: adding needs a photo, removing a photo *and* an album.
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAddToAlbum")))
        button->setEnabled(true);
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoRemoveFromAlbum"))) {
        auto* albums = findChild<QListWidget*>(QStringLiteral("photoAlbums"));
        const auto album = albums && albums->currentItem() ? albums->currentItem()->text() : QString{};
        button->setEnabled(!album.isEmpty() && album != text("Alle Fotos", "All Photos"));
    }
}

void Window::exportPhoto() {
    // photoBrowser.py:1787-1810: save dialog with the reference filters, then the
    // picture is written; nothing on the device changes.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root || !grid->currentItem()) return;
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto photos = ipod::read_photo_database(*root);
    const auto photo = std::find_if(photos.photos.begin(), photos.photos.end(),
                                    [image_id](const ipod::PhotoEntry& entry) { return entry.image_id == image_id; });
    if (photo == photos.photos.end()) return;
    // _default_export_filename: the picture's own name, else photo_<id>.jpg.
    QString stem;
    if (!photo->full_res_path.empty())
        stem = QFileInfo(QString::fromStdString(photo->full_res_path)).completeBaseName();
    if (stem.isEmpty()) stem = QStringLiteral("photo_%1").arg(image_id, 5, 10, QLatin1Char('0'));
    const auto target = QFileDialog::getSaveFileName(
        this, text("Foto exportieren", "Export Photo"), QDir::homePath() + "/" + stem + ".jpg",
        text("JPEG-Bild (*.jpg);;PNG-Bild (*.png);;Alle Dateien (*)",
             "JPEG Image (*.jpg);;PNG Image (*.png);;All Files (*)"));
    if (target.isEmpty()) return;
    const auto image = photo_export_image(*root, *photo);
    if (image.isNull() || !image.save(target)) {
        QMessageBox::warning(this, text("Foto exportieren", "Export Photo"),
                             text("Das Foto konnte nicht geschrieben werden.",
                                  "The photo could not be written."));
        return;
    }
    statusBar()->showMessage(text("Foto exportiert: ", "Photo exported: ") + target, 8000);
}

void Window::changePhotoModel(const QString& title,
                              const std::function<bool(ipod::PhotoDatabaseModel&)>& edit) {
    const auto root = deviceRoot();
    if (!root) return;
    auto model = ipod::read_photo_model(*root);
    if (!model) {
        QMessageBox::warning(this, title, text("Die Photo Database konnte nicht gelesen werden.",
                                              "The Photo Database could not be read."));
        return;
    }
    if (!edit(*model)) return; // the reference keeps the dialog open and changes nothing
    try {
        const auto result = ipod::commit_photo_model(*root, *model);
        statusBar()->showMessage(
            text("%1 gespeichert: %2 Bytes, Sicherung angelegt.", "%1 saved: %2 bytes, backup written.")
                .arg(title)
                .arg(static_cast<qulonglong>(result.bytes)),
            8000);
        refreshPhotoPage();
    } catch (const std::exception& error) {
        QMessageBox::warning(this, title,
                             text("Die Photo Database konnte nicht geschrieben werden: ",
                                  "The Photo Database could not be written: ") +
                                 QString::fromUtf8(error.what()));
    }
}

void Window::createPhotoAlbum() {
    // photoBrowser.py:1836-1839.
    bool accepted = false;
    const auto name = QInputDialog::getText(this, text("Neues Album", "New Album"),
                                            text("Albumname:", "Album name:"), QLineEdit::Normal,
                                            QString{}, &accepted);
    if (!accepted || name.trimmed().isEmpty()) return;
    const auto album = name.trimmed().toStdString();
    changePhotoModel(text("Neues Album", "New Album"),
                     [album](ipod::PhotoDatabaseModel& model) { return ipod::create_photo_album(model, album); });
}

void Window::addPhotoToAlbum() {
    // photoBrowser.py:1841-1858.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root || !grid->currentItem()) return;
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto model = ipod::read_photo_model(*root);
    if (!model) return;
    const auto targets = ipod::available_album_targets(*model, image_id);
    if (targets.empty()) {
        QMessageBox::information(
            this, text("Keine Alben verfügbar", "No Available Albums"),
            text("Lege zuerst ein weiteres Album an, oder wähle ein Foto, das nicht schon in allen Alben ist.",
                 "Create another album first, or choose a photo that is not already in every album."));
        return;
    }
    QStringList names;
    for (const auto& target : targets) names << QString::fromStdString(target);
    bool accepted = false;
    const auto album = QInputDialog::getItem(this, text("Foto zu Album hinzufügen", "Add Photo to Album"),
                                             text("Album:", "Album:"), names, 0, false, &accepted);
    if (!accepted || album.isEmpty()) return;
    const auto chosen = album.toStdString();
    changePhotoModel(text("Foto zu Album hinzufügen", "Add Photo to Album"),
                     [image_id, chosen](ipod::PhotoDatabaseModel& model) {
                         return ipod::add_photo_to_album(model, image_id, chosen);
                     });
}

void Window::removePhotoFromAlbum() {
    // photoBrowser.py:1883-1892: only the membership goes, the picture stays.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    auto* albums = findChild<QListWidget*>(QStringLiteral("photoAlbums"));
    if (!grid || !albums || !grid->currentItem() || !albums->currentItem()) return;
    const auto album = albums->currentItem()->text();
    if (album.isEmpty() || album == text("Alle Fotos", "All Photos")) return;
    if (QMessageBox::question(this, text("Albumzuordnung entfernen", "Remove album membership"),
                              text("Dieses Foto aus dem iPod-Album ‚%1‘ entfernen? Die Fotodatei bleibt erhalten.",
                                   "Remove this photo from the iPod album '%1'? The photo file stays on the device.")
                                  .arg(album)) != QMessageBox::Yes)
        return;
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto name = album.toStdString();
    changePhotoModel(text("Albumzuordnung entfernen", "Remove album membership"),
                     [image_id, name](ipod::PhotoDatabaseModel& model) {
                         return ipod::remove_photo_from_album(model, image_id, name);
                     });
}

void Window::addPhotos() {
    // "Fotos hinzufügen" (translations.json). The reference imports photos
    // through its PC-photo sync; the port imports the chosen files directly with
    // the same building blocks: full-resolution JPEG, one frame per device
    // format and the guarded database commit.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root) return;
    auto model = ipod::read_photo_model(*root);
    if (!model) {
        QMessageBox::warning(this, text("Keine Fotodatenbank", "No Photo Database"),
                             text("Die Fotodatenbank des iPods wurde noch nicht geladen.",
                                  "The iPod photo database is not loaded yet."));
        return;
    }
    if (model->format_sizes.empty()) {
        QMessageBox::warning(this, text("Fotos hinzufügen", "Add photos"),
                             text("Die Fotodatenbank nennt keine Thumbnail-Formate; der Import würde raten.",
                                  "The photo database lists no thumbnail formats; the import would guess."));
        return;
    }
    const auto files = QFileDialog::getOpenFileNames(
        this, text("Fotos hinzufügen", "Add photos"), QDir::homePath(),
        text("Bilder (*.jpg *.jpeg *.png *.bmp *.gif *.tif *.tiff);;Alle Dateien (*)",
             "Images (*.jpg *.jpeg *.png *.bmp *.gif *.tif *.tiff);;All files (*)"));
    if (files.isEmpty()) return;
    // photos.py:1202: the next free id is one above the highest stored one.
    std::uint32_t next = 100;
    for (const auto& photo : model->photos) next = std::max(next, photo.image_id + 1);
    int imported = 0;
    QStringList failures;
    for (const auto& file : files) {
        const auto outcome = import_photo_to_device(*root, file, *model, next,
                                                    QFileInfo(file).completeBaseName());
        if (!outcome.ok) {
            failures << QFileInfo(file).fileName() + QStringLiteral(": ") +
                            QString::fromStdString(outcome.error);
            continue;
        }
        auto record = outcome.record;
        if (!ipod::add_photo(*model, std::move(record))) {
            failures << QFileInfo(file).fileName() +
                            text(": die Bild-ID ist bereits vergeben.",
                                 ": the image id is already taken.");
            continue;
        }
        ++next;
        ++imported;
    }
    if (imported == 0) {
        QMessageBox::warning(this, text("Fotos nicht gespeichert", "Photo Save Failed"),
                             text("Fotoänderungen konnten nicht auf dem iPod gespeichert werden:\n",
                                  "Could not save photo changes to the iPod:\n") +
                                 failures.join(QLatin1Char('\n')));
        return;
    }
    model->next_image_id = next;
    try {
        ipod::commit_photo_model(*root, *model);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Fotos nicht gespeichert", "Photo Save Failed"),
                             text("Fotoänderungen konnten nicht auf dem iPod gespeichert werden:\n",
                                  "Could not save photo changes to the iPod:\n") +
                                 QString::fromUtf8(error.what()));
        return;
    }
    refreshPhotoPage();
    QString message = text("%1 Fotos hinzugefügt.", "%1 photos added.").arg(imported);
    if (!failures.isEmpty())
        message += QLatin1Char(' ') + text("Nicht übernommen: ", "Skipped: ") +
                   failures.join(QStringLiteral("; "));
    statusBar()->showMessage(message, 12000);
}


void Window::deletePhoto() {
    // photoBrowser.py:1894-1905 asks first, then :287-303 removes the record and
    // its memberships, unlinks the full-resolution copy and commits the
    // database. Thumbnail shards keep their bytes, exactly like the reference.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root || !grid->currentItem()) return;
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto model = ipod::read_photo_model(*root);
    if (!model) return;
    const auto photo = std::find_if(model->photos.begin(), model->photos.end(),
                                    [image_id](const ipod::PhotoRecord& entry) {
                                        return entry.image_id == image_id;
                                    });
    if (photo == model->photos.end()) return;
    // _device_photo_title: the stored display name, else the photo number.
    const auto title = photo->display_name.empty()
                           ? text("Foto %1", "Photo %1").arg(image_id)
                           : QString::fromStdString(photo->display_name);
    if (QMessageBox::question(this, text("Foto löschen", "Delete Photo"),
                              text("„%1“ jetzt vom iPod löschen?", "Delete '%1' from the iPod now?").arg(title),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    // Only a record that names its own full-resolution file has a payload to
    // delete; the derived name is never invented for a removal.
    const auto relative = photo->full_res_path;
    changePhotoModel(text("Foto löschen", "Delete Photo"),
                     [image_id, root = *root, relative](ipod::PhotoDatabaseModel& editable) {
                         if (!ipod::remove_photo(editable, image_id)) return false;
                         if (!relative.empty()) {
                             // _unlink_device_path(..., missing_ok=True): a file that
                             // is already gone is not an error.
                             std::error_code error;
                             std::filesystem::remove(root / "Photos" / fs_path(QString::fromStdString(relative)),
                                                     error);
                         }
                         return true;
                     });
}

void Window::protectITunes() {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    const auto describe = [this](const ipod::ITunesPrefs& prefs) {
        if (!prefs.valid) return text("Keine iTunesPrefs-Datei vorhanden.", "No iTunesPrefs file present.");
        return QString(text("Sync: %1\nAuto-Start: %2", "Sync: %1\nAuto-open: %2"))
            .arg(prefs.sync_mode_auto ? text("automatisch", "automatic") : text("manuell", "manual"))
            .arg(prefs.auto_open ? text("ja", "yes") : text("nein", "no"));
    };
    const auto current = ipod::read_itunes_prefs(*root);
    const auto question = QString(text(
        "Der iPod wird auf manuellen Sync gestellt und der iTunes-Auto-Start abgeschaltet, "
        "damit iTunes die Datenbank nicht überschreibt.\n\nAktuell:\n%1",
        "The iPod is switched to manual sync and iTunes auto-open is disabled so iTunes cannot "
        "overwrite the database.\n\nCurrently:\n%1")).arg(describe(current));
    if (QMessageBox::question(this, text("iTunes-Schutz", "iTunes protection"), question) != QMessageBox::Yes)
        return;
    setBusy(true);
    try {
        ipod::ProtectOptions options;
        const auto user = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER", "iOpenPod"));
        options.username = user.toStdString();
        options.hostname = QSysInfo::machineHostName().toStdString();
        options.totals = deviceTotals();
        // The reference sums per-track file sizes (database_commit.py:234). The
        // device library carries no sizes yet, so a category keeps the byte value
        // the device reported while its track count is unchanged; a changed or
        // empty category reports zero instead of an invented number.
        if (const auto previous = ipod::read_device_totals(*root)) {
            if (options.totals.total_music_bytes == 0 && options.totals.track_count > 0 &&
                options.totals.track_count == previous->total_music_tracks)
                options.totals.total_music_bytes = previous->total_music_bytes;
            if (options.totals.podcast_bytes == 0 && options.totals.podcast_tracks > 0 &&
                options.totals.podcast_tracks == previous->total_podcast_tracks)
                options.totals.podcast_bytes = previous->total_podcast_bytes;
            if (options.totals.total_photo_bytes == 0 && options.totals.total_photos > 0 &&
                options.totals.total_photos == previous->total_photos)
                options.totals.total_photo_bytes = previous->total_photo_bytes;
        }
        const auto prefs = ipod::protect_from_itunes(*root, options);
        setBusy(false);
        statusBar()->showMessage(text("iTunes-Schutz gesetzt.", "iTunes protection applied."), 8000);
        QMessageBox::information(this, text("iTunes-Schutz", "iTunes protection"), describe(prefs));
    } catch (const std::exception& error) {
        setBusy(false);
        QMessageBox::warning(this, text("iTunes-Schutz", "iTunes protection"), string(error.what()));
    }
}

void Window::commitPlayCounts() {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    // Read-only preview first: nothing is written before the confirmation, and a
    // device without a delta is not touched at all.
    const auto counts = ipod::read_play_counts(*root);
    if (!counts || counts->empty()) {
        statusBar()->showMessage(text("Keine Play-Counts-Datei vorhanden", "No Play Counts file present"), 5000);
        return;
    }
    std::size_t active = 0;
    for (const auto& entry : *counts) if (entry.has_data()) ++active;
    if (!active) {
        statusBar()->showMessage(text("Keine neuen Wiedergaben auf dem Gerät", "No new plays on the device"), 5000);
        return;
    }
    if (!snapshot_ || !snapshot_->database) return;
    const auto time = read_device_time(*root, snapshot_->source_path);
    std::size_t affected = 0;
    try {
        affected = ipod::plan_play_count_commit(*snapshot_->database, *counts, time).replacements.size();
    } catch (const std::exception&) {
        affected = 0; // a database this viewer cannot fold into is reported below
    }
    const auto question = QString(text("%1 Einträge betreffen %2 Tracks.\n\nDie Werte werden in die "
                                       "Datenbank gefaltet; danach löscht DeinTunes die Play-Counts-Datei.",
        "%1 entries affect %2 tracks.\n\nThe values are folded into the database and DeinTunes then "
        "deletes the Play Counts file."))
        .arg(static_cast<qulonglong>(active)).arg(static_cast<qulonglong>(affected));
    if (QMessageBox::question(this, text("Play Counts übernehmen", "Commit play counts"), question) != QMessageBox::Yes)
        return;
    try {
        const auto device = ipod::inspect_device(*root);
        const auto result = ipod::commit_play_counts(device, time);
        if (!result.committed) {
            statusBar()->showMessage(text("Nichts zu übernehmen", "Nothing to commit"), 5000);
            return;
        }
        statusBar()->showMessage(QString(text("%1 Tracks gefaltet, %2 Sync-Dateien bereinigt.",
            "%1 tracks folded, %2 sync files cleared."))
            .arg(static_cast<qulonglong>(result.changed_tracks)).arg(static_cast<qulonglong>(result.cleared.size())), 8000);
        openDatabase(path(snapshot_->source_path));
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Play Counts übernehmen", "Commit play counts"), string(error.what()));
    }
}
void Window::reconcilePodcasts() {
    if (!podcasts_ || !podcasts_->opened() || !snapshot_ || snapshot_->host_index ||
        !snapshot_->database)
        return;
    // Never fight a running task: it owns the stored state until it reports.
    if (podcasts_->progress().active()) return;
    bool changed = false;
    try {
        const auto root = deviceRoot();
        // Device timestamps are device-local: use the zone the device writes in
        // instead of assuming UTC, otherwise every played time is shifted.
        const auto time = root ? read_device_time(*root, snapshot_->source_path)
                               : ipod::DeviceTimeContext::utc();
        auto tracks = read_device_podcast_tracks(*snapshot_->database, time);
        // Fold in what the device played since the last sync. The file is only
        // read: the database is not rewritten here, so merging it again later
        // yields the same numbers instead of counting twice.
        if (root) {
            if (const auto counts = ipod::read_play_counts(*root))
                apply_play_counts(tracks, *counts, time);
        }
        changed = podcasts_->reconcile(tracks);
    } catch (const std::exception&) {
        return; // a broken database leaves the stored subscriptions alone
    }
    if (changed) refreshPodcastViews();
}

void Window::updatePlaybackActions() {
    const bool local = snapshot_ && snapshot_->host_index && !busy_;
    const auto row = visibleRow();
    const auto* track = local && row >= 0 ? tracks_->track(row) : nullptr;
    const bool has_file = track && track->local_path.has_value();
    const bool supported = LocalPlayer::supported();
    const bool active = player_ && player_->active();
    if (playback_play_) playback_play_->setEnabled(has_file && supported);
    if (playback_pause_) playback_pause_->setEnabled(active);
    if (playback_stop_) playback_stop_->setEnabled(active);
    // app.py:966-972 refreshes the queue controls: one step back or forward is
    // only offered inside the queue.
    const auto count = static_cast<int>(playback_queue_.size());
    if (previous_track_) previous_track_->setEnabled(playback_index_ > 0);
    if (next_track_) next_track_->setEnabled(playback_index_ >= 0 && playback_index_ + 1 < count);
}
int Window::visibleRow() const {
    // The row the user is looking at, mapped into the model (-1 when none).
    if (auto* library_table = findChild<QTableView*>(QStringLiteral("libraryTable"));
        library_table && library_proxy_ && library_table->isVisible()) {
        const auto source = library_proxy_->mapToSource(library_table->currentIndex());
        if (source.isValid()) return source.row();
    }
    return table_ ? table_->currentIndex().row() : -1;
}

std::vector<int> Window::playbackRows() {
    // app.py:776-782 takes the visible list as the queue; the library page is
    // filtered by its album/artist proxy, so its rows map back to the model.
    if (auto* library_table = findChild<QTableView*>(QStringLiteral("libraryTable"));
        library_table && library_proxy_ && library_table->isVisible()) {
        std::vector<int> rows;
        rows.reserve(static_cast<std::size_t>(library_proxy_->rowCount()));
        for (int row = 0; row < library_proxy_->rowCount(); ++row) {
            const auto source = library_proxy_->mapToSource(library_proxy_->index(row, 0));
            if (source.isValid()) rows.push_back(source.row());
        }
        if (!rows.empty()) return rows;
    }
    std::vector<int> rows;
    rows.reserve(static_cast<std::size_t>(tracks_->rowCount()));
    for (int row = 0; row < tracks_->rowCount(); ++row) rows.push_back(row);
    return rows;
}

void Window::playSelected() {
    if (!snapshot_ || !snapshot_->host_index) {
        statusBar()->showMessage(text("Wiedergabe ist nur für PC-Titel möglich.",
                                      "Playback needs a PC title."), 5000);
        return;
    }
    auto rows = playbackRows();
    if (rows.empty()) {
        statusBar()->showMessage(text("Die Liste ist leer.", "The list is empty."), 5000);
        return;
    }
    const auto selected = visibleRow();
    playback_queue_ = std::move(rows);
    int index = 0;
    if (const auto found = std::find(playback_queue_.begin(), playback_queue_.end(), selected);
        found != playback_queue_.end())
        index = static_cast<int>(std::distance(playback_queue_.begin(), found));
    playAtIndex(index);
}

void Window::playPrevious() {
    // app.py:966-968: one step back inside the queue, never across its ends.
    if (playback_index_ > 0) playAtIndex(playback_index_ - 1);
}

void Window::playNext() {
    // app.py:970-972.
    if (playback_index_ >= 0 && playback_index_ + 1 < static_cast<int>(playback_queue_.size()))
        playAtIndex(playback_index_ + 1);
}

void Window::playAtIndex(int index) {
    if (index < 0 || index >= static_cast<int>(playback_queue_.size())) return;
    const auto row = playback_queue_[static_cast<std::size_t>(index)];
    const auto* track = tracks_->track(row);
    if (!track || !track->local_path) {
        statusBar()->showMessage(text("Der Titel hat keine lokale Datei.",
                                      "The title has no local file."), 5000);
        return;
    }
    if (!LocalPlayer::supported()) {
        statusBar()->showMessage(text("Wiedergabe wird auf dieser Plattform nicht unterstützt.",
                                      "Playback is not supported on this platform."), 5000);
        return;
    }
    if (!player_) player_ = std::make_unique<LocalPlayer>();
    try {
        if (!playback_store_) playback_store_ = std::make_unique<PlaybackStore>();
        if (!playback_journal_) playback_journal_ = std::make_unique<PlaybackJournal>(*playback_store_);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Wiedergabe", "Playback"), string(error.what()));
        return;
    }
    // A previous file ends like a stop; its resume position stays stored.
    if (player_->active() && playback_journal_) playback_journal_->stop();
    playback_paused_ = false;
    const auto position = playback_journal_->start(*track->local_path, true);
    if (!player_->start(*track->local_path, position)) {
        playback_journal_->stop();
        QMessageBox::warning(this, text("Wiedergabe", "Playback"),
                             text("Die Datei konnte nicht geöffnet werden.",
                                  "The file could not be opened."));
        return;
    }
    playback_index_ = index;
    if (track->title)
        statusBar()->showMessage(QString(text("Wiedergabe: %1", "Playing: %1"))
                                     .arg(QString::fromStdString(*track->title)), 5000);
    playback_poll_.start();
    updatePlaybackActions();
}
void Window::togglePlaybackPause() {
    if (!player_ || !player_->active()) return;
    playback_paused_ = !playback_paused_;
    player_->pause(playback_paused_);
    playback_pause_->setText(playback_paused_ ? text("Fortsetzen", "Resume") : text("Pause", "Pause"));
    updatePlaybackActions();
}
void Window::stopPlayback() {
    // Stops keep the resume position; only finish() counts the play.
    if (playback_journal_) playback_journal_->stop();
    if (player_) player_->stop();
    playback_poll_.stop();
    playback_paused_ = false;
    playback_pause_->setText(text("Pause", "Pause"));
    updatePlaybackActions();
    statusBar()->showMessage(text("Wiedergabe gestoppt", "Playback stopped"), 4000);
}
void Window::finishPlayback() {
    if (playback_journal_) {
        playback_journal_->finish();
        playback_journal_->stop();
    }
    if (player_) player_->stop();
    playback_poll_.stop();
    playback_paused_ = false;
    playback_pause_->setText(text("Pause", "Pause"));
    // app.py:1015-1018: the end of a title continues with the next one; the last
    // title ends the queue.
    if (playback_index_ >= 0 && playback_index_ + 1 < static_cast<int>(playback_queue_.size())) {
        const auto next = playback_index_ + 1;
        updatePlaybackActions();
        playAtIndex(next);
        return;
    }
    updatePlaybackActions();
    statusBar()->showMessage(text("Wiedergabe beendet", "Playback finished"), 4000);
}
void Window::pollPlayback() {
    if (!player_ || !player_->active() || !playback_journal_) {
        playback_poll_.stop();
        updatePlaybackActions();
        return;
    }
    const auto position = player_->position_ms();
    const auto duration = player_->duration_ms();
    const bool playing = player_->playing();
    playback_journal_->update(position, duration, playing);
    // The device reports "stopped" once the file reached its end.
    if (!playing && !playback_paused_ && duration > 0 && position + 750 >= duration) finishPlayback();
}
void Window::updatePlaylistActions() {
    const bool local = snapshot_ && snapshot_->host_index && !busy_;
    const bool selection = table_ && table_->selectionModel() && table_->selectionModel()->hasSelection();
    if (playlist_add_) playlist_add_->setEnabled(local && selection);
    if (playlist_remove_) playlist_remove_->setEnabled(local && selection);
    if (index_remove_) index_remove_->setEnabled(local && selection);
}
void Window::addToPlaylist() {
    const auto rows = table_->selectionModel()->selectedRows();
    std::vector<std::filesystem::path> files;
    QString start = QDir::homePath();
    for (const auto& index : rows) {
        const auto* track = tracks_->track(index.row());
        if (!track || !track->local_path) continue;
        if (files.empty()) start = QFileInfo(path(*track->local_path)).absolutePath();
        files.push_back(*track->local_path);
    }
    if (files.empty()) {
        statusBar()->showMessage(text("Die Auswahl enthält keine lokalen Dateien.",
                                      "The selection has no local files."), 5000);
        return;
    }
    QFileDialog dialog(this, text("Playlist wählen", "Choose playlist"), start,
                       text("Playlists (*.m3u *.m3u8)", "Playlists (*.m3u *.m3u8)"));
    // Appending must never replace an existing playlist, so the save mode only
    // supplies a name; the text itself is left to the editor.
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setOption(QFileDialog::DontConfirmOverwrite, true);
    dialog.setDefaultSuffix(QStringLiteral("m3u"));
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
    const auto file = fs_path(dialog.selectedFiles().front());
    try {
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error)) {
            std::ofstream playlist(file, std::ios::binary | std::ios::trunc);
            if (!playlist) throw std::runtime_error("Die Playlist konnte nicht angelegt werden.");
            playlist << "#EXTM3U\n";
        }
        const auto entries = edit_m3u(file, files, {});
        statusBar()->showMessage(QString(text("%1 Titel zur Playlist hinzugefügt (%2 Einträge).",
            "%1 tracks added to the playlist (%2 entries)."))
            .arg(static_cast<qulonglong>(files.size()))
            .arg(static_cast<qulonglong>(entries.size())), 8000);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Playlist bearbeiten", "Edit playlist"), string(error.what()));
    }
}
void Window::removeFromPlaylist() {
    const auto rows = table_->selectionModel()->selectedRows();
    std::vector<std::filesystem::path> files;
    QString start = QDir::homePath();
    for (const auto& index : rows) {
        const auto* track = tracks_->track(index.row());
        if (!track || !track->local_path) continue;
        if (files.empty()) start = QFileInfo(path(*track->local_path)).absolutePath();
        files.push_back(*track->local_path);
    }
    if (files.empty()) {
        statusBar()->showMessage(text("Die Auswahl enthält keine lokalen Dateien.",
                                      "The selection has no local files."), 5000);
        return;
    }
    const auto chosen = QFileDialog::getOpenFileName(this, text("Playlist wählen", "Choose playlist"), start,
                                                     text("Playlists (*.m3u *.m3u8)", "Playlists (*.m3u *.m3u8)"));
    if (chosen.isEmpty()) return;
    try {
        const auto entries = edit_m3u(fs_path(chosen), {}, files);
        statusBar()->showMessage(QString(text("%1 Titel aus der Playlist entfernt (%2 Einträge).",
            "%1 tracks removed from the playlist (%2 entries)."))
            .arg(static_cast<qulonglong>(files.size()))
            .arg(static_cast<qulonglong>(entries.size())), 8000);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Playlist bearbeiten", "Edit playlist"), string(error.what()));
    }
}
void Window::removeFromIndex() {
    if (!snapshot_ || !snapshot_->host_index) {
        statusBar()->showMessage(text("Nur PC-Index-Einträge können entfernt werden.",
                                      "Only PC index entries can be removed."), 5000);
        return;
    }
    const auto rows = table_->selectionModel()->selectedRows();
    std::vector<std::filesystem::path> files;
    for (const auto& index : rows) {
        const auto* track = tracks_->track(index.row());
        if (track && track->local_path) files.push_back(*track->local_path);
    }
    if (files.empty()) {
        statusBar()->showMessage(text("Die Auswahl enthält keine lokalen Dateien.",
                                      "The selection has no local files."), 5000);
        return;
    }
    const auto question = QString(text("%1 Einträge werden aus dem PC-Index entfernt.\n\n"
                                       "Die Dateien auf dem PC bleiben unverändert.",
                                       "%1 entries are removed from the PC index.\n\n"
                                       "The files on the PC stay untouched."))
                              .arg(static_cast<qulonglong>(files.size()));
    if (QMessageBox::question(this, text("PC-Index bearbeiten", "Edit PC index"), question) != QMessageBox::Yes)
        return;
    try {
        const auto removed = remove_index_entries(fs_path(path(snapshot_->source_path)), files);
        statusBar()->showMessage(QString(text("%1 Einträge entfernt", "%1 entries removed"))
                                     .arg(static_cast<qulonglong>(removed)), 6000);
        // Re-read the same collection so the view matches the index again.
        openHostIndex(path(snapshot_->source_path), snapshot_->configuration);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("PC-Index bearbeiten", "Edit PC index"), string(error.what()));
    }
}
void Window::editPodcastSettings() {
    if (!podcasts_ || !podcasts_->opened() || podcasts_->progress().active()) return;
    const auto row = podcast_feed_table_->currentIndex().row();
    const auto feed = podcasts_->feed(row);
    if (!feed) return;
    QDialog dialog(this);
    dialog.setObjectName("podcastStorage");
    dialog.setWindowTitle(text("Ablage-Einstellungen", "Storage settings"));
    auto form = new QFormLayout(&dialog);
    auto slot_count = new QSpinBox(&dialog);
    slot_count->setObjectName("podcastSlots");
    slot_count->setRange(0, 999);
    slot_count->setValue(static_cast<int>(feed->episode_slots));
    form->addRow(text("Folgen auf dem iPod", "Episodes on the iPod"), slot_count);
    auto fill = new QComboBox(&dialog);
    fill->setObjectName("podcastFillMode");
    fill->addItem(text("Neueste zuerst", "Newest first"), QStringLiteral("newest"));
    fill->addItem(text("Nächste ungehörte", "Next unheard"), QStringLiteral("next"));
    fill->setCurrentIndex(std::max(0, fill->findData(QString::fromStdString(feed->fill_mode))));
    form->addRow(text("Füllen", "Fill"), fill);
    auto listened = new QCheckBox(text("Nach dem Hören entfernen", "Remove after listening"), &dialog);
    listened->setObjectName("podcastClearListened");
    listened->setChecked(feed->clear_when_listened);
    form->addRow(QString{}, listened);
    auto older = new QComboBox(&dialog);
    older->setObjectName("podcastClearOlder");
    // The retained thresholds; the stored value is the reference constant.
    for (const auto& [value, german, english] :
         std::initializer_list<std::tuple<const char*, const char*, const char*>>{
             {"immediate", "sofort", "immediately"}, {"1_day", "1 Tag", "1 day"},
             {"3_days", "3 Tage", "3 days"},         {"1_week", "1 Woche", "1 week"},
             {"2_weeks", "2 Wochen", "2 weeks"},     {"1_month", "1 Monat", "1 month"},
             {"2_months", "2 Monate", "2 months"},   {"3_months", "3 Monate", "3 months"},
             {"never", "nie", "never"}})
        older->addItem(text(german, english), QString::fromLatin1(value));
    older->setCurrentIndex(std::max(0, older->findData(QString::fromStdString(feed->clear_older_than))));
    form->addRow(text("Entfernen nach", "Clear after"), older);
    auto method = new QComboBox(&dialog);
    method->setObjectName("podcastClearMethod");
    method->addItem(text("Sofort löschen", "Delete immediately"), QStringLiteral("remove"));
    method->addItem(text("Beim nächsten Füllen ersetzen", "Replace on the next fill"), QStringLiteral("replace"));
    method->setCurrentIndex(std::max(0, method->findData(QString::fromStdString(feed->clear_method))));
    form->addRow(text("Beim Entfernen", "When clearing"), method);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;
    if (!podcasts_->update_settings(row, static_cast<std::uint32_t>(slot_count->value()),
                                    fill->currentData().toString().toStdString(), listened->isChecked(),
                                    older->currentData().toString().toStdString(),
                                    method->currentData().toString().toStdString())) {
        QMessageBox::warning(this, text("Ablage-Einstellungen", "Storage settings"),
                             text("Das Abo wurde nicht gefunden.", "The subscription was not found."));
        return;
    }
    refreshPodcastViews();
    statusBar()->showMessage(text("Ablage-Einstellungen gespeichert", "Storage settings saved"), 5000);
}
void Window::applyPodcastSlots() {
    if (!podcasts_ || !podcasts_->opened() || !snapshot_ || !snapshot_->database) return;
    if (podcasts_->progress().active() || transfer_->progress().active()) return;
    const auto root = deviceRoot();
    if (!root) return;
    const auto feeds = podcasts_->feeds();
    const auto time = read_device_time(*root, snapshot_->source_path);
    const auto tracks = read_device_podcast_tracks(*snapshot_->database, time);
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    const auto plan = plan_podcast_slots(feeds, tracks, now);
    if (plan.empty()) {
        statusBar()->showMessage(text("Die Ablage-Regeln ändern nichts.", "The storage rules change nothing."), 6000);
        return;
    }
    // Removals are the reconciled device links; additions only count when the
    // episode really exists on disk, otherwise it stays off the device for now.
    std::set<std::uint32_t> ids;
    for (const auto& entry : plan.remove) {
        if (entry.feed >= feeds.size() || entry.episode >= feeds[entry.feed].episodes.size()) continue;
        if (const auto id = feeds[entry.feed].episodes[entry.episode].ipod_db_track_id) ids.insert(id);
    }
    std::vector<ipod::TransferSource> sources;
    std::size_t pending = 0;
    for (const auto& entry : plan.add) {
        if (entry.feed >= feeds.size() || entry.episode >= feeds[entry.feed].episodes.size()) continue;
        const auto& feed = feeds[entry.feed];
        const auto& episode = feed.episodes[entry.episode];
        std::error_code ignored;
        const auto file = fs_path(QString::fromStdString(episode.downloaded_path));
        if (episode.downloaded_path.empty() || !std::filesystem::is_regular_file(file, ignored)) {
            ++pending;
            continue;
        }
        ipod::TransferSource source;
        source.file = file;
        source.kind = ipod::MediaKind::podcast;
        auto& metadata = source.metadata;
        metadata.kind = ipod::MediaKind::podcast;
        metadata.title = episode.title.empty() ? episode.guid : episode.title;
        metadata.album = feed.title;
        metadata.artist = feed.author;
        metadata.album_artist = feed.author;
        metadata.show_name = feed.title;
        metadata.episode_id = episode.guid;
        metadata.description = episode.description;
        metadata.comment = episode.description;
        metadata.category = feed.category;
        metadata.genre = feed.category;
        metadata.podcast_enclosure_url = episode.audio_url;
        metadata.podcast_rss_url = feed.feed_url;
        sources.push_back(std::move(source));
    }
    if (ids.empty() && sources.empty()) {
        statusBar()->showMessage(text("Die Ablage-Regeln ändern nichts.", "The storage rules change nothing."), 6000);
        return;
    }
    const auto transferred = sources.size();
    const auto question = QString(text("%1 Folgen werden vom iPod entfernt, %2 übertragen.\n\n"
                                       "%3 gewünschte Folgen sind noch nicht heruntergeladen und werden "
                                       "übersprungen.\n\nDie Datenbank wird nach einer Sicherung neu geschrieben.",
                                       "%1 episodes are removed from the iPod, %2 transferred.\n\n"
                                       "%3 wanted episodes are not downloaded yet and are skipped.\n\n"
                                       "The database is rewritten after a backup."))
        .arg(static_cast<qulonglong>(ids.size()))
        .arg(static_cast<qulonglong>(transferred))
        .arg(static_cast<qulonglong>(pending));
    if (QMessageBox::question(this, text("Ablage anwenden", "Apply storage rules"), question) != QMessageBox::Yes)
        return;
    setBusy(true);
    try {
        if (!ids.empty()) {
            ipod::MediaRemovalOptions options(now);
            options.device_time = time;
            const std::vector<std::uint32_t> remove_ids(ids.begin(), ids.end());
            const auto draft = ipod::prepare_media_removal(*snapshot_->database, remove_ids, options);
            ipod::RemovalCommitRequest request;
            const auto bytes = draft.database->bytes();
            request.database.assign(bytes.begin(), bytes.end());
            for (const auto& removed : draft.removed) request.device_locations.push_back(removed.device_location);
            const auto device = ipod::inspect_device(*root);
            (void)ipod::commit_removal(device, request);
        }
        setBusy(false);
        if (!sources.empty()) {
            // The transfer reads the database from disk, so it sees the removal
            // that just happened instead of a stale snapshot.
            transfer_database_path_ = path(snapshot_->source_path);
            transfer_->start(*root, std::move(sources));
            progress_->setRange(0, 1); progress_->setValue(0); progress_->show(); transfer_poll_.start();
        }
        statusBar()->showMessage(QString(text("%1 Folgen entfernt, %2 zur Übertragung eingereiht.",
            "%1 episodes removed, %2 queued for transfer."))
            .arg(static_cast<qulonglong>(ids.size())).arg(static_cast<qulonglong>(transferred)), 8000);
        openDatabase(path(snapshot_->source_path));
    } catch (const std::exception& error) {
        setBusy(false);
        QMessageBox::warning(this, text("Ablage anwenden", "Apply storage rules"), string(error.what()));
    }
}
void Window::sendPodcastToDevice() {
    if (!podcasts_ || podcasts_->progress().active() || transfer_->progress().active()) return;
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet.", "No device is open."));
        return;
    }
    const auto feed = podcast_feeds_->feed(podcast_feed_table_->currentIndex().row());
    const auto episode = podcast_episodes_->episode(podcast_episode_table_->currentIndex().row());
    if (!feed || !episode) return;
    std::error_code ignored;
    const auto file = fs_path(QString::fromStdString(episode->downloaded_path));
    if (episode->downloaded_path.empty() || !std::filesystem::is_regular_file(file, ignored)) {
        statusBar()->showMessage(text("Die Folge ist noch nicht heruntergeladen.",
                                      "The episode is not downloaded yet."));
        return;
    }

    QMessageBox confirm(this);
    confirm.setIcon(QMessageBox::Warning);
    confirm.setWindowTitle(text("Übertragung bestätigen", "Confirm transfer"));
    confirm.setText(text("Folge auf das Gerät übertragen?", "Transfer the episode to the device?"));
    confirm.setInformativeText(
        QString::fromStdString(episode->title.empty() ? episode->guid : episode->title) + "\n" +
        QString::fromStdString(feed->title) +
        text("\nDie Gerätedatenbank wird neu geschrieben; die vorherige wird gesichert.",
             "\nThe device database will be rewritten; the previous one is backed up."));
    confirm.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes) {
        statusBar()->showMessage(text("Abgebrochen", "Cancelled"));
        return;
    }

    // Everything the feed knows about the episode travels with the file, so the
    // device track carries the show, the enclosure URL and the episode GUID.
    // The file's own tags still fill whatever is left empty here.
    ipod::TransferSource source;
    source.file = file;
    source.kind = ipod::MediaKind::podcast;
    auto& metadata = source.metadata;
    metadata.kind = ipod::MediaKind::podcast;
    metadata.title = episode->title.empty() ? episode->guid : episode->title;
    metadata.album = feed->title;
    metadata.artist = feed->author;
    metadata.album_artist = feed->author;
    metadata.show_name = feed->title;
    metadata.episode_id = episode->guid;
    metadata.description = episode->description;
    metadata.comment = episode->description;
    metadata.category = feed->category;
    metadata.genre = feed->category;
    metadata.podcast_enclosure_url = episode->audio_url;
    metadata.podcast_rss_url = feed->feed_url;

    transfer_database_path_ = path(snapshot_->source_path);
    try {
        transfer_->start(*root, std::vector<ipod::TransferSource>{std::move(source)});
    } catch (const std::exception& error) {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
        return;
    }
    progress_->setRange(0, 1);
    progress_->setValue(0);
    progress_->show();
    transfer_poll_.start();
    statusBar()->showMessage(text("Übertragung läuft…", "Transferring…"));
    refreshPodcastViews();
}

} // namespace deintunes::desktop::qt