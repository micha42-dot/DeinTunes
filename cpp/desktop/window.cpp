// SPDX-License-Identifier: MIT
#include "window.hpp"
#include "host_index.hpp"
#include <algorithm>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHeaderView>
#include <QInputDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLibraryInfo>
#include <QMenuBar>
#include <QMessageBox>
#include <QProgressBar>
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
    close_ = file->addAction(QString{}); close_->setShortcut(QKeySequence::Close); connect(close_, &QAction::triggered, this, [this] {
        reader_.cancel(); poll_.stop(); debounce_.stop(); snapshot_.reset(); candidate_.reset(); host_snapshot_.reset(); device_snapshot_.reset(); host_filter_ = {}; device_filter_ = {};
        tracks_->replace({}, {}); sources_->replace({}); pc_sources_->replace({}); pc_tree_->hide(); tree_->hide();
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
    auto help = menuBar()->addMenu(QString{}); help->setObjectName("helpMenu"); about_ = help->addAction(QString{});
    connect(about_, &QAction::triggered, this, [this] { QMessageBox::about(this, text("Über DeinTunes", "About DeinTunes"), text(
        "DeinTunes\nAutor: Michael Förtsch\nEigener Projektcode: MIT License\n\nBasiert auf iOpenPod von John Gibbons (MIT).\nQt 6: LGPL v3 / GPL v3.\n\nDiese C++-Datenbankansicht arbeitet ausschließlich lesend. PC-Daten stammen aus dem gespeicherten Mediathekindex.",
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
    split->addWidget(pc_tree_); split->addWidget(table_); split->addWidget(tree_); pc_tree_->hide(); tree_->hide();
    split->setStretchFactor(0, 0); split->setStretchFactor(1, 1); split->setStretchFactor(2, 0); split->setSizes({210, 660, 250}); layout->addWidget(split, 1); setCentralWidget(body);
    progress_ = new QProgressBar; progress_->setRange(0, 0); progress_->setMaximumWidth(110); progress_->setMaximumHeight(12); progress_->setTextVisible(false); statusBar()->addPermanentWidget(progress_); progress_->hide();
    cancel_ = new QAction(this); cancel_->setShortcut(QKeySequence(Qt::Key_Escape)); addAction(cancel_); connect(cancel_, &QAction::triggered, this, [this] { debounce_.stop(); reader_.cancel(); });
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
    copy_->setEnabled(false); connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { copy_->setEnabled(table_->selectionModel()->hasSelection()); });
    connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        activateSource(false, current);
    });
    connect(pc_tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) { activateSource(true, current); });
    poll_.setInterval(20); connect(&poll_, &QTimer::timeout, this, &Window::poll);
    close_->setEnabled(false); search_->setEnabled(false); setEnglish(english_);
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
    open_->setText(text("Datenbank öffnen…", "Open Database…")); close_->setText(text("Datenbank schließen", "Close Database")); exit_->setText(text("Beenden", "Exit"));
    open_pc_->setText(text("PC-Mediathekindex öffnen…", "Open PC Library Index…")); close_->setText(text("Alle Datenbanken schließen", "Close All Databases"));
    copy_->setText(text("Kopieren", "Copy")); cancel_->setText(text("Abbrechen", "Cancel")); about_->setText(text("Über DeinTunes…", "About DeinTunes…"));
    search_->setPlaceholderText(text("Suchen", "Search")); tracks_->language(english_);
    if (!snapshot_) setWindowTitle(text("DeinTunes — Datenbankansicht", "DeinTunes — Database Viewer"));
    else setWindowTitle((snapshot_->host_index ? text("PC-Mediathekindex", "PC Library Index") : QFileInfo(path(snapshot_->source_path)).fileName()) + text(" — DeinTunes · Datenbankansicht", " — DeinTunes · Database Viewer"));
    updateHeading();
    if (snapshot_ && !busy_) statusBar()->showMessage(QString::number(tracks_->rowCount()) + text(" Titel", " tracks"));
}
void Window::updateHeading() {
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
} // namespace deintunes::desktop::qt
