// SPDX-License-Identifier: MIT
#include "podcast_tree_model.hpp"
#include "podcast_model.hpp"
#include <QUrl>
#include <algorithm>
#include <cstddef>
#include <ctime>
#include <limits>

namespace deintunes::desktop::qt {
namespace {

// A child index carries its feed and episode row in the internal pointer, so an
// index describes a location in the catalogue and never a reference into it.
// Qt row numbers are non-negative ints. Keep all 31 bits for each row so
// episode 65536 cannot set a bit in the feed number.
constexpr quintptr k_child_marker = quintptr(1) << 62;
// The description row below an episode carries one more bit.
constexpr quintptr k_description_marker = quintptr(1) << 63;
constexpr int k_feed_shift = 31;
constexpr quintptr k_row_mask = (quintptr(1) << k_feed_shift) - 1;

quintptr child_id(int feed_row, int episode_row) {
    return k_child_marker | (static_cast<quintptr>(feed_row) << k_feed_shift) |
           static_cast<quintptr>(episode_row);
}

quintptr description_id(int feed_row, int episode_row) {
    return k_description_marker | child_id(feed_row, episode_row);
}

// The episode's file is available: downloaded on this PC or already transferred to the
// device. "Geladene Podcasts" lists exactly these rows, and the play glyph starts them.
bool loaded_episode(const PodcastEpisode& episode) {
    return episode.status == podcast_status_downloaded ||
           episode.status == podcast_status_on_ipod ||
           !episode.downloaded_path.empty();
}

QString show_summary(const PodcastFeed& feed, bool english) {
    qulonglong heard = 0, plays = 0;
    for (const auto& episode : feed.episodes) {
        if (podcast_episode_is_listened(episode)) ++heard;
        plays += episode.play_count;
    }
    if (!heard && !plays) return {};
    const auto count = static_cast<qulonglong>(feed.episodes.size());
    if (english) {
        const auto episodes = count == 1 ? QStringLiteral("1 episode") : QStringLiteral("%1 episodes").arg(count);
        const auto played = plays == 1 ? QStringLiteral("1 play") : QStringLiteral("%1 plays").arg(plays);
        return QStringLiteral(" — %1 · %2 played · %3").arg(episodes).arg(heard).arg(played);
    }
    const auto episodes = count == 1 ? QStringLiteral("1 Folge") : QStringLiteral("%1 Folgen").arg(count);
    return QStringLiteral(" — %1 · %2 gehört · %3× gespielt").arg(episodes).arg(heard).arg(plays);
}

} // namespace

PodcastTreeModel::PodcastTreeModel(QObject* parent) : QAbstractItemModel(parent) {}

void PodcastTreeModel::prepareSearch() {
    episode_terms_.clear();
    if (search_.isEmpty()) return;
    const auto terms = search_.split(' ', Qt::SkipEmptyParts);
    episode_terms_.reserve(feeds_.size());
    for (const auto& show : feeds_) {
        const auto text = QString::fromStdString(show.title + " " + show.author).toCaseFolded();
        auto& remaining = episode_terms_.emplace_back();
        for (const auto& term : terms)
            if (!text.contains(term)) remaining.append(term);
    }
}

bool PodcastTreeModel::matchesEpisode(int feed, int row) const {
    const auto& episodes = feeds_[feed].episodes;
    const auto& episode = episodes[row];
    if ((unplayed_only_ || presentation_ == PodcastPresentation::unplayed) &&
        podcast_episode_is_listened(episode)) return false;
    if (presentation_ == PodcastPresentation::loaded && !loaded_episode(episode)) return false;
    if (episode_terms_.empty() || episode_terms_[feed].isEmpty()) return true;
    auto& titles = search_titles_[feed];
    if (titles.empty()) titles.resize(episodes.size());
    auto& title = titles[row];
    if (title.isNull()) title = QString::fromStdString(episode.title).toCaseFolded();
    for (const auto& term : episode_terms_[feed])
        if (!title.contains(term)) return false;
    return true;
}

const std::vector<int>& PodcastTreeModel::visibleEpisodes(int feed_row) const {
    static const std::vector<int> empty;
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= feeds_.size()) return empty;
    auto& cached = visible_[static_cast<std::size_t>(feed_row)];
    if (cached) return *cached;
    auto& rows = cached.emplace();
    const auto& episodes = feeds_[static_cast<std::size_t>(feed_row)].episodes;
    rows.reserve(episodes.size());
    for (int index = 0; index < static_cast<int>(episodes.size()); ++index)
        if (matchesEpisode(feed_row, index)) rows.push_back(index);
    return rows;
}

