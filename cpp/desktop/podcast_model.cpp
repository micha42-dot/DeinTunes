// SPDX-License-Identifier: MIT
#include "podcast_model.hpp"
#include <QDateTime>
#include <QStringList>
#include <QTimeZone>
#include <utility>

namespace deintunes::desktop::qt {
namespace {

QString text_of(const std::string& value) {
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

bool counted_for_badge(const PodcastEpisode& episode, PodcastBadge mode) {
    return mode == PodcastBadge::notTransferred ? episode.ipod_db_track_id == 0
                                               : !podcast_episode_is_listened(episode);
}

QString badge_text(int count, PodcastBadge mode, bool english) {
    if (mode == PodcastBadge::notTransferred)
        return english ? QStringLiteral("%1 not on this iPod").arg(count)
                       : QStringLiteral("%1 noch nicht auf diesem iPod").arg(count);
    return english ? QStringLiteral("%1 unplayed episodes").arg(count)
                   : QStringLiteral("%1 ungehörte Folgen").arg(count);
}

} // namespace

QString podcast_status_label(const std::string& status, bool english) {
    if (status == podcast_status_not_downloaded) return english ? QStringLiteral("not downloaded") : QStringLiteral("nicht geladen");
    if (status == podcast_status_downloading) return english ? QStringLiteral("downloading") : QStringLiteral("wird geladen");
    if (status == podcast_status_downloaded) return english ? QStringLiteral("downloaded") : QStringLiteral("geladen");
    if (status == podcast_status_on_ipod) return english ? QStringLiteral("on iPod") : QStringLiteral("auf dem iPod");
    return text_of(status);
}

QString podcast_date_label(std::int64_t unix_seconds, bool english, bool relative) {
    if (unix_seconds <= 0) return {};
    const auto stamp = QDateTime::fromSecsSinceEpoch(unix_seconds, QTimeZone::UTC);
    const auto date = relative ? stamp.toLocalTime().date() : stamp.date();
    if (relative) {
        const auto age = date.daysTo(QDate::currentDate());
        if (age == 0) return english ? QStringLiteral("Today") : QStringLiteral("Heute");
        if (age == 1) return english ? QStringLiteral("Yesterday") : QStringLiteral("Gestern");
    }
    return date.toString(english ? QStringLiteral("d MMM yyyy") : QStringLiteral("dd.MM.yyyy"));
}

QString podcast_plain_description(const std::string& html) {
    // A feed description is small HTML: drop the tags, decode the entities that
    // actually appear and collapse the whitespace (podcasts/text.py).
    const auto raw = QString::fromStdString(html);
    if (html.find_first_of("<>&") == std::string::npos) return raw.simplified();
    QString text;
    text.reserve(raw.size());
    bool in_tag = false;
    for (const auto character : raw) {
        if (character == QLatin1Char('<')) {
            in_tag = true;
            continue;
        }
        if (character == QLatin1Char('>')) {
            in_tag = false;
            // A tag becomes a space so "<p>a</p><p>b</p>" does not glue together.
            text.append(QLatin1Char(' '));
            continue;
        }
        if (!in_tag) text.append(character);
    }
    text.replace(QLatin1String("&amp;"), QLatin1String("&"));
    text.replace(QLatin1String("&lt;"), QLatin1String("<"));
    text.replace(QLatin1String("&gt;"), QLatin1String(">"));
    text.replace(QLatin1String("&quot;"), QLatin1String("\""));
    text.replace(QLatin1String("&apos;"), QLatin1String("'"));
    text.replace(QLatin1String("&#39;"), QLatin1String("'"));
    text.replace(QLatin1String("&nbsp;"), QLatin1String(" "));
    return text.simplified();
}

QString podcast_duration_label(std::uint32_t seconds) {
    if (seconds == 0) return {};
    const auto hours = seconds / 3600, minutes = (seconds % 3600) / 60, rest = seconds % 60;
    if (hours) return QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(rest, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(minutes).arg(rest, 2, 10, QLatin1Char('0'));
}

QString duration_minutes_label(std::uint64_t seconds, bool english) {
    if (seconds == 0) return {};
    // Whole minutes, rounded to the nearest one; a very short episode stays 1.
    auto total_minutes = seconds / 60 + (seconds % 60 >= 30);
    if (total_minutes == 0) total_minutes = 1;
    const auto hours = total_minutes / 60, minutes = total_minutes % 60;
    if (hours)
        return english ? QStringLiteral("%1 hr %2 min").arg(hours).arg(minutes)
                       : QStringLiteral("%1 Std. %2 Min.").arg(hours).arg(minutes);
    return english ? QStringLiteral("%1 min").arg(total_minutes)
                   : QStringLiteral("%1 Min.").arg(total_minutes);
}

bool podcast_episode_is_listened(const PodcastEpisode& episode) {
    // podcastBrowser.py:_episode_is_listened: the explicit mark wins, then a play
    // count or a last-played stamp.
    if (episode.listened_override) return *episode.listened_override;
    return episode.play_count > 0 || episode.last_played > 0;
}

bool podcast_episode_can_download(const PodcastEpisode& episode) {
    return !episode.audio_url.empty() && episode.downloaded_path.empty() &&
           episode.status != podcast_status_downloading;
}

int podcast_feed_badge_count(const PodcastFeed& feed, PodcastBadge mode) {
    // localPodcastBrowser.py:581-585: unheard episodes, or episodes without a
    // device track id.
    int count = 0;
    for (const auto& episode : feed.episodes)
        if (counted_for_badge(episode, mode)) ++count;
    return count;
}

QString podcast_feed_badge_label(const PodcastFeed& feed, PodcastBadge mode, bool english) {
    return badge_text(podcast_feed_badge_count(feed, mode), mode, english);
}

PodcastFeedModel::PodcastFeedModel(QObject* parent) : QAbstractTableModel(parent) {}

int PodcastFeedModel::rowCount(const QModelIndex& parent) const {
    return !parent.isValid() ? static_cast<int>(feeds_.size()) : 0;
}

int PodcastFeedModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : 5; }

QVariant PodcastFeedModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(feeds_.size())) return {};
    const auto& feed = feeds_[static_cast<std::size_t>(index.row())];
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case 0: return text_of(feed.title);
        case 1: return text_of(feed.author);
        case 2: return static_cast<qulonglong>(feed.episodes.size());
        case 3: {
            // The stored per-feed settings, exactly as they are on the device.
            auto summary = QStringLiteral("%1 · %2").arg(feed.episode_slots).arg(text_of(feed.fill_mode));
            if (feed.clear_when_listened) summary += QStringLiteral(" · ") + (english_ ? QStringLiteral("after listening") : QStringLiteral("nach Hören"));
            return summary;
        }
        case 4: {
            auto& count = badge_counts_[index.row()];
            if (count < 0) count = podcast_feed_badge_count(feed, badge_);
            return badge_text(count, badge_, english_);
        }
        default: return {};
        }
    }
    if (role == Qt::DecorationRole && index.column() == 0)
        return artwork_for ? QVariant::fromValue(artwork_for(feed)) : QVariant{};
    if (role == Qt::ToolTipRole) {
        auto tip = text_of(feed.feed_url);
        if (!feed.artwork_url.empty()) tip += QLatin1Char('\n') + text_of(feed.artwork_url);
        return tip;
    }
    return {};
}

