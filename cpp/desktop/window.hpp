// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/desktop/library.hpp"
#include "podcast_catalog.hpp"
#include "podcast_model.hpp"
#include "transfer.hpp"
#include <QAbstractTableModel>
#include <QMainWindow>
#include <QPixmap>
#include <QTimer>
#include <QTranslator>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>
#include <utility>

class QLineEdit;
class QTableView;
class QTreeView;
class QProgressBar;
class QAction;
class QLabel;
class QDockWidget;
class QPushButton;

namespace deintunes::desktop::qt {
class TrackModel final : public QAbstractTableModel {
public:
    explicit TrackModel(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    void sort(int column, Qt::SortOrder order) override;
    void replace(std::shared_ptr<const LibrarySnapshot> snapshot, std::shared_ptr<const std::vector<std::size_t>> rows);
    void language(bool english);
    const LibraryTrack* track(int row) const;
    std::function<void(int, Qt::SortOrder)> requestSort;
private:
    bool english_ = false;
    std::shared_ptr<const LibrarySnapshot> snapshot_;
    std::shared_ptr<const std::vector<std::size_t>> rows_;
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
    void openHostIndex(const QString& path, std::string configuration = {});
    // Imports `folder` into the PC media index on a worker thread and opens the
    // resulting collection. The menu action only picks the folder.
    void importFolder(const QString& folder);
    bool importing() const { return import_running_; }
    bool busy() const { return busy_; }
    QString lastError() const { return last_error_; }
    TrackModel* trackModel() const { return tracks_; }
    void setEnglish(bool english);
protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
private:
    QString text(const char* german, const char* english) const;
    std::optional<std::filesystem::path> deviceRoot() const;
    void startTransfer(const QStringList& files, ipod::MediaKind kind);
    void pollTransfer();
    void chooseFile();
    void chooseHostIndex();
    void activateSource(bool host, const QModelIndex& index);
    void submit(LibraryFilter filter);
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
    void updateHeading();
    // ── Podcast catalogue of the open device ─────────────────────────────
    // Loads the subscriptions of the current device (or closes them for a PC
    // index), fills both tables and enables the actions that need a selection.
    void syncPodcasts();
    void refreshPodcastViews();
    void pollPodcasts();
    void subscribePodcast();
    void refreshPodcast();
    void downloadPodcast();
    void removePodcast();
    // Sends the downloaded episode to the open device as a podcast track.
    void sendPodcastToDevice();
    // Takes over the state the device reports for the stored subscriptions.
    void reconcilePodcasts();
    // Where downloaded episodes land on the PC; created on first use.
    std::optional<std::filesystem::path> podcastDirectory();
    // Decodes the selected track's ArtworkDB image on demand and caches the
    // last (device, image) pair; a missing or unreadable cover is not an error.
    void updateCover(int row);
    LibraryReader reader_;
    std::shared_ptr<const LibrarySnapshot> snapshot_, candidate_;
    std::shared_ptr<const LibrarySnapshot> host_snapshot_, device_snapshot_;
    LibraryFilter host_filter_, device_filter_;
    LibraryFilter committed_, requested_;
    std::uint64_t ticket_ = 0;
    bool english_, busy_ = false, opening_ = false;
    QString last_error_;
    TrackModel* tracks_;
    SourceModel* sources_;
    SourceModel* pc_sources_;
    QLineEdit* search_;
    QTableView* table_;
    QTreeView* tree_;
    QTreeView* pc_tree_;
    QProgressBar* progress_;
    QLabel* heading_;
    QLabel* cover_ = nullptr;
    QPixmap cover_pixmap_;
    std::pair<std::string, std::uint32_t> cover_key_{};
    // Identified device model, cached per opened device folder. SysInfo is
    // small, but the title updates on every language/theme change.
    QString device_label_;
    std::filesystem::path device_label_root_;
    QAction *open_, *open_pc_, *import_, *close_, *exit_, *copy_, *cancel_, *about_;
    QTimer poll_, debounce_, transfer_poll_, import_poll_;
    // One background import at a time. The worker never touches widgets; it
    // publishes an outcome under the mutex and flips the atomic flag.
    bool import_running_ = false;
    std::thread import_thread_;
    std::shared_ptr<std::atomic<bool>> import_done_;
    std::shared_ptr<ImportOutcome> import_outcome_;
    std::shared_ptr<std::stop_source> import_stop_;
    std::mutex import_mutex_;
    QTranslator translation_;
    std::unique_ptr<TransferController> transfer_;
    QString transfer_database_path_;
    // Podcasts: the catalogue owns its worker thread, the dock only shows it.
    std::unique_ptr<PodcastCatalog> podcasts_ = std::make_unique<PodcastCatalog>();
    PodcastFeedModel* podcast_feeds_ = nullptr;
    PodcastEpisodeModel* podcast_episodes_ = nullptr;
    QDockWidget* podcast_dock_ = nullptr;
    QTableView* podcast_feed_table_ = nullptr;
    QTableView* podcast_episode_table_ = nullptr;
    QProgressBar* podcast_progress_ = nullptr;
    QLabel* podcast_status_ = nullptr;
    QPushButton *podcast_subscribe_button_ = nullptr, *podcast_refresh_button_ = nullptr,
                *podcast_download_button_ = nullptr, *podcast_send_button_ = nullptr,
                *podcast_remove_button_ = nullptr;
    QAction *podcast_show_ = nullptr, *podcast_subscribe_ = nullptr, *podcast_refresh_ = nullptr,
            *podcast_download_ = nullptr, *podcast_send_ = nullptr, *podcast_remove_ = nullptr;
    QTimer podcast_poll_;
    std::filesystem::path podcast_root_;
};
} // namespace deintunes::desktop::qt