void PodcastTreeModel::rebuildShows() {
    visible_shows_.clear();
    if (presentation_ != PodcastPresentation::shows) return;
    for (int row = 0; row < static_cast<int>(feeds_.size()); ++row) {
        if (show_only_ >= 0 && row != show_only_) continue;
        if (!search_.isEmpty() && visibleEpisodes(row).empty()) continue;
        visible_shows_.push_back(row);
    }
}

void PodcastTreeModel::search(const QString& text) {
    const auto next = text.simplified().toCaseFolded();
    if (next == search_) return;
    beginResetModel();
    search_ = next;
    prepareSearch();
    visible_.clear(); visible_.resize(feeds_.size());
    fetched_.assign(feeds_.size(), 0); description_fetched_.clear(); expanded_cards_.clear();
    rebuildShows(); rebuildLatest();
    endResetModel();
}

bool PodcastTreeModel::earlier(EpisodeKey left, EpisodeKey right) const {
    const auto a = feeds_[left.first].episodes[left.second].pub_date;
    const auto b = feeds_[right.first].episodes[right.second].pub_date;
    return a == b ? left < right : a > b;
}

void PodcastTreeModel::rebuildLatest() {
    latest_.clear();
    // A grouped show never reads this flat order. Defer the catalogue-wide sort
    // until a flat presentation actually needs it.
    if (presentation_ == PodcastPresentation::shows) return;
    const auto sorted = [this](EpisodeKey a, EpisodeKey b) { return earlier(a, b); };
    const std::int64_t cutoff = presentation_ == PodcastPresentation::latest && latest_days_ > 0
        ? std::time(nullptr) - latest_days_ * 86400LL : std::numeric_limits<std::int64_t>::min();
    if (!indexed_since_ || *indexed_since_ > cutoff) {
        // A small download list should not require sorting the whole catalogue.
        if (presentation_ == PodcastPresentation::loaded) {
            for (int feed = 0; feed < static_cast<int>(feeds_.size()); ++feed)
                for (const auto episode : visibleEpisodes(feed)) latest_.emplace_back(feed, episode);
            std::sort(latest_.begin(), latest_.end(), sorted);
            return;
        }
        chronological_.clear();
        for (int feed = 0; feed < static_cast<int>(feeds_.size()); ++feed) {
            const auto& episodes = feeds_[feed].episodes;
            for (int row = 0; row < static_cast<int>(episodes.size()); ++row)
                if (episodes[row].pub_date >= cutoff) chronological_.emplace_back(feed, row);
        }
        std::sort(chronological_.begin(), chronological_.end(), sorted);
        indexed_since_ = cutoff;
    }
    for (const auto& [feed, row] : chronological_) {
        if (feeds_[feed].episodes[row].pub_date < cutoff) break;
        if (matchesEpisode(feed, row)) latest_.emplace_back(feed, row);
    }
}

const QString& PodcastTreeModel::plainDescription(int feed_row, int episode_row) const {
    static const QString kEmpty;
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= plain_.size()) return kEmpty;
    const auto& episodes = feeds_[feed_row].episodes;
    if (episode_row < 0 || static_cast<std::size_t>(episode_row) >= episodes.size() ||
        episodes[episode_row].description.empty()) return kEmpty;
    auto& row = plain_[static_cast<std::size_t>(feed_row)];
    if (row.empty()) row.resize(episodes.size());
    auto& entry = row[static_cast<std::size_t>(episode_row)];
    if (!entry) {
        const auto& episode = episodes[episode_row];
        auto& notes = entry.emplace();
        notes.text = podcast_plain_description(episode.description);
        // A feed repeating the title offers no extra detail. Compare only
        // once, rather than scanning long notes on every hasChildren() call.
        notes.has_details = !notes.text.isEmpty() &&
            notes.text.compare(QString::fromStdString(episode.title).simplified(), Qt::CaseInsensitive) != 0;
    }
    return entry->text;
}

