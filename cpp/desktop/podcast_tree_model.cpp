// SPDX-License-Identifier: MIT
#include "podcast_tree_model.hpp"
#include "podcast_model.hpp"
#include <algorithm>
#include <cstddef>

namespace deintunes::desktop::qt {
namespace {

// A child index carries its feed and episode row in the internal pointer, so an
// index describes a location in the catalogue and never a reference into it.
constexpr quintptr k_child_marker = quintptr(1) << 32;
// The description row below an episode carries one more bit.
constexpr quintptr k_description_marker = quintptr(1) << 33;
constexpr int k_feed_shift = 16;
constexpr quintptr k_row_mask = 0xFFFF;

quintptr child_id(int feed_row, int episode_row) {
    return k_child_marker | (static_cast<quintptr>(feed_row) << k_feed_shift) |
           static_cast<quintptr>(episode_row);
}

quintptr description_id(int feed_row, int episode_row) {
    return k_description_marker | child_id(feed_row, episode_row);
}

} // namespace

PodcastTreeModel::PodcastTreeModel(QObject* parent) : QAbstractItemModel(parent) {}

std::vector<int> PodcastTreeModel::visibleEpisodes(int feed_row) const {
    std::vector<int> rows;
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= feeds_.size()) return rows;
    const auto& episodes = feeds_[static_cast<std::size_t>(feed_row)].episodes;
    rows.reserve(episodes.size());
    // The "unplayed" presentation filters by itself; the tree only when the
    // "Nur ungespielte Folgen" checkbox is on.
    const bool only_unplayed =
        unplayed_only_ || presentation_ == PodcastPresentation::unplayed;
    for (std::size_t index = 0; index < episodes.size(); ++index) {
        if (only_unplayed && podcast_episode_is_listened(episodes[index])) continue;
        rows.push_back(static_cast<int>(index));
    }
    return rows;
}

void PodcastTreeModel::rebuildLatest() {
    latest_.clear();
    for (int feed = 0; feed < static_cast<int>(feeds_.size()); ++feed)
        for (const auto episode : visibleEpisodes(feed)) latest_.emplace_back(feed, episode);
    // Newest first â€” the reference's sort(1, DescendingOrder). Equal stamps keep
    // the catalogue order, which stable_sort guarantees.
    const auto date_of = [this](const std::pair<int, int>& row) {
        return feeds_[static_cast<std::size_t>(row.first)]
            .episodes[static_cast<std::size_t>(row.second)]
            .pub_date;
    };
    std::stable_sort(latest_.begin(), latest_.end(),
                     [&date_of](const auto& left, const auto& right) {
                         return date_of(left) > date_of(right);
                     });
}

QString PodcastTreeModel::description_of(int feed_row, int episode_row) const {
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= feeds_.size()) return {};
    const auto& episodes = feeds_[static_cast<std::size_t>(feed_row)].episodes;
    if (episode_row < 0 || static_cast<std::size_t>(episode_row) >= episodes.size()) return {};
    return podcast_plain_description(episodes[static_cast<std::size_t>(episode_row)].description);
}

bool PodcastTreeModel::has_details(int feed_row, int episode_row) const {
    const auto text = description_of(feed_row, episode_row);
    if (text.isEmpty()) return false;
    // Many feeds repeat the episode title in their notes (the user's library has 287 such
    // episodes). The row shows that text already, and the reference's tooltip promises
    // the *full* notes (podcastTree.py:182), so such an episode gets no expansion.
    const auto* entry = feed(feed_row);
    if (entry == nullptr || episode_row < 0 ||
        static_cast<std::size_t>(episode_row) >= entry->episodes.size())
        return false;
    const auto title = QString::fromStdString(
        entry->episodes[static_cast<std::size_t>(episode_row)].title).simplified();
    return text.simplified().compare(title, Qt::CaseInsensitive) != 0;
}

void PodcastTreeModel::replace(std::vector<PodcastFeed> feeds) {
    beginResetModel();
    feeds_ = std::move(feeds);
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    rebuildLatest();
    endResetModel();
}

void PodcastTreeModel::language(bool english) {
    if (english_ == english) return;
    beginResetModel();
    english_ = english;
    endResetModel();
}

void PodcastTreeModel::presentation(PodcastPresentation mode) {
    if (presentation_ == mode) return;
    beginResetModel();
    presentation_ = mode;
    // "Ungespielt" filters inside visibleEpisodes(), so the flat list has to be
    // rebuilt; the tree's lazy children are rebuilt on the next expand.
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    rebuildLatest();
    endResetModel();
}

