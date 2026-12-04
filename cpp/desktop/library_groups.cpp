// SPDX-License-Identifier: MIT
#include "library_groups.hpp"
#include "window.hpp"
#include "window_support.hpp"
#include "design.hpp"
#include <QHash>
#include <QPainter>
#include <algorithm>
#include <limits>

namespace deintunes::desktop::qt {
int LibraryGroupModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() || mode_ == titles ? 0 : static_cast<int>(groups_.size());
}

QVariant LibraryGroupModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto& group = groups_[index.row()];
    switch (role) {
    case Qt::DisplayRole:
    case NameRole: return group.name;
    case ShowCoverRole: return show_covers_;
    case AlbumArtistRole:
        if (group.various_artists) return english_ ? QStringLiteral("Various artists") : QStringLiteral("Verschiedene Interpreten");
        if (group.missing_artist) return {};
        return QString::fromStdString(group.artist).trimmed();
    case CommonArtistRole: return !group.various_artists && !group.missing_artist && !QString::fromStdString(group.artist).trimmed().isEmpty();
    case AlbumGenreRole: return detail::optional(group.common_genre).trimmed();
    case AlbumYearRole: {
        const auto date = detail::track_date(group.common_release);
        return date.isValid() ? QVariant(date.year()) : QVariant{};
    }
    case AlbumDurationRole:
        return group.duration_ms ? QVariant::fromValue<qulonglong>(*group.duration_ms) : QVariant{};
    case Qt::DecorationRole:
        if (show_covers_ && group.cover_file && cover) return cover(*group.cover_file);
        return {};
    case CountTextRole:
    case Qt::AccessibleTextRole:
    case Qt::ToolTipRole: {
        const auto count = QString::number(group.count) + (english_
            ? (group.count == 1 ? QStringLiteral(" track") : QStringLiteral(" tracks"))
            : QStringLiteral(" Titel"));
        return role == CountTextRole ? count : group.name + QStringLiteral(" · ") + count;
    }
    default: return {};
    }
}

void LibraryGroupModel::setView(const TrackModel& tracks, Mode mode, bool tracks_changed) {
    const bool reset = mode != titles || mode_ != titles;
    if (reset) beginResetModel();
    mode_ = mode;
    // Keep the last grouping while browsing titles. A source reset invalidates
    // both the album facts and the source-row membership, even while hidden.
    if (tracks_changed || (mode != titles && mode != indexed_mode_)) buildIndex(tracks, mode);
    if (reset) endResetModel();
}

void LibraryGroupModel::buildIndex(const TrackModel& tracks, Mode mode) {
    indexed_mode_ = mode;
    show_covers_ = mode == albums && tracks.artwork();
    groups_.clear();
    membership_.clear();
    if (mode != titles) {
        QHash<QString, int> ids;
        membership_.resize(tracks.rowCount(), -1);
        const auto field = mode == albums ? &LibraryTrack::album :
                           mode == artists ? &LibraryTrack::artist : &LibraryTrack::genre;
        for (int row = 0; row < tracks.rowCount(); ++row) {
            const auto* track = tracks.track(row);
            if (!track) continue;
            const auto& value = track->*field;
            if (!value) continue;
            const auto name = QString::fromStdString(*value).trimmed();
            if (name.isEmpty()) continue;
            const int new_id = static_cast<int>(groups_.size());
            const auto found = ids.tryEmplace(name, new_id);
            const int id = found.iterator.value();
            if (found.inserted) groups_.push_back({name, id});
            auto& group = groups_[id];
            ++group.count;
            if (show_covers_ && !group.cover_file) group.cover_file = track->local_path;
            if (mode == albums) {
                if (group.count == 1) {
                    group.common_genre = track->genre;
                    group.common_release = track->date_released_mac;
                } else {
                    if (group.common_genre != track->genre) group.common_genre.reset();
                    if (group.common_release && group.common_release != track->date_released_mac &&
                        detail::track_date(group.common_release).year() != detail::track_date(track->date_released_mac).year())
                        group.common_release.reset();
                }
                if (!track->artist || track->artist->empty()) group.missing_artist = true;
                if (!group.various_artists && track->artist && !track->artist->empty()) {
                    if (group.artist.empty()) group.artist = *track->artist;
                    else if (group.artist != *track->artist) group.various_artists = true;
                }
                if (group.duration_ms) {
                    if (!track->duration_ms || !*track->duration_ms ||
                        *track->duration_ms > std::numeric_limits<std::uint64_t>::max() - *group.duration_ms)
                        group.duration_ms.reset();
                    else *group.duration_ms += *track->duration_ms;
                }
            }
            membership_[row] = id;
        }
        std::sort(groups_.begin(), groups_.end(), [](const Group& a, const Group& b) { return a.name < b.name; });
    }
}