bool PodcastTreeModel::has_details(int feed_row, int episode_row) const {
    return !plainDescription(feed_row, episode_row).isEmpty() && plain_[feed_row][episode_row]->has_details;
}

void PodcastTreeModel::replace(std::vector<PodcastFeed> feeds) {
    beginResetModel();
    feeds_ = std::move(feeds);
    indexed_since_.reset();
    chronological_.clear();
    search_titles_.clear();
    search_titles_.resize(feeds_.size());
    prepareSearch();
    summaries_.assign(feeds_.size(), std::nullopt);
    visible_.clear(); visible_.resize(feeds_.size());
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    clearCardExpansion();
    // A different catalogue has different rows: the running download belongs to none of
    // them any more.
    transfers_.clear();
    // One row of note slots per feed; the text is converted on first use, so a
    // catalogue reload does not pay for descriptions nobody looks at.
    plain_.clear();
    plain_.resize(feeds_.size());
    rebuildShows(); rebuildLatest();
    endResetModel();
}

void PodcastTreeModel::language(bool english) {
    if (english_ == english) return;
    beginResetModel();
    english_ = english;
    summaries_.assign(feeds_.size(), std::nullopt);
    endResetModel();
}

void PodcastTreeModel::presentation(PodcastPresentation mode) {
    if (presentation_ == mode) return;
    beginResetModel();
    presentation_ = mode;
    visible_.clear(); visible_.resize(feeds_.size());
    // "Ungespielt" filters inside visibleEpisodes(), so the flat list has to be
    // rebuilt; the tree's lazy children are rebuilt on the next expand.
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    expanded_cards_.clear();
    rebuildShows(); rebuildLatest();
    endResetModel();
}

void PodcastTreeModel::unplayedOnly(bool only) {
    if (unplayed_only_ == only) return;
    beginResetModel();
    unplayed_only_ = only;
    visible_.clear(); visible_.resize(feeds_.size());
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    expanded_cards_.clear();
    rebuildShows(); rebuildLatest();
    endResetModel();
}

void PodcastTreeModel::showOnly(int feed_row) {
    const auto next = feed_row >= 0 && static_cast<std::size_t>(feed_row) < feeds_.size()
                          ? feed_row
                          : -1;
    if (show_only_ == next) return;
    if (presentation_ != PodcastPresentation::shows) {
        show_only_ = next;
        return;
    }
    beginResetModel();
    show_only_ = next;
    rebuildShows();
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    expanded_cards_.clear();
    endResetModel();
}

void PodcastTreeModel::episodeLimit(int limit) {
    const auto next = std::max(0, limit);
    if (episode_limit_ == next) return;
    beginResetModel();
    episode_limit_ = next;
    // The next expand materialises the new page size.
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    endResetModel();
}

void PodcastTreeModel::latestDays(int days) {
    const auto next = std::max(0, days);
    if (latest_days_ == next) return;
    if (presentation_ != PodcastPresentation::latest) {
        latest_days_ = next;
        return;
    }
    beginResetModel();
    latest_days_ = next;
    fetched_.assign(feeds_.size(), 0);
    description_fetched_.clear();
    rebuildLatest();
    endResetModel();
}

int PodcastTreeModel::visibleCount(int feed_row) const {
    return static_cast<int>(visibleEpisodes(feed_row).size());
}

int PodcastTreeModel::fetchedCount(int feed_row) const {
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= fetched_.size()) return 0;
    return fetched_[static_cast<std::size_t>(feed_row)];
}

void PodcastTreeModel::fetchAll(int feed_row) {
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= feeds_.size()) return;
    const auto total = static_cast<int>(visibleEpisodes(feed_row).size());
    const auto current = fetched_[static_cast<std::size_t>(feed_row)];
    if (current >= total) return;
    const auto parent = showIndex(feed_row);
    if (!parent.isValid()) return;
    beginInsertRows(parent, current, total - 1);
    fetched_[static_cast<std::size_t>(feed_row)] = total;
    endInsertRows();
}

