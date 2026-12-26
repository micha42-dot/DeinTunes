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
#include <QMimeData>
#include <QString>
#include <QStringList>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace deintunes::desktop::qt {

// podsyncHeader.py:201-202: "Podcastreihen" keeps the subscriptions as parents,
// "Neueste Podcasts" is one list across every subscription, newest first.
// "Ungespielt" is the flat list of the episodes the catalogue does not consider
// heard - the view behind "Nur ungespielte Folgen". "Geladen" is the flat list of the
// episodes whose file is available: downloaded on this PC or already on the device.
enum class PodcastPresentation { shows, latest, unplayed, loaded };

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
    // Card interaction of the flat unplayed list: whether the notes are expanded
    // ("mehr"/"weniger") and whether the episode has a local copy the play glyph can
    // start.
    static constexpr int ExpandedRole = Qt::UserRole + 36;
    static constexpr int PlayableRole = Qt::UserRole + 37;
    // Download progress of one episode: -1 = none, -2 = running with an unknown size,
    // otherwise 0…1000 per mille. The delegate turns it into the filling ring that
    // replaces the play glyph while the episode loads.
    static constexpr int ProgressRole = Qt::UserRole + 38;
    // True on the description row below an expanded episode (podcastTree.py:149-167).
    // Mirrors PodcastRowDelegate::DetailRole.
    static constexpr int DetailRole = Qt::UserRole + 39;
    // Summary suffix of a device show row (" — 3 Folgen · 1 gehoert · 2x
    // gespielt"): counts and playcounts of the episodes the iPod carries.
    // The plain title stays in DisplayRole so the tree titles keep matching.
    static constexpr int ShowSummaryRole = Qt::UserRole + 40;
    // Episode playcount of the device (" · 2x gehoert"/" · 2 plays"): the
    // reconciled value the iPod database carries. The plain title stays in
    // DisplayRole; the row paints the suffix itself.
    static constexpr int PlayCountRole = Qt::UserRole + 41;
    static constexpr int DownloadableRole = Qt::UserRole + 42;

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
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    Qt::DropActions supportedDragActions() const override { return Qt::CopyAction; }

    void replace(std::vector<PodcastFeed> feeds);
    void language(bool english);
    void presentation(PodcastPresentation mode);
    PodcastPresentation presentation() const noexcept { return presentation_; }
    // "Nur ungespielte Folgen": hides the episodes the reference counts as heard.
    void unplayedOnly(bool only);
    bool unplayedOnly() const noexcept { return unplayed_only_; }
    // A single subscription as the only parent of the tree (the show the library pane
    // selected); -1 keeps every show. The reference's localPodcastBrowser shows one
    // show's episodes after a pick in its list.
    void showOnly(int feed_row);
    int showOnly() const noexcept { return show_only_; }
    // Episodes a show expands per step (0 = every episode at once). The reference's
    // show list starts with the newest 50 and offers "mehr"/"alle Folgen".
    void episodeLimit(int limit);
    int episodeLimit() const noexcept { return episode_limit_; }
    // "Neueste Podcasts": only episodes published within the last `days` days
    // (0 = every episode). The page's range box drives this.
    void latestDays(int days);
    void search(const QString& text);
    QString search() const { return search_; }
    int latestDays() const noexcept { return latest_days_; }
    // Materialises every remaining episode of one show ("alle Folgen laden").
    void fetchAll(int feed_row);
    // Paging a PC show is explicit. Qt otherwise auto-fetches below the
    // invisible root of the episode view.
    void fetchEpisodePage(int feed_row);
    // Episodes of a show the current filter allows and the number already materialised.
    int visibleCount(int feed_row) const;
    int fetchedCount(int feed_row) const;
    // Per catalogue row: -3 queued, -2 unknown length, -1 clear, 0..1000 progress.
    void setTransferProgress(int feed_row, int episode_row, int per_mille,
                             const PodcastEpisode* result = nullptr);
    // "mehr"/"weniger" of one card row; the view relayouts the affected row.
    bool cardExpanded(int feed_row, int episode_row) const;
    void toggleCardExpanded(const QModelIndex& index);
    void clearCardExpansion();
    // "mehr"/"weniger" of a description row: the notes below an episode whose text is
    // longer than the row shows. Kept apart from the card state, so expanding the notes in
    // the tree leaves the same episode's card in a flat list alone.
    bool detailExpanded(int feed_row, int episode_row) const;

    Location location(const QModelIndex& index) const;
    const PodcastFeed* feed(int row) const noexcept;
    QModelIndex indexForFeed(int row) const { return showIndex(row); }
    // Artwork of a show row; an episode row shows the icon of its show
    // (podcastTree.py:176: `child.setIcon(0, group.icon(0))`).
    std::function<QIcon(const PodcastFeed&)> artwork_for;
    // Catalogue rows of one show that the current filter lets through.
    const std::vector<int>& visibleEpisodes(int feed_row) const;

