// SPDX-License-Identifier: MIT
#include "window.hpp"
#include "local_player.hpp"
#include "playback_store.hpp"
#include <QAction>
#include <QBoxLayout>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListView>
#include <QPushButton>
#include <QSaveFile>
#include <QStatusBar>
#include <algorithm>

namespace deintunes::desktop::qt {
namespace {
using Queue = std::vector<std::shared_ptr<const LibraryTrack>>;

QString queueFile(const std::filesystem::path& directory) {
    return QFileInfo(directory / "playback-queue.json").filePath();
}

QString queueTitle(const LibraryTrack& track) {
    if (track.title && !track.title->empty()) return QString::fromStdString(*track.title);
    return QFileInfo(*track.local_path).fileName();
}
}

// Expose the upcoming slice directly. Starting a large library must not build
// thousands of list items, and duplicate paths remain distinct queue entries.
class PlaybackQueueModel final : public QAbstractListModel {
public:
    PlaybackQueueModel(const Queue& queue, QObject* parent) : QAbstractListModel(parent), queue_(queue) {}
    void refresh(int first) {
        beginResetModel();
        first_ = first;
        count_ = std::max(0, static_cast<int>(queue_.size()) - first_);
        endResetModel();
    }
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : count_; }
    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid() || index.row() >= count_ ||
            first_ + index.row() >= static_cast<int>(queue_.size())) return {};
        const auto& track = *queue_[first_ + index.row()];
        if (role == Qt::ToolTipRole) return QDir::toNativeSeparators(QFileInfo(*track.local_path).filePath());
        if (role != Qt::DisplayRole) return {};
        auto label = queueTitle(track);
        if (track.artist && !track.artist->empty()) label += "  ·  " + QString::fromStdString(*track.artist);
        return label;
    }
private:
    const Queue& queue_;
    int first_ = 0, count_ = 0;
};

void Window::buildQueuePanel(QBoxLayout* shell) {
    queue_panel_ = new QWidget;
    queue_panel_->setObjectName("playbackQueuePanel");
    auto* layout = new QHBoxLayout(queue_panel_);
    layout->setContentsMargins(20, 6, 20, 6);
    queue_view_ = new QListView;
    queue_view_->setObjectName("playbackQueueList");
    queue_view_->setFrameShape(QFrame::NoFrame);
    queue_view_->setUniformItemSizes(true);
    queue_view_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    queue_view_->setTextElideMode(Qt::ElideRight);
    queue_model_ = new PlaybackQueueModel(playback_queue_, queue_view_);
    queue_view_->setModel(queue_model_);
    layout->addWidget(queue_view_, 1);
    auto* controls = new QVBoxLayout;
    layout->addLayout(controls);
    const auto button = [controls](const char* name) {
        auto* item = new QPushButton;
        item->setObjectName(name);
        controls->addWidget(item);
        return item;
    };
    auto* up = button("queueUp");
    auto* down = button("queueDown");
    auto* remove = button("queueRemove");
    auto* clear = button("queueClear");
    queue_panel_->setFixedHeight(std::max(164, layout->minimumSize().height()));
    shell->addWidget(queue_panel_);
    queue_panel_->hide();
    connect(show_queue_, &QAction::toggled, queue_panel_, &QWidget::setVisible);
    connect(queue_view_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this, up, down, remove](const QModelIndex& index) {
        up->setEnabled(index.row() > 0);
        down->setEnabled(index.isValid() && index.row() + 1 < queue_model_->rowCount());
        remove->setEnabled(index.isValid());
    });
    const auto move = [this](int offset) {
        const int row = queue_view_->currentIndex().row();
        if (row < 0 || row + offset < 0 || row + offset >= queue_model_->rowCount()) return;
        const auto i = playback_index_ + 1 + row;
        std::swap(playback_queue_[i], playback_queue_[i + offset]);
        updateQueuePanel(row + offset);
        updatePlaybackActions();
    };
    connect(up, &QPushButton::clicked, this, [move] { move(-1); });
    connect(down, &QPushButton::clicked, this, [move] { move(1); });
    connect(remove, &QPushButton::clicked, this, [this] {
        const auto row = queue_view_->currentIndex().row();
        if (row < 0) return;
        playback_queue_.erase(playback_queue_.begin() + (playback_index_ + 1 + row));
        updateQueuePanel(row);
        updatePlaybackActions();
    });
    connect(clear, &QPushButton::clicked, this, [this] {
        playback_queue_.resize(playback_index_ + 1);
        updateQueuePanel();
        updatePlaybackActions();
    });
    connect(queue_view_, &QListView::activated, this, [this](const QModelIndex& index) {
        if (index.isValid()) playAtIndex(playback_index_ + 1 + index.row());
    });
    updateQueuePanel();
}

void Window::updateQueuePanel(int selected) {
    queue_model_->refresh(playback_index_ + 1);
    const int count = queue_model_->rowCount();
    show_queue_->setEnabled(count > 0);
    if (!count) {
        show_queue_->setChecked(false);
        return;
    }
    queue_view_->setCurrentIndex(queue_model_->index(std::clamp(selected, 0, count - 1)));
}

void Window::toggleOrStartPlayback() {
    if (player_ && player_->active()) togglePlaybackPause();
    else if (playback_index_ < 0 && !playback_queue_.empty()) playAtIndex(0);
    else playSelected();
}

void Window::restoreQueue() {
    if (!LocalPlayer::supported()) return;
    QFile file(queueFile(localLibraryDirectory()));
    if (!file.exists()) return;
    if (!file.open(QIODevice::ReadOnly)) {
        statusBar()->showMessage(file.errorString(), 8000);
        return;
    }
    const auto entries = QJsonDocument::fromJson(file.readAll()).array();
    playback_queue_.reserve(entries.size());
    for (const auto& entry : entries) {
        const auto row = entry.toArray();
        if (row.size() != 4 || !QDir::isAbsolutePath(row.at(0).toString())) continue;
        auto track = std::make_shared<LibraryTrack>();
        track->local_path = QFileInfo(row.at(0).toString()).filesystemFilePath();
        track->title = row.at(1).toString().toStdString();
        track->artist = row.at(2).toString().toStdString();
        track->album = row.at(3).toString().toStdString();
        playback_queue_.push_back(std::move(track));
    }
    updateQueuePanel();
    updatePlaybackActions();
}

void Window::saveQueue() {
    const auto name = queueFile(localLibraryDirectory());
    if (playback_queue_.empty() && !QFileInfo::exists(name)) return;
    QJsonArray rows;
    for (int i = std::max(0, playback_index_); i < static_cast<int>(playback_queue_.size()); ++i) {
        const auto& track = *playback_queue_[i];
        rows.append(QJsonArray{QFileInfo(*track.local_path).absoluteFilePath(), queueTitle(track),
                               QString::fromStdString(track.artist.value_or("")),
                               QString::fromStdString(track.album.value_or(""))});
    }
    QSaveFile file(name);
    const auto bytes = QJsonDocument(rows).toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        throw std::runtime_error(file.errorString().toStdString());
}
} // namespace deintunes::desktop::qt