QModelIndex PodcastTreeModel::showIndex(int feed_row) const {
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= feeds_.size()) return {};
    const auto found = std::lower_bound(visible_shows_.begin(), visible_shows_.end(), feed_row);
    if (found == visible_shows_.end() || *found != feed_row) return {};
    return createIndex(static_cast<int>(found - visible_shows_.begin()), 0, static_cast<quintptr>(feed_row));
}

QModelIndex PodcastTreeModel::index(int row, int column, const QModelIndex& parent) const {
    if (row < 0 || column < 0 || column >= columnCount(parent)) return {};
    if (!parent.isValid()) {
        if (presentation_ == PodcastPresentation::shows) {
            // A single selected show is the only root row; its id still names the feed.
            const auto limit = static_cast<int>(visible_shows_.size());
            if (row >= limit) return {};
            return createIndex(row, column,
                               static_cast<quintptr>(visible_shows_[static_cast<std::size_t>(row)]));
        }
        if (row >= static_cast<int>(latest_.size())) return {};
        return createIndex(row, column, static_cast<quintptr>(row));
    }
    if (parent.column() != 0 || presentation_ != PodcastPresentation::shows) return {};
    // An episode parent offers its description row once it is materialised.
    const auto parent_id = parent.internalId();
    if (parent_id & k_description_marker) return {};
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        if (row != 0) return {};
        if (description_fetched_.count({feed_row, episode_row}) == 0) return {};
        if (plainDescription(feed_row, episode_row).isEmpty()) return {};
        return createIndex(0, column, description_id(feed_row, episode_row));
    }
    const auto feed_row = static_cast<int>(parent_id);
    const auto& episodes = visibleEpisodes(feed_row);
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= fetched_.size()) return {};
    const auto materialised = static_cast<std::size_t>(
        std::clamp(fetched_[static_cast<std::size_t>(feed_row)], 0,
                   static_cast<int>(episodes.size())));
    if (static_cast<std::size_t>(row) >= materialised) return {};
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
    const auto& episodes = visibleEpisodes(feed_row);
    const auto found = std::lower_bound(episodes.begin(), episodes.end(), episode_row);
    if (found == episodes.end() || *found != episode_row) return {};
    const auto row = static_cast<int>(std::distance(episodes.begin(), found));
    return createIndex(row, 0, child_id(feed_row, episode_row));
}

int PodcastTreeModel::rowCount(const QModelIndex& parent) const {
    if (!parent.isValid())
        return presentation_ == PodcastPresentation::shows
                   ? static_cast<int>(visible_shows_.size())
                   : static_cast<int>(latest_.size());
    if (parent.column() != 0 || presentation_ != PodcastPresentation::shows) return 0;
    const auto parent_id = parent.internalId();
    if (parent_id & k_description_marker) return 0;
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        if (description_fetched_.count({feed_row, episode_row}) == 0) return 0;
        return has_details(feed_row, episode_row) ? 1 : 0;
    }
    const auto feed_row = static_cast<int>(parent_id);
    if (feed_row < 0 || static_cast<std::size_t>(feed_row) >= fetched_.size()) return 0;
    // Only the materialised page is a row: the rest arrives with "mehr"/"alle Folgen".
    return std::min(fetched_[static_cast<std::size_t>(feed_row)],
                    static_cast<int>(visibleEpisodes(feed_row).size()));
}

int PodcastTreeModel::columnCount(const QModelIndex&) const { return 4; }

bool PodcastTreeModel::hasChildren(const QModelIndex& parent) const {
    if (!parent.isValid())
        return presentation_ == PodcastPresentation::shows ? !visible_shows_.empty() : !latest_.empty();
    if (parent.column() != 0 || presentation_ != PodcastPresentation::shows) return false;
    const auto parent_id = parent.internalId();
    if (parent_id & k_description_marker) return false;
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        return has_details(feed_row, episode_row);
    }
    return !visibleEpisodes(static_cast<int>(parent_id)).empty();
}