private:
    using EpisodeKey = std::pair<int, int>;
    void prepareSearch();
    bool matchesEpisode(int feed, int episode) const;
    bool earlier(EpisodeKey left, EpisodeKey right) const;
    void rebuildLatest();
    void rebuildShows();
    QModelIndex showIndex(int feed_row) const;
    // Plain (tag-stripped) notes of one episode. The delegate measures and paints the
    // second line on every repaint, so the text is converted once instead of once per
    // paint - stripping the HTML again was the most expensive step of a long list.
    const QString& plainDescription(int feed_row, int episode_row) const;
    // True when expanding the episode would reveal more than the row already shows:
    // notes that merely repeat the title stay in the row alone.
    bool has_details(int feed_row, int episode_row) const;

    std::vector<PodcastFeed> feeds_;
    std::vector<int> visible_shows_;
    QString search_;
    // Terms left over after matching the show and author once per feed.
    std::vector<QStringList> episode_terms_;
    mutable std::vector<std::vector<QString>> search_titles_;
    // Computed once per filter/catalogue, not once per index/parent/rowCount call.
    mutable std::vector<std::optional<std::vector<int>>> visible_;
    // All visible episodes across the subscriptions, newest first; the `latest`
    // presentation is exactly this list.
    std::vector<EpisodeKey> latest_;
    // Reuse publication order while typing or narrowing the date range.
    std::vector<EpisodeKey> chronological_;
    std::optional<std::int64_t> indexed_since_;
    // Shows whose children are announced; `replace` and a filter change clear it.
    // The value counts the episodes already materialised, so "mehr laden" can add the
    // next page without rebuilding the rows above.
    std::vector<int> fetched_;
    struct Notes {
        QString text;
        bool has_details = false;
    };
    // Allocate each show's note slots only when one of its rows is displayed.
    mutable std::vector<std::vector<std::optional<Notes>>> plain_;
    mutable std::vector<std::optional<QString>> summaries_;
    // The (feed, episode) rows whose description was materialised.
    std::set<std::pair<int, int>> description_fetched_;
    // The card rows whose notes the user expanded ("mehr"/"weniger").
    std::set<std::pair<int, int>> expanded_cards_;
    // The description rows whose notes the user expanded past the row's box.
    std::set<std::pair<int, int>> expanded_details_;
    PodcastPresentation presentation_ = PodcastPresentation::shows;
    bool unplayed_only_ = false;
    bool english_ = false;
    std::map<std::pair<int, int>, int> transfers_;
    // Single show of the tree (-1 = every subscription), page size and "Neueste
    // Podcasts" range (see the accessors above).
    int show_only_ = -1;
    int episode_limit_ = 50;
    int latest_days_ = 0;
};

class PodcastEpisodeDrag final : public QMimeData {
public:
    struct Item {
        PodcastTreeModel::Location location;
        std::string feed_url, guid, downloaded_path;
    };
    std::vector<Item> episodes;
};

} // namespace deintunes::desktop::qt
