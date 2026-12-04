// SPDX-License-Identifier: MIT
#pragma once
#include <QAbstractListModel>
#include <QIcon>
#include <QStyledItemDelegate>
#include <QListView>
#include <filesystem>
#include <cstdint>
#include <string>
#include <functional>
#include <optional>
#include <vector>

namespace deintunes::desktop::qt {
class TrackModel;
void paint_album_cover(QPainter& painter, const QRect& tile, const QIcon& cover);

class LibraryGroupModel final : public QAbstractListModel {
public:
    enum Mode { titles, albums, artists, genres };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    void setView(const TrackModel& tracks, Mode mode, bool tracks_changed);
    void setEnglish(bool english);
    Mode mode() const { return mode_; }
    int groupId(const QModelIndex& index) const;
    bool contains(int group_id, int track_row) const;
    std::function<QIcon(const std::filesystem::path&)> cover;
    enum Role { NameRole = Qt::UserRole, CountTextRole, ShowCoverRole, AlbumArtistRole, AlbumDurationRole,
                CommonArtistRole, AlbumGenreRole, AlbumYearRole };
private:
    void buildIndex(const TrackModel& tracks, Mode mode);
    struct Group {
        QString name;
        int id;
        int count = 0;
        std::optional<std::filesystem::path> cover_file{};
        std::string artist{};
        bool various_artists = false, missing_artist = false;
        std::optional<std::uint64_t> duration_ms = 0;
        std::optional<std::string> common_genre{};
        std::optional<std::uint64_t> common_release{};
    };
    std::vector<Group> groups_;
    std::vector<int> membership_;
    Mode mode_ = titles;
    Mode indexed_mode_ = titles;
    bool english_ = false, show_covers_ = false;
};

class LibraryGroupDelegate final : public QStyledItemDelegate {
public:
    explicit LibraryGroupDelegate(QListView* view, bool album_tiles = false)
        : QStyledItemDelegate(view), gallery_(album_tiles ? view : nullptr) {}
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
private:
    const QListView* gallery_;
};
}