bool PodcastTreeModel::canFetchMore(const QModelIndex& parent) const {
    if (!parent.isValid() || parent.column() != 0 || presentation_ != PodcastPresentation::shows) return false;
    const auto parent_id = parent.internalId();
    if (parent_id & k_description_marker) return false;
    if ((parent_id & k_child_marker) != 0) {
        const auto feed_row = static_cast<int>((parent_id >> k_feed_shift) & k_row_mask);
        const auto episode_row = static_cast<int>(parent_id & k_row_mask);
        return description_fetched_.count({feed_row, episode_row}) == 0 &&
               has_details(feed_row, episode_row);
    }
    const auto feed_row = static_cast<int>(parent_id);
    if (feed_row == show_only_ || feed_row < 0 ||
        static_cast<std::size_t>(feed_row) >= fetched_.size()) return false;
    return fetched_[static_cast<std::size_t>(feed_row)] <
           static_cast<int>(visibleEpisodes(feed_row).size());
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
    fetchEpisodePage(static_cast<int>(parent_id));
}

void PodcastTreeModel::fetchEpisodePage(int feed_row) {
    const auto parent = showIndex(feed_row);
    if (!parent.isValid()) return;
    const auto total = static_cast<int>(visibleEpisodes(feed_row).size());
    const auto current = fetched_[static_cast<std::size_t>(feed_row)];
    if (current >= total) return;
    // "mehr laden" adds the next page; episodeLimit(0) loads everything at once.
    const auto next = episode_limit_ > 0 ? std::min(total, current + episode_limit_) : total;
    beginInsertRows(parent, current, next - 1);
    fetched_[static_cast<std::size_t>(feed_row)] = next;
    endInsertRows();
}

Qt::ItemFlags PodcastTreeModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) return Qt::NoItemFlags;
    const auto place = location(index);
    if (place.description) return Qt::ItemIsEnabled;
    auto flags = QAbstractItemModel::flags(index);
    const auto* show = feed(place.feed);
    if (show && place.episode >= 0 && static_cast<std::size_t>(place.episode) < show->episodes.size() &&
        !show->episodes[static_cast<std::size_t>(place.episode)].downloaded_path.empty())
        flags |= Qt::ItemIsDragEnabled;
    return flags;
}