int LibraryGroupModel::groupId(const QModelIndex& index) const {
    return index.isValid() && index.model() == this && index.row() < rowCount() ? groups_[index.row()].id : -1;
}

bool LibraryGroupModel::contains(int group_id, int track_row) const {
    return track_row >= 0 && static_cast<std::size_t>(track_row) < membership_.size() && membership_[track_row] == group_id;
}

void LibraryGroupModel::setEnglish(bool english) {
    if (english_ == english) return;
    english_ = english;
    if (rowCount()) emit dataChanged(index(0), index(rowCount() - 1), {CountTextRole, AlbumArtistRole, Qt::AccessibleTextRole, Qt::ToolTipRole});
}

void paint_album_cover(QPainter& painter, const QRect& tile, const QIcon& cover) {
    if (!cover.isNull()) {
        cover.paint(&painter, tile);
        return;
    }
    // A record sleeve, shared by the shelf and the detail view. All geometry
    // is relative to the cover so the grooves stay sharp at every display DPI.
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(tile.topLeft());
    painter.scale(tile.width() / 100.0, tile.height() / 100.0);
    QLinearGradient sleeve(0, 0, 100, 100);
    sleeve.setColorAt(0, QColor(style::selection()));
    sleeve.setColorAt(1, QColor(style::background_alt()));
    painter.setPen(Qt::NoPen);
    painter.setBrush(sleeve);
    const qreal radius = 100.0 * style::design::CHIP_RADIUS / tile.width();
    painter.drawRoundedRect(QRectF(0, 0, 100, 100), radius, radius);
    const QPointF center(50, 50);
    QColor ink(style::accent());
    ink.setAlpha(44);
    painter.setBrush(ink);
    painter.drawEllipse(center, 32, 32);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(ink, 0.65));
    for (const int groove : {19, 23, 27})
        painter.drawEllipse(center, groove, groove);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(style::accent()));
    painter.drawEllipse(center, 10, 10);
    painter.setBrush(QColor(style::canvas()));
    painter.drawEllipse(center, 2, 2);
    painter.restore();
}

QSize LibraryGroupDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    if (gallery_) {
        const int available = std::max(1, gallery_->viewport()->width());
        const int columns = std::max(1, qRound(available / 204.0));
        const int width = std::min(248, available / columns);
        const int cover = index.data(LibraryGroupModel::ShowCoverRole).toBool() ? std::max(0, width - 22) + 10 : 0;
        return {width, cover + 2 * option.fontMetrics.height() + 26};
    }
    return {120, std::max(52, 2 * option.fontMetrics.height() + 14)};
}

void LibraryGroupDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    painter->save();
    painter->setClipRect(option.rect);
    const bool selected = option.state.testFlag(QStyle::State_Selected);
    const bool hover = option.state.testFlag(QStyle::State_MouseOver);
    auto card = option.rect.adjusted(3, 2, -3, -2);
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    if (selected || hover) {
        painter->setBrush(QColor(selected ? style::selection() : style::surface_hover()));
        painter->drawRoundedRect(card, 6, 6);
    }
    if (option.state.testFlag(QStyle::State_HasFocus)) {
        painter->setPen(QColor(style::accent()));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(card.adjusted(0, 0, -1, -1), 6, 6);
    }
    auto body = card.adjusted(8, 0, -8, 0);
    if (gallery_) body.setTop(body.top() + 8);
    if (gallery_ && body.width() > 0 && index.data(LibraryGroupModel::ShowCoverRole).toBool()) {
        const QRect tile(body.topLeft(), QSize(body.width(), body.width()));
        paint_album_cover(*painter, tile, index.data(Qt::DecorationRole).value<QIcon>());
        body.setTop(tile.bottom() + 10);
    }
    auto font = option.font;
    font.setWeight(QFont::DemiBold);
    painter->setFont(font);
    const QFontMetrics name_metrics(font);
    const int top = gallery_ ? body.top() : body.center().y() - (name_metrics.height() + option.fontMetrics.height()) / 2;
    painter->setPen(QColor(style::text_primary()));
    painter->drawText(body.left(), top + name_metrics.ascent(),
                      name_metrics.elidedText(index.data().toString(), Qt::ElideRight, body.width()));
    painter->setFont(option.font);
    painter->setPen(QColor(style::text_secondary()));
    auto subtitle = gallery_ ? index.data(LibraryGroupModel::AlbumArtistRole).toString() : QString{};
    if (subtitle.isEmpty()) subtitle = index.data(LibraryGroupModel::CountTextRole).toString();
    painter->drawText(body.left(), top + name_metrics.height() + option.fontMetrics.ascent(),
                      option.fontMetrics.elidedText(subtitle, Qt::ElideRight, body.width()));
    painter->restore();
}
}