void PodcastTreeModel::unplayedOnly(bool only) {
    if (unplayed_only_ == only) return;
    beginResetModel();
    unplayed_only_ = only;
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    rebuildLatest();
    endResetModel();
}

QModelIndex PodcastTreeModel::showIndex(int feed_row) const {
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= feeds_.size()) return {};
    return createIndex(feed_row, 0, static_cast<quintptr>(feed_row));
}

QModelIndex PodcastTreeModel::index(int row, int column, const QModelIndex& parent) const {
    if (row < 0 || column < 0 || column >= columnCount(parent)) return {};
    if (!parent.isValid()) {
        const auto limit = presentation_ == PodcastPresentation::shows
                               ? static_cast<int>(feeds_.size())
                               : static_cast<int>(latest_.size());
        if (row >= limit) return {};
        return createIndex(row, column, static_cast<quintptr>(row));
    }
    if (presentation_ != PodcastPresentation::shows) return {};
    // An episode parent offers its description row once it is materialised.
    const auto parent_id = parent.internalId();
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        if (row != 0) return {};
        if (description_fetched_.count({feed_row, episode_row}) == 0) return {};
        if (description_of(feed_row, episode_row).isEmpty()) return {};
        return createIndex(0, column, description_id(feed_row, episode_row));
    }
    const auto feed_row = static_cast<int>(parent_id);
    const auto episodes = visibleEpisodes(feed_row);
    if (row >= static_cast<int>(episodes.size())) return {};
    return createIndex(row, column,
                       child_id(feed_row, episodes[static_cast<std::size_t>(row)]));
}

QModelIndex PodcastTreeModel::parent(const QModelIndex& index) const {
    if (!index.isValid()) return {};
    const auto id = index.internalId();
    if ((id & k_child_marker) == 0) return {};
    const auto feed_row = static_cast<int>((id >> k_feed_shift) & k_row_mask);
    const auto episode_row = static_cast<int>(id & k_row_mask);
    if ((id & k_description_marker) == 0) return showIndex(feed_row);
    // A description row hangs below its episode, whose view row is its position
    // among the visible episodes.
    const auto episodes = visibleEpisodes(feed_row);
    const auto found = std::find(episodes.begin(), episodes.end(), episode_row);
    if (found == episodes.end()) return {};
    const auto row = static_cast<int>(std::distance(episodes.begin(), found));
    return createIndex(row, 0, child_id(feed_row, episode_row));
}

int PodcastTreeModel::rowCount(const QModelIndex& parent) const {
    if (!parent.isValid())
        return presentation_ == PodcastPresentation::shows ? static_cast<int>(feeds_.size())
                                                          : static_cast<int>(latest_.size());
    if (parent.column() != 0 || presentation_ != PodcastPresentation::shows) return 0;
    const auto parent_id = parent.internalId();
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        if (description_fetched_.count({feed_row, episode_row}) == 0) return 0;
        return has_details(feed_row, episode_row) ? 1 : 0;
    }
    const auto feed_row = static_cast<int>(parent_id);
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= fetched_.size()) return 0;
    if (fetched_[static_cast<std::size_t>(feed_row)] == 0) return 0;
    return static_cast<int>(visibleEpisodes(feed_row).size());
}

int PodcastTreeModel::columnCount(const QModelIndex&) const { return 4; }

bool PodcastTreeModel::hasChildren(const QModelIndex& parent) const {
    if (!parent.isValid())
        return presentation_ == PodcastPresentation::shows ? !feeds_.empty() : !latest_.empty();
    if (presentation_ != PodcastPresentation::shows) return false;
    const auto parent_id = parent.internalId();
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        return has_details(feed_row, episode_row);
    }
    return !visibleEpisodes(static_cast<int>(parent_id)).empty();
}

bool PodcastTreeModel::canFetchMore(const QModelIndex& parent) const {
    if (!parent.isValid() || presentation_ != PodcastPresentation::shows) return false;
    const auto parent_id = parent.internalId();
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        return description_fetched_.count({feed_row, episode_row}) == 0 &&
               has_details(feed_row, episode_row);
    }
    const auto feed_row = static_cast<int>(parent_id);
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= fetched_.size()) return false;
    return fetched_[static_cast<std::size_t>(feed_row)] == 0 &&
           !visibleEpisodes(feed_row).empty();
}

void PodcastTreeModel::fetchMore(const QModelIndex& parent) {
    if (!canFetchMore(parent)) return;
    const auto parent_id = parent.internalId();
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        beginInsertRows(parent, 0, 0);
        description_fetched_.insert({feed_row, episode_row});
        endInsertRows();
        return;
    }
    const auto feed_row = static_cast<int>(parent_id);
    const auto count = static_cast<int>(visibleEpisodes(feed_row).size());
    beginInsertRows(parent, 0, count - 1);
    fetched_[static_cast<std::size_t>(feed_row)] = 1;
    endInsertRows();
}