QVariant PodcastFeedModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    // The last column names whatever the badge counts (localPodcastBrowser.py:576-589).
    const auto badge_de = badge_ == PodcastBadge::notTransferred ? QStringLiteral("Auf dem iPod")
                                                                 : QStringLiteral("Ungehört");
    const auto badge_en = badge_ == PodcastBadge::notTransferred ? QStringLiteral("On this iPod")
                                                                 : QStringLiteral("Unplayed");
    const QStringList german{QStringLiteral("Sendung"), QStringLiteral("Autor"), QStringLiteral("Folgen"),
                             QStringLiteral("Ablage"), badge_de};
    const QStringList english{QStringLiteral("Show"), QStringLiteral("Author"), QStringLiteral("Episodes"),
                              QStringLiteral("Sync"), badge_en};
    const auto& labels = english_ ? english : german;
    return section >= 0 && section < labels.size() ? labels.at(section) : QVariant{};
}

void PodcastFeedModel::badgeMode(PodcastBadge mode) {
    if (badge_ == mode) return;
    beginResetModel();
    badge_ = mode;
    badge_counts_.assign(feeds_.size(), -1);
    endResetModel();
}

void PodcastFeedModel::replace(std::vector<PodcastFeed> feeds) {
    beginResetModel();
    feeds_ = std::move(feeds);
    badge_counts_.assign(feeds_.size(), -1);
    endResetModel();
}

void PodcastFeedModel::language(bool english) {
    if (english_ == english) return;
    beginResetModel();
    english_ = english;
    endResetModel();
}