QStringList PodcastTreeModel::mimeTypes() const { return {QStringLiteral("text/uri-list")}; }
QMimeData* PodcastTreeModel::mimeData(const QModelIndexList& indexes) const {
    std::vector<PodcastEpisodeDrag::Item> episodes;
    std::set<std::pair<int, int>> seen;
    QList<QUrl> urls;
    for (const auto& index : indexes) {
        if (!(flags(index) & Qt::ItemIsDragEnabled)) continue;
        const auto place = location(index);
        if (!seen.emplace(place.feed, place.episode).second) continue;
        const auto& show = *feed(place.feed);
        const auto& episode = show.episodes[static_cast<std::size_t>(place.episode)];
        episodes.push_back({place, show.feed_url, episode.guid, episode.downloaded_path});
        urls.append(QUrl::fromLocalFile(QString::fromStdString(episode.downloaded_path)));
    }
    if (episodes.empty()) return nullptr;
    auto* mime = new PodcastEpisodeDrag;
    mime->episodes = std::move(episodes);
    mime->setUrls(urls);
    return mime;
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
        if (role == DetailRole) return true;
        if (role == ExpandedRole) return detailExpanded(place.feed, place.episode);
        // The description row spans the whole line and carries no status.
        if (role != Qt::DisplayRole || index.column() != 0) return {};
        return plainDescription(place.feed, place.episode);
    }
    const auto& feed = feeds_[static_cast<std::size_t>(place.feed)];
    const bool show = place.isShow();
    if (role == Qt::DecorationRole && index.column() == 0)
        return artwork_for ? QVariant::fromValue(artwork_for(feed)) : QVariant{};
    if (!show && role == DescriptionRole) {
        // The notes of an episode row, painted as its second line
        // (podcastShowDelegate.py:52-59).
        return plainDescription(place.feed, place.episode);
    }
    // The flat presentations ("Neueste Podcasts", "Ungespielt", "Geladene
    // Podcasts") have no show row above the episode, so the episode row itself
    // is the card: show title over episode title, two elided preview lines,
    // tap to expand. There is no hover popup anywhere on the device page.
    if (role == Qt::ToolTipRole) return {};
    const PodcastEpisode* episode = nullptr;
    if (!show) {
        if (place.episode < 0 ||
            static_cast<std::size_t>(place.episode) >= feed.episodes.size())
            return {};
        episode = &feed.episodes[static_cast<std::size_t>(place.episode)];
    }

    if (role == ListenedRole) return !show && podcast_episode_is_listened(*episode);
    if (!show && role == ProgressRole) {
        const auto it = transfers_.find({place.feed, place.episode});
        return it == transfers_.end() ? -1 : it->second;
    }
    // "Ungespielt", "Geladene Podcasts" and "Neueste Podcasts" are card lists: the
    // row names its show on top, then the episode, then two elided preview
    // lines; a tap expands the full notes. Only the grouped "Podcastreihen"
    // keep the table rows (its columns carry the date).
    const bool cards = presentation_ != PodcastPresentation::shows;
    if (!show && cards) {
        // The flat list has no show row above the episode, so the row itself names
        // the show, the date and the length for the card delegate.
        if (role == ShowTitleRole) return QString::fromStdString(feed.title);
        const bool latest = presentation_ == PodcastPresentation::latest;
        if (role == DateTextRole) return podcast_date_label(episode->pub_date, english_, latest);
        if (role == DurationTextRole)
            return duration_minutes_label(episode->duration_seconds, english_);
        if (role == ExpandedRole) return cardExpanded(place.feed, place.episode);
        if (role == PlayableRole) return !episode->downloaded_path.empty();
        if (role == DownloadableRole) return feed.subscribed && podcast_episode_can_download(*episode);
    }
    if (role != Qt::DisplayRole && role != ShowSummaryRole && role != PlayCountRole)
        return {};
    if (show) {
        if (role == ShowSummaryRole && index.column() == 0 && !feed.title.empty()) {
            auto& summary = summaries_[place.feed];
            if (!summary) summary = show_summary(feed, english_);
            if (!summary->isEmpty()) return *summary;
        }
        if (role != Qt::DisplayRole) return {};
        return index.column() == 0 ? QString::fromStdString(feed.title) : QString{};
    }
    // Geraete-Folge: Playcount des iPods als eigene Rolle (" · 2x gehoert");
    // der Titel bleibt plain.
    if (role == PlayCountRole && index.column() == 0 && episode->play_count > 0)
        return english_ ? (episode->play_count == 1 ? QStringLiteral(" · 1 play")
                                                   : QStringLiteral(" · %1 plays").arg(episode->play_count))
                        : QStringLiteral(" · %1× gehört").arg(episode->play_count);
    if (role != Qt::DisplayRole) return {};
    switch (index.column()) {
    case 0: return QString::fromStdString(episode->title);
    case 1: return podcast_date_label(episode->pub_date, english_);
    case 2: return podcast_duration_label(episode->duration_seconds);
    case 3:
        if (const auto it = transfers_.find({place.feed, place.episode}); it != transfers_.end()) {
            if (it->second == -3) return english_ ? QStringLiteral("Queued") : QStringLiteral("Wartet");
            if (it->second == -2) return english_ ? QStringLiteral("Loading…") : QStringLiteral("Lädt…");
            return QStringLiteral("%1 %").arg(it->second / 10);
        }
        return podcast_status_label(episode->status, english_);
    default: return {};
    }
}

bool PodcastTreeModel::cardExpanded(int feed_row, int episode_row) const {
    return expanded_cards_.count({feed_row, episode_row}) > 0;
}

bool PodcastTreeModel::detailExpanded(int feed_row, int episode_row) const {
    return expanded_details_.count({feed_row, episode_row}) > 0;
}

