// SPDX-License-Identifier: MIT
// The grouped podcast browser of the reference: shows as parents with their
// episodes below, and the cross-subscription "Neueste Podcasts" list.
// Reference: gui/widgets/podcastTree.py (PodcastTree.set_rows and
// _populate_group) with podsyncHeader.py:201-202 for the two presentations.
//
// Episodes are created only when a show is expanded, exactly like the
// reference's _populate_group. Read-only: the window reads the location of a
// row and drives its existing actions with it.
#pragma once
#include "podcast_feed.hpp"
#include <QAbstractItemModel>
#include <QIcon>
#include <QString>
#include <functional>
#include <set>
#include <utility>
#include <vector>

namespace deintunes::desktop::qt {

// podsyncHeader.py:201-202: "Podcastreihen" keeps the subscriptions as parents,
// "Neueste Podcasts" is one list across every subscription, newest first.
// "Ungespielt" is the flat list of the episodes the catalogue does not consider
// heard - the view behind "Nur ungespielte Folgen".
enum class PodcastPresentation { shows, latest, unplayed };

class PodcastTreeModel final : public QAbstractItemModel {
public:
    // Where a row sits in the catalogue, so the window can drive the existing
    // download/send/remove paths. `episode` is -1 on a show row.
    struct Location {
        int feed = -1;
        int episode = -1;
        // True on the description row below an episode (podcastTree.py:149-167).
        bool description = false;
        bool isShow() const noexcept { return feed >= 0 && episode < 0; }
    };
    // Same meaning as PodcastEpisodeModel::ListenedRole.
    static constexpr int ListenedRole = Qt::UserRole + 2;
    // The show notes of an episode row; the delegate paints them as the second line
    // (podcastShowDelegate.py:12 DESCRIPTION_ROLE).
    static constexpr int DescriptionRole = Qt::UserRole + 32;
    // Card data of a flat row ("Ungespielt"/"Neueste Podcasts"): the show's name above
    // the episode, its publication date and its length. The tree itself leaves them
    // empty, because there the show is the parent row.
    static constexpr int ShowTitleRole = Qt::UserRole + 33;
    static constexpr int DateTextRole = Qt::UserRole + 34;
    static constexpr int DurationTextRole = Qt::UserRole + 35;

    explicit PodcastTreeModel(QObject* parent = nullptr);

    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& index) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    bool hasChildren(const QModelIndex& parent = {}) const override;
    bool canFetchMore(const QModelIndex& parent) const override;
    void fetchMore(const QModelIndex& parent) override;
    // A description row is shown but not selectable, like the reference's detail
    // row (podcastTree.py:161-166).
    Qt::ItemFlags flags(const QModelIndex& index) const override;

    void replace(std::vector<PodcastFeed> feeds);
    void language(bool english);
    void presentation(PodcastPresentation mode);
    PodcastPresentation presentation() const noexcept { return presentation_; }
    // "Nur ungespielte Folgen": hides the episodes the reference counts as heard.
    void unplayedOnly(bool only);
    bool unplayedOnly() const noexcept { return unplayed_only_; }

    Location location(const QModelIndex& index) const;
    const PodcastFeed* feed(int row) const noexcept;
    // Artwork of a show row; an episode row shows the icon of its show
    // (podcastTree.py:176: `child.setIcon(0, group.icon(0))`).
    std::function<QIcon(const PodcastFeed&)> artwork_for;
    // Catalogue rows of one show that the current filter lets through.
    std::vector<int> visibleEpisodes(int feed_row) const;

private:
    void rebuildLatest();
    QModelIndex showIndex(int feed_row) const;
    QString description_of(int feed_row, int episode_row) const;
    // True when expanding the episode would reveal more than the row already shows:
    // notes that merely repeat the title stay in the row alone.
    bool has_details(int feed_row, int episode_row) const;

    std::vector<PodcastFeed> feeds_;
    // All visible episodes across the subscriptions, newest first; the `latest`
    // presentation is exactly this list.
    std::vector<std::pair<int, int>> latest_;
    // Shows whose children are already announced; `replace` and a filter change
    // clear it.
    std::vector<char> fetched_;
    // The (feed, episode) rows whose description was materialised.
    std::set<std::pair<int, int>> description_fetched_;
    PodcastPresentation presentation_ = PodcastPresentation::shows;
    bool unplayed_only_ = false;
    bool english_ = false;
};

} // namespace deintunes::desktop::qt