void PodcastFeedModel::updateEpisode(int feed_row, int row, const PodcastEpisode& episode) {
    auto& previous = feeds_.at(feed_row).episodes.at(row);
    auto& count = badge_counts_[feed_row];
    if (count >= 0)
        count += counted_for_badge(episode, badge_) - counted_for_badge(previous, badge_);
    previous = episode;
    emit dataChanged(index(feed_row, 0), index(feed_row, columnCount() - 1));
}

const PodcastFeed* PodcastFeedModel::feed(int row) const {
    if (row < 0 || row >= static_cast<int>(feeds_.size())) return nullptr;
    return &feeds_[static_cast<std::size_t>(row)];
}

PodcastEpisodeModel::PodcastEpisodeModel(QObject* parent) : QAbstractTableModel(parent) {}

int PodcastEpisodeModel::rowCount(const QModelIndex& parent) const {
    return !parent.isValid() ? static_cast<int>(episodes_.size()) : 0;
}

int PodcastEpisodeModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : 4; }

QVariant PodcastEpisodeModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(episodes_.size())) return {};
    const auto& episode = episodes_[static_cast<std::size_t>(index.row())];
    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case 0: return text_of(episode.title.empty() ? episode.guid : episode.title);
        case 1: return podcast_date_label(episode.pub_date, english_);
        case 2: return podcast_duration_label(episode.duration_seconds);
        case 3: return podcast_status_label(episode.status, english_);
        default: return {};
        }
    }
    if (role == PodcastEpisodeModel::ListenedRole) return podcast_episode_is_listened(episode);
    if (role == PodcastEpisodeModel::PublishedRole) return static_cast<qlonglong>(episode.pub_date);
    if (role == Qt::ToolTipRole) {
        auto tip = text_of(episode.audio_url);
        if (!episode.downloaded_path.empty()) tip += QLatin1Char('\n') + text_of(episode.downloaded_path);
        return tip;
    }
    return {};
}

QVariant PodcastEpisodeModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    const QStringList german{QStringLiteral("Folge"), QStringLiteral("Datum"), QStringLiteral("Dauer"), QStringLiteral("Status")};
    const QStringList english{QStringLiteral("Episode"), QStringLiteral("Date"), QStringLiteral("Length"), QStringLiteral("Status")};
    const auto& labels = english_ ? english : german;
    return section >= 0 && section < labels.size() ? labels.at(section) : QVariant{};
}

void PodcastEpisodeModel::replace(std::vector<PodcastEpisode> episodes) {
    beginResetModel();
    episodes_ = std::move(episodes);
    endResetModel();
}

void PodcastEpisodeModel::language(bool english) {
    if (english_ == english) return;
    beginResetModel();
    english_ = english;
    endResetModel();
}

const PodcastEpisode* PodcastEpisodeModel::episode(int row) const {
    if (row < 0 || row >= static_cast<int>(episodes_.size())) return nullptr;
    return &episodes_[static_cast<std::size_t>(row)];
}

PodcastEpisodeFilter::PodcastEpisodeFilter(QObject* parent) : QSortFilterProxyModel(parent) {}

void PodcastEpisodeFilter::unplayedOnly(bool only) {
    if (unplayed_only_ == only) return;
    // Rows appear and disappear without the source model changing
    // (QSortFilterProxyModel::beginFilterChange/endFilterChange, Qt 6.9+).
    beginFilterChange();
    unplayed_only_ = only;
    endFilterChange(Direction::Rows);
}

bool PodcastEpisodeFilter::filterAcceptsRow(int source_row, const QModelIndex& source_parent) const {
    if (!unplayed_only_) return true;
    if (source_parent.isValid() || !sourceModel()) return true;
    const auto index = sourceModel()->index(source_row, 0, source_parent);
    // The model answers ListenedRole; anything else (a broken source) stays visible
    // instead of hiding rows silently.
    const auto value = sourceModel()->data(index, PodcastEpisodeModel::ListenedRole);
    return !value.isValid() || !value.toBool();
}

bool PodcastEpisodeFilter::lessThan(const QModelIndex& left, const QModelIndex& right) const {
    if (left.column() == 1 && right.column() == 1)
        return left.data(PodcastEpisodeModel::PublishedRole).toLongLong() <
               right.data(PodcastEpisodeModel::PublishedRole).toLongLong();
    return QSortFilterProxyModel::lessThan(left, right);
}

} // namespace deintunes::desktop::qt
