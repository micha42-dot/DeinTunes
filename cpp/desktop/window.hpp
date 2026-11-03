// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/desktop/library.hpp"
#include <QAbstractTableModel>
#include <QMainWindow>
#include <QTimer>
#include <QTranslator>
#include <functional>

class QLineEdit;
class QTableView;
class QTreeView;
class QProgressBar;
class QAction;
class QLabel;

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
    void openDatabase(const QString& path);
    void openHostIndex(const QString& path, std::string configuration = {});
    bool busy() const { return busy_; }
    QString lastError() const { return last_error_; }
    TrackModel* trackModel() const { return tracks_; }
    void setEnglish(bool english);
private:
    QString text(const char* german, const char* english) const;
    void chooseFile();
    void chooseHostIndex();
    void activateSource(bool host, const QModelIndex& index);
    void submit(LibraryFilter filter);
    void poll();
    void setBusy(bool busy);
    void copySelection();
    void retranslate();
    void updateHeading();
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
    QAction *open_, *open_pc_, *close_, *exit_, *copy_, *cancel_, *about_;
    QTimer poll_, debounce_;
    QTranslator translation_;
};
} // namespace deintunes::desktop::qt
