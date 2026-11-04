// SPDX-License-Identifier: MIT
#include "window.hpp"
#include "host_index.hpp"
#include "podcast_sync.hpp"
#include <algorithm>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDir>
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
#include "host_index_writer.hpp"
#include <QHeaderView>
#include <QImage>
#include <QInputDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLibraryInfo>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QSplitter>
#include <QStatusBar>
#include <QStyleHints>
#include <QTableView>
#include <QTreeView>
#include <QVBoxLayout>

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
    auto file = menuBar()->addMenu(QString{}); file->setObjectName("fileMenu");
    open_ = file->addAction(QString{}); open_->setShortcut(QKeySequence::Open); connect(open_, &QAction::triggered, this, &Window::chooseFile);
    open_pc_ = file->addAction(QString{}); open_pc_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O)); connect(open_pc_, &QAction::triggered, this, &Window::chooseHostIndex);
    import_ = file->addAction(QString{}); connect(import_, &QAction::triggered, this, [this] {
        QString start;
        if (host_snapshot_) start = QFileInfo(path(host_snapshot_->source_path)).absolutePath();
        else if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty()) start = portable + "/data/library";
        else start = QDir::homePath();
        const auto selected = QFileDialog::getExistingDirectory(this,
            text("Ordner importieren", "Import Folder"), start,
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (!selected.isEmpty()) importFolder(selected);
    });
    close_ = file->addAction(QString{}); close_->setShortcut(QKeySequence::Close); connect(close_, &QAction::triggered, this, [this] {
        reader_.cancel(); poll_.stop(); debounce_.stop(); snapshot_.reset(); candidate_.reset(); host_snapshot_.reset(); device_snapshot_.reset(); host_filter_ = {}; device_filter_ = {};
        tracks_->replace({}, {}); sources_->replace({}); pc_sources_->replace({}); pc_tree_->hide(); tree_->hide();
        podcast_poll_.stop(); podcast_progress_->hide(); podcasts_->close(); podcast_root_.clear();
        podcast_feeds_->replace({}); podcast_episodes_->replace({}); podcast_status_->clear(); podcast_dock_->hide();
        opening_ = false; committed_ = {}; requested_ = {}; setBusy(false); heading_->clear(); search_->clear(); close_->setEnabled(false); retranslate(); statusBar()->clearMessage();
    });
    file->addSeparator(); exit_ = file->addAction(QString{}); exit_->setShortcut(QKeySequence::Quit); connect(exit_, &QAction::triggered, this, &QWidget::close);
    auto edit = menuBar()->addMenu(QString{}); edit->setObjectName("editMenu");
    copy_ = edit->addAction(QString{}); copy_->setShortcut(QKeySequence::Copy); connect(copy_, &QAction::triggered, this, &Window::copySelection);
    auto view = menuBar()->addMenu(QString{}); view->setObjectName("viewMenu");
    auto scheme = view->addMenu(QString{}); scheme->setObjectName("themeMenu"); auto themeGroup = new QActionGroup(this);
    for (int i = 0; i < 3; ++i) {
        auto action = scheme->addAction(QString{}); action->setObjectName(QStringLiteral("theme%1").arg(i)); action->setCheckable(true); themeGroup->addAction(action); action->setChecked(i == 0);
        connect(action, &QAction::triggered, this, [i] { QGuiApplication::styleHints()->setColorScheme(i == 1 ? Qt::ColorScheme::Light : i == 2 ? Qt::ColorScheme::Dark : Qt::ColorScheme::Unknown); });
    }
    auto language = view->addMenu(QString{}); language->setObjectName("languageMenu"); auto languageGroup = new QActionGroup(this);
    for (int i = 0; i < 2; ++i) {
        auto action = language->addAction(i ? "English" : "Deutsch"); action->setObjectName(QStringLiteral("language%1").arg(i)); action->setCheckable(true); languageGroup->addAction(action); action->setChecked(english == (i != 0));
        connect(action, &QAction::triggered, this, [this, i] { setEnglish(i != 0); });
    }
    auto podcasts = menuBar()->addMenu(QString{}); podcasts->setObjectName("podcastMenu");
    podcast_show_ = podcasts->addAction(QString{}); podcast_show_->setCheckable(true);
    connect(podcast_show_, &QAction::toggled, this, [this](bool shown) {
        if (shown) podcast_dock_->show(); else podcast_dock_->hide();
    });
    podcasts->addSeparator();
    podcast_subscribe_ = podcasts->addAction(QString{}); connect(podcast_subscribe_, &QAction::triggered, this, &Window::subscribePodcast);
    podcast_refresh_ = podcasts->addAction(QString{}); connect(podcast_refresh_, &QAction::triggered, this, &Window::refreshPodcast);
    podcast_download_ = podcasts->addAction(QString{}); connect(podcast_download_, &QAction::triggered, this, &Window::downloadPodcast);
    podcast_send_ = podcasts->addAction(QString{}); connect(podcast_send_, &QAction::triggered, this, &Window::sendPodcastToDevice);
    podcast_remove_ = podcasts->addAction(QString{}); connect(podcast_remove_, &QAction::triggered, this, &Window::removePodcast);
    auto help = menuBar()->addMenu(QString{}); help->setObjectName("helpMenu"); about_ = help->addAction(QString{});
    connect(about_, &QAction::triggered, this, [this] { QMessageBox::about(this, text("Über DeinTunes", "About DeinTunes"), text(
        "DeinTunes\nAutor: Michael Förtsch\nEigener Projektcode: MIT License\n\nBasiert auf iOpenPod von John Gibbons (MIT).\nQt 6: LGPL v3 / GPL v3.\n\nMediendateien lassen sich auf Musik, Podcasts oder Hörbücher ziehen; jede Übertragung wird bestätigt und schreibt die Gerätedatenbank nach einer Sicherung neu. PC-Daten stammen aus dem gespeicherten Mediathekindex.",
        "DeinTunes\nAuthor: Michael Förtsch\nProject code: MIT License\n\nBased on iOpenPod by John Gibbons (MIT).\nQt 6: LGPL v3 / GPL v3.\n\nThis C++ database viewer is read-only. PC data comes from the saved library index.")); });
    auto body = new QWidget(this); auto layout = new QVBoxLayout(body); layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(0);
    auto toolbar = new QWidget; auto top = new QHBoxLayout(toolbar); top->setContentsMargins(12, 8, 12, 8); top->setSpacing(12);
    heading_ = new QLabel; heading_->setObjectName("viewTitle"); heading_->setTextFormat(Qt::PlainText); heading_->setMinimumWidth(0); heading_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred); top->addWidget(heading_, 1);
    search_ = new QLineEdit; search_->setObjectName("librarySearch"); search_->setClearButtonEnabled(true); search_->setMinimumWidth(220); top->addWidget(search_); layout->addWidget(toolbar);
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
    cover_->setFixedSize(150, 150); cover_->hide();
    split->addWidget(pc_tree_); split->addWidget(table_); split->addWidget(tree_); split->addWidget(cover_);
    pc_tree_->hide(); tree_->hide();
    split->setStretchFactor(0, 0); split->setStretchFactor(1, 1); split->setStretchFactor(2, 0); split->setStretchFactor(3, 0);
    split->setSizes({210, 660, 250, 160}); layout->addWidget(split, 1); setCentralWidget(body);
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
    buttons->addStretch(1); pane_layout->addLayout(buttons);
    podcast_feeds_ = new PodcastFeedModel(this);
    podcast_feed_table_ = new QTableView; podcast_feed_table_->setObjectName("podcastFeeds"); podcast_feed_table_->setModel(podcast_feeds_);
    podcast_episodes_ = new PodcastEpisodeModel(this);
    podcast_episode_table_ = new QTableView; podcast_episode_table_->setObjectName("podcastEpisodes"); podcast_episode_table_->setModel(podcast_episodes_);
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
    });
    connect(podcast_feed_table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex&) { refreshPodcastViews(); });
    connect(podcast_subscribe_button_, &QPushButton::clicked, this, &Window::subscribePodcast);
    connect(podcast_refresh_button_, &QPushButton::clicked, this, &Window::refreshPodcast);
    connect(podcast_download_button_, &QPushButton::clicked, this, &Window::downloadPodcast);
    connect(podcast_send_button_, &QPushButton::clicked, this, &Window::sendPodcastToDevice);
    connect(podcast_remove_button_, &QPushButton::clicked, this, &Window::removePodcast);
    podcast_poll_.setInterval(120); connect(&podcast_poll_, &QTimer::timeout, this, &Window::pollPodcasts);
    cancel_ = new QAction(this); cancel_->setShortcut(QKeySequence(Qt::Key_Escape)); addAction(cancel_); connect(cancel_, &QAction::triggered, this, [this] {
        if (transfer_->progress().active()) { transfer_->cancel(); return; }
        if (podcasts_ && podcasts_->progress().active()) { podcasts_->cancel(); return; }
        if (import_running_) { if (import_stop_) import_stop_->request_stop(); return; }
        debounce_.stop(); reader_.cancel();
    });
    // Media files can be dropped onto "Music", "Podcasts" or "Audiobooks" of the
    // open device. The drop only starts a confirmed, cancelled-safe transfer.
    tree_->viewport()->setAcceptDrops(true);
    tree_->viewport()->installEventFilter(this);
    transfer_poll_.setInterval(120); connect(&transfer_poll_, &QTimer::timeout, this, &Window::pollTransfer);
    import_poll_.setInterval(120); connect(&import_poll_, &QTimer::timeout, this, &Window::pollImport);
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
        updateCover(table_->currentIndex().row());
    });
    connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        activateSource(false, current);
    });
    connect(pc_tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) { activateSource(true, current); });
    poll_.setInterval(20); connect(&poll_, &QTimer::timeout, this, &Window::poll);
    close_->setEnabled(false); search_->setEnabled(false);
    // Nothing is open yet: the podcast actions start disabled instead of
    // offering a subscription that has nowhere to be stored.
    refreshPodcastViews();
    setEnglish(english_);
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
    menuBar()->findChild<QMenu*>("fileMenu")->setTitle(text("&Datei", "&File")); menuBar()->findChild<QMenu*>("editMenu")->setTitle(text("&Bearbeiten", "&Edit"));
    menuBar()->findChild<QMenu*>("viewMenu")->setTitle(text("&Ansicht", "&View")); menuBar()->findChild<QMenu*>("helpMenu")->setTitle(text("&Hilfe", "&Help"));
    auto theme = menuBar()->findChild<QMenu*>("themeMenu"); theme->setTitle(text("Darstellung", "Appearance"));
    const char* de[]{"System", "Hell", "Dunkel"}, *en[]{"System", "Light", "Dark"};
    for (int i = 0; i < 3; ++i) findChild<QAction*>(QStringLiteral("theme%1").arg(i))->setText(QString::fromUtf8(english_ ? en[i] : de[i]));
    menuBar()->findChild<QMenu*>("languageMenu")->setTitle(text("Sprache", "Language"));
    findChild<QAction*>(QStringLiteral("language%1").arg(english_ ? 1 : 0))->setChecked(true);
    menuBar()->findChild<QMenu*>("podcastMenu")->setTitle(text("&Podcasts", "&Podcasts"));
    podcast_show_->setText(text("Podcast-Abos anzeigen", "Show podcast subscriptions"));
    podcast_subscribe_->setText(text("Abo hinzufügen…", "Add subscription…"));
    podcast_refresh_->setText(text("Feed aktualisieren", "Refresh feed"));
    podcast_download_->setText(text("Folge herunterladen…", "Download episode…"));
    podcast_send_->setText(text("Folge auf den iPod übertragen…", "Send episode to the iPod…"));
    podcast_remove_->setText(text("Abo entfernen", "Remove subscription"));
    podcast_subscribe_button_->setText(text("Abo hinzufügen…", "Add…"));
    podcast_refresh_button_->setText(text("Aktualisieren", "Refresh"));
    podcast_download_button_->setText(text("Herunterladen…", "Download…"));
    podcast_send_button_->setText(text("Auf den iPod…", "To the iPod…"));
    podcast_remove_button_->setText(text("Entfernen", "Remove"));
    podcast_dock_->setWindowTitle(text("Podcast-Abos", "Podcast subscriptions"));
    podcast_feeds_->language(english_); podcast_episodes_->language(english_);
    open_->setText(text("Datenbank öffnen…", "Open Database…")); close_->setText(text("Datenbank schließen", "Close Database")); exit_->setText(text("Beenden", "Exit"));
    open_pc_->setText(text("PC-Mediathekindex öffnen…", "Open PC Library Index…")); close_->setText(text("Alle Datenbanken schließen", "Close All Databases"));
    import_->setText(text("Ordner importieren…", "Import Folder…"));
    copy_->setText(text("Kopieren", "Copy")); cancel_->setText(text("Abbrechen", "Cancel")); about_->setText(text("Über DeinTunes…", "About DeinTunes…"));
    search_->setPlaceholderText(text("Suchen", "Search")); tracks_->language(english_);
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
    updateHeading();
    if (snapshot_ && !busy_) statusBar()->showMessage(QString::number(tracks_->rowCount()) + text(" Titel", " tracks"));
}
void Window::updateCover(int row) {
    if (!cover_) return;
    const auto track = tracks_->track(row);
    const auto root = deviceRoot();
    if (!track || !track->artwork_id || !root) {
        cover_key_ = {};
        cover_pixmap_ = {};
        cover_->hide();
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
        return;
    }
    cover_->setPixmap(cover_pixmap_.scaled(cover_->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    cover_->show();
}

void Window::updateHeading() {
    syncPodcasts();
    reconcilePodcasts();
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
}

void Window::importFolder(const QString& folder) {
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
    import_done_ = std::make_shared<std::atomic<bool>>(false);
    import_outcome_ = std::make_shared<ImportOutcome>();
    import_stop_ = std::make_shared<std::stop_source>();
    last_error_.clear();
    statusBar()->showMessage(text("Ordner wird eingelesen…", "Reading folder…"));
    const auto index_path = path(index), folder_path = path(folder);
    auto done = import_done_;
    auto outcome = import_outcome_;
    auto stop = import_stop_;
    import_thread_ = std::thread([this, done, outcome, stop, index_path, folder_path, index] {
        ImportOutcome result;
        result.index = index;
        try {
            const auto imported = import_media_folder(index_path, folder_path, true, stop->get_token());
            result.ok = true;
            result.configuration = imported.configuration;
            result.message = QStringLiteral("%1 / %2").arg(imported.tracks_written).arg(imported.candidates);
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
    if (event->type() == QEvent::Drop) {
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

void Window::refreshPodcastViews() {
    if (!podcast_feeds_ || !podcast_episodes_) return;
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
    podcast_episodes_->replace(row >= 0 ? feeds[static_cast<std::size_t>(row)].episodes
                                        : std::vector<PodcastEpisode>{});
    if (row >= 0 && podcast_episodes_->rowCount() > 0 && !podcast_episode_table_->currentIndex().isValid())
        podcast_episode_table_->setCurrentIndex(podcast_episodes_->index(0, 0));
    const bool opened = podcasts_ && podcasts_->opened();
    const bool active = podcasts_ && podcasts_->progress().active();
    const bool has_feed = row >= 0;
    const bool has_episode = podcast_episode_table_->currentIndex().row() >= 0;
    podcast_subscribe_->setEnabled(opened && !active);
    podcast_subscribe_button_->setEnabled(opened && !active);
    podcast_refresh_->setEnabled(opened && has_feed && !active);
    podcast_refresh_button_->setEnabled(opened && has_feed && !active);
    podcast_remove_->setEnabled(opened && has_feed && !active);
    podcast_remove_button_->setEnabled(opened && has_feed && !active);
    podcast_download_->setEnabled(opened && has_feed && has_episode && !active);
    podcast_download_button_->setEnabled(opened && has_feed && has_episode && !active);
    podcast_send_->setEnabled(opened && has_feed && has_episode && !active &&
                              !transfer_->progress().active());
    podcast_send_button_->setEnabled(opened && has_feed && has_episode && !active &&
                                     !transfer_->progress().active());
    podcast_show_->setEnabled(opened);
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
    const auto row = podcast_feed_table_->currentIndex().row();
    if (row < 0) return;
    podcasts_->refresh(row);
    podcast_status_->setText(text("Feed wird geladen…", "Loading the feed…"));
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    refreshPodcastViews();
    podcast_poll_.start();
}

void Window::downloadPodcast() {
    if (!podcasts_ || podcasts_->progress().active()) return;
    const auto feed_row = podcast_feed_table_->currentIndex().row();
    const auto episode_row = podcast_episode_table_->currentIndex().row();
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