Qt::ItemFlags PodcastTreeModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) return Qt::NoItemFlags;
    if (location(index).description) return Qt::ItemIsEnabled;
    return QAbstractItemModel::flags(index);
}

PodcastTreeModel::Location PodcastTreeModel::location(const QModelIndex& index) const {
    Location place;
    if (!index.isValid()) return place;
    const auto id = index.internalId();
    if ((id & k_child_marker) != 0) {
        place.feed = static_cast<int>((id >> k_feed_shift) & k_row_mask);
        place.episode = static_cast<int>(id & k_row_mask);
        place.description = (id & k_description_marker) != 0;
        return place;
    }
    const auto row = static_cast<int>(id);
    if (presentation_ == PodcastPresentation::shows) {
        place.feed = row;
        return place;
    }
    if (row < 0 || static_cast<std::size_t>(row) >= latest_.size()) return {};
    place.feed = latest_[static_cast<std::size_t>(row)].first;
    place.episode = latest_[static_cast<std::size_t>(row)].second;
    return place;
}

const PodcastFeed* PodcastTreeModel::feed(int row) const noexcept {
    if (row < 0 || static_cast<std::size_t>(row) >= feeds_.size()) return nullptr;
    return &feeds_[static_cast<std::size_t>(row)];
}

QVariant PodcastTreeModel::headerData(int section, Qt::Orientation orientation,
                                      int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    switch (section) {
    case 0:
        return english_ ? QStringLiteral("Podcast / Episode") : QStringLiteral("Podcast / Folge");
    case 1: return english_ ? QStringLiteral("Date") : QStringLiteral("Datum");
    case 2: return english_ ? QStringLiteral("Duration") : QStringLiteral("Laufzeit");
    case 3: return QStringLiteral("Status");
    default: return {};
    }
}

QVariant PodcastTreeModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid()) return {};
    const auto place = location(index);
    if (place.feed < 0 || static_cast<std::size_t>(place.feed) >= feeds_.size()) return {};
    if (place.description) {
        // The description row spans the whole line and carries no status.
        if (role != Qt::DisplayRole || index.column() != 0) return {};
        return description_of(place.feed, place.episode);
    }
    const auto& feed = feeds_[static_cast<std::size_t>(place.feed)];
    const bool show = place.isShow();
    if (role == Qt::DecorationRole && index.column() == 0)
        return artwork_for ? QVariant::fromValue(artwork_for(feed)) : QVariant{};
    if (!show && role == DescriptionRole) {
        // The notes of an episode row, painted as its second line
        // (podcastShowDelegate.py:52-59).
        return description_of(place.feed, place.episode).simplified();
    }
    if (!show && role == Qt::ToolTipRole && presentation_ == PodcastPresentation::unplayed) {
        // The flat unplayed view cannot expand a description row, so its tooltip
        // carries the complete show notes instead.
        const auto notes = description_of(place.feed, place.episode);
        if (!notes.isEmpty()) return notes;
    }
    if (!show && role == Qt::ToolTipRole && has_details(place.feed, place.episode))
        return english_ ? QStringLiteral("Expand to read the full show notes.")
                        : QStringLiteral("Aufklappen, um die vollständige Inhaltsangabe zu lesen.");

    const PodcastEpisode* episode = nullptr;
    if (!show) {
        if (place.episode < 0 ||
            static_cast<std::size_t>(place.episode) >= feed.episodes.size())
            return {};
        episode = &feed.episodes[static_cast<std::size_t>(place.episode)];
    }

    if (role == ListenedRole) return !show && podcast_episode_is_listened(*episode);
    if (!show && presentation_ == PodcastPresentation::unplayed) {
        // The flat list has no show row above the episode, so the row itself names
        // the show, the date and the length for the card delegate.
        if (role == ShowTitleRole) return QString::fromStdString(feed.title);
        if (role == DateTextRole) return podcast_date_label(episode->pub_date);
        if (role == DurationTextRole)
            return podcast_duration_minutes_label(episode->duration_seconds, english_);
    }
    if (role != Qt::DisplayRole) return {};
    if (show) return index.column() == 0 ? QString::fromStdString(feed.title) : QString{};
    switch (index.column()) {
    case 0: return QString::fromStdString(episode->title);
    case 1: return podcast_date_label(episode->pub_date);
    case 2: return podcast_duration_label(episode->duration_seconds);
    case 3: return podcast_status_label(episode->status, english_);
    default: return {};
    }
}

} // namespace deintunes::desktop::qt