void PodcastTreeModel::toggleCardExpanded(const QModelIndex& index) {
    if (!index.isValid()) return;
    const auto place = location(index);
    if (place.feed < 0 || place.episode < 0) return;
    const std::pair<int, int> key{place.feed, place.episode};
    // A description row keeps its own state; the card of the same episode in a flat list
    // stays as it was.
    auto& expanded = place.description ? expanded_details_ : expanded_cards_;
    if (expanded.erase(key) == 0) expanded.insert(key);
    // The row's own height changed, so the delegate's sizeHint has to be asked again.
    const auto changed = index.sibling(index.row(), 0);
    if (changed.isValid()) emit dataChanged(changed, changed, {ExpandedRole});
}

void PodcastTreeModel::clearCardExpansion() {
    expanded_cards_.clear();
    expanded_details_.clear();
}

void PodcastTreeModel::setTransferProgress(int feed, int episode, int per_mille, const PodcastEpisode* result) {
    if (feed < 0 || episode < 0) {
        transfers_.clear();
        return;
    }
    if (feed >= static_cast<int>(feeds_.size()) ||
        episode >= static_cast<int>(feeds_[feed].episodes.size())) return;
    const EpisodeKey key{feed, episode};
    if (per_mille == -1) {
        if (!transfers_.erase(key) && !result) return;
    } else {
        const auto it = transfers_.find(key);
        if (it != transfers_.end() && it->second == per_mille && !result) return;
        transfers_[key] = per_mille;
        // Queuing a large selection invalidates the viewport once in the window.
        if (per_mille == -3 && !result) return;
    }
    bool loaded_changed = false;
    if (result) {
        auto& current = feeds_[feed].episodes[episode];
        const bool title_changed = current.title != result->title;
        const bool date_changed = current.pub_date != result->pub_date;
        const bool heard_changed = podcast_episode_is_listened(current) != podcast_episode_is_listened(*result);
        const bool summary_changed = heard_changed || current.play_count != result->play_count;
        loaded_changed = presentation_ == PodcastPresentation::loaded &&
                         loaded_episode(current) != loaded_episode(*result);
        const bool reset = (title_changed && !search_.isEmpty()) ||
                           (date_changed && presentation_ != PodcastPresentation::shows) ||
                           (heard_changed && (unplayed_only_ || presentation_ == PodcastPresentation::unplayed));
        if (reset) beginResetModel();
        if (date_changed) indexed_since_.reset();
        if (title_changed && !search_titles_[feed].empty()) search_titles_[feed][episode] = QString{};
        if ((title_changed || current.description != result->description) && !plain_[feed].empty())
            plain_[feed][episode].reset();
        if (summary_changed) summaries_[feed].reset();
        current = *result;
        if (reset || loaded_changed) visible_[feed].reset();
        if (reset) {
            rebuildShows();
            rebuildLatest();
            endResetModel();
            return;
        }
        if (summary_changed) {
            const auto show = showIndex(feed);
            if (show.isValid()) emit dataChanged(show, show, {ShowSummaryRole});
        }
    }
    // Both indexes have a defined order. A progress tick can update twenty
    // rows, so find each position without walking the catalogue each time.
    QModelIndex parent;
    int row;
    if (presentation_ == PodcastPresentation::shows) {
        parent = showIndex(feed);
        if (!parent.isValid()) return;
        const auto& visible = visibleEpisodes(feed);
        const auto pos = std::lower_bound(visible.begin(), visible.end(), episode);
        if (pos == visible.end() || *pos != episode) return;
        row = static_cast<int>(pos - visible.begin());
    } else {
        const auto pos = std::lower_bound(latest_.begin(), latest_.end(), key,
            [this](EpisodeKey a, EpisodeKey b) { return earlier(a, b); });
        row = static_cast<int>(pos - latest_.begin());
        const bool present = pos != latest_.end() && *pos == key;
        if (loaded_changed) {
            if (!present && matchesEpisode(feed, episode)) {
                beginInsertRows({}, row, row);
                latest_.insert(pos, key);
                endInsertRows();
            } else if (present && !matchesEpisode(feed, episode)) {
                beginRemoveRows({}, row, row);
                latest_.erase(pos);
                endRemoveRows();
            }
            return;
        }
        if (!present) return;
    }
    if (row < rowCount(parent))
        emit dataChanged(index(row, 0, parent), index(row, columnCount(parent) - 1, parent));
}

} // namespace deintunes::desktop::qt

