// SPDX-License-Identifier: MIT
// Table models for the podcast catalogue of the open device.
#pragma once
#include "podcast_feed.hpp"
#include <QAbstractTableModel>
#include <QIcon>
#include <QSortFilterProxyModel>
#include <QString>
#include <functional>
#include <vector>

namespace deintunes::desktop::qt {

// Localized episode status; unknown values are shown verbatim.
QString podcast_status_label(const std::string& status, bool english);
// Human-readable publication date in the UI language; no date stays empty.
QString podcast_date_label(std::int64_t unix_seconds, bool english = false, bool relative = false);
// The text of a feed description: tags removed, the usual entities decoded and
// whitespace collapsed (podcasts/text.py:description_text).
QString podcast_plain_description(const std::string& html);
// "12:34" or "1:02:03" for a duration, empty when it carries none.
QString podcast_duration_label(std::uint32_t seconds);
// "35 Min." or "1 Std. 43 Min." ("35 min" / "1 hr 43 min") for the card rows of the
// flat unplayed view, which show the length the way the reference's list does.
QString duration_minutes_label(std::uint64_t seconds, bool english);
// podcastBrowser.py:_episode_is_listened: an explicit mark wins, otherwise a
// play count or a last-played stamp means "listened".
bool podcast_episode_is_listened(const PodcastEpisode& episode);
bool podcast_episode_can_download(const PodcastEpisode& episode);

// Counter of a podcast row (localPodcastBrowser.py:576-589, :581): the reference
// offers "unheard episodes" and "not yet on this iPod".
enum class PodcastBadge { unplayed, notTransferred };
// Number the badge shows for one subscription.
int podcast_feed_badge_count(const PodcastFeed& feed, PodcastBadge mode);
// "{count} ungehörte Folgen" / "{count} noch nicht auf diesem iPod".
QString podcast_feed_badge_label(const PodcastFeed& feed, PodcastBadge mode, bool english);

class PodcastFeedModel final : public QAbstractTableModel {
public:
    explicit PodcastFeedModel(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    void replace(std::vector<PodcastFeed> feeds);
    void language(bool english);
    // Which counter the last column shows (localPodcastBrowser.py:576-581).
    void badgeMode(PodcastBadge mode);
    PodcastBadge badgeMode() const { return badge_; }
    const PodcastFeed* feed(int row) const;
    void updateEpisode(int feed, int row, const PodcastEpisode& episode);
    // The show's artwork for the first column (podcastBrowser.py paints the feed icon
    // left of the title; podcastTree.py:176 gives the episodes the show's icon).
    std::function<QIcon(const PodcastFeed&)> artwork_for;
private:
    bool english_ = false;
    PodcastBadge badge_ = PodcastBadge::unplayed;
    std::vector<PodcastFeed> feeds_;
    // Computed on first display, then adjusted for single-episode changes.
    mutable std::vector<int> badge_counts_;
};

class PodcastEpisodeModel final : public QAbstractTableModel {
public:
    // Role the "only unplayed" filter reads.
    static constexpr int ListenedRole = Qt::UserRole + 1;
    static constexpr int PublishedRole = Qt::UserRole + 2;
    explicit PodcastEpisodeModel(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    void replace(std::vector<PodcastEpisode> episodes);
    void language(bool english);
    const PodcastEpisode* episode(int row) const;
private:
    bool english_ = false;
    std::vector<PodcastEpisode> episodes_;
};

// "Nur ungespielte Folgen" (localPodcastBrowser.py:53-55, :211-212): hides the
// episodes the reference considers listened. A subclass without Q_OBJECT keeps
// the project's no-moc rule; only filterAcceptsRow is involved.
class PodcastEpisodeFilter final : public QSortFilterProxyModel {
public:
    explicit PodcastEpisodeFilter(QObject* parent = nullptr);
    void unplayedOnly(bool only);
    bool unplayedOnly() const { return unplayed_only_; }
protected:
    bool filterAcceptsRow(int source_row, const QModelIndex& source_parent) const override;
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
private:
    bool unplayed_only_ = false;
};

} // namespace deintunes::desktop::qt
