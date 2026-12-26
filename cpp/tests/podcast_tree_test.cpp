// SPDX-License-Identifier: MIT
// The grouped podcast browser: shows with lazily built episodes and the
// cross-subscription "Neueste Podcasts" list (gui/widgets/podcastTree.py).
#include "podcast_tree_model.hpp"
#include <QUrl>
#include "podcast_model.hpp"
#include <ctime>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

PodcastEpisode make_episode(const char* title, std::int64_t published, std::uint32_t seconds,
                            std::string_view status) {
    PodcastEpisode item;
    item.title = title;
    item.pub_date = published;
    item.duration_seconds = seconds;
    item.status = std::string(status);
    return item;
}

std::vector<PodcastFeed> catalogue() {
    PodcastFeed first;
    first.feed_url = "https://example.test/a";
    first.title = "Show A";
    first.episodes = {make_episode("A0", 1000, 90, podcast_status_downloaded),
                      make_episode("A1", 3000, 0, podcast_status_not_downloaded)};
    first.episodes[0].description = "<p>Hello &amp; welcome</p>";
    first.episodes[0].guid = "episode-a0";
    first.episodes[0].downloaded_path = "C:/Podcasts/A0.mp3";
    PodcastFeed second;
    second.feed_url = "https://example.test/b";
    second.title = "Show B";
    second.episodes = {make_episode("B0", 2000, 3661, podcast_status_on_ipod),
                       make_episode("B1", 0, 0, podcast_status_not_downloaded)};
    second.episodes[0].audio_url = "https://example.test/episode-b0.mp3";
    second.episodes[1].listened_override = true;
    return {first, second};
}

QString shown(const PodcastTreeModel& model, const QModelIndex& index) {
    return model.data(index, Qt::DisplayRole).toString();
}

} // namespace
namespace {

void checks() {
    PodcastTreeModel model;
    model.replace(catalogue());

    // ── "Podcastreihen": one row per show, episodes only after expanding. ──
    require(model.rowCount() == 2, "the tree must show one row per show");
    require(model.columnCount() == 4, "the tree must have four columns");
    const auto show = model.index(0, 0);
    require(show.isValid(), "the first show row is missing");
    require(shown(model, show) == "Show A", "the show title is wrong");
    require(shown(model, model.index(1, 0)) == "Show B", "the second show title is wrong");
    require(shown(model, model.index(0, 1)).isEmpty(), "a show row carries no date of its own");
    require(model.hasChildren(show), "a show with episodes must offer children");
    require(model.rowCount(show) == 0, "children must not be built before expanding");
    require(model.canFetchMore(show), "an unexpanded show must be able to fetch");
    model.fetchMore(show);
    require(model.rowCount(show) == 2, "expanding must add the show's episodes");
    require(!model.canFetchMore(show), "a fetched show must not fetch twice");

    // ── Every episode row names its catalogue position. ──
    const auto first = model.index(0, 0, show);
    require(first.isValid(), "the first episode row is missing");
    require(model.parent(first) == show, "an episode must point back at its show");
    require(shown(model, first) == "A0", "the episode title is wrong");
    const auto place = model.location(first);
    require(place.feed == 0 && place.episode == 0, "the first episode location is wrong");
    require(!place.isShow(), "an episode is not a show");
    require(model.location(show).isShow(), "a show row must report itself as one");
    std::unique_ptr<QMimeData> drag(model.mimeData({first}));
    const auto* episode = dynamic_cast<const PodcastEpisodeDrag*>(drag.get());
    require(episode && episode->urls().size() == 1 && episode->episodes.size() == 1 &&
            episode->episodes.front().feed_url == "https://example.test/a" &&
            episode->episodes.front().guid == "episode-a0" && episode->episodes.front().location.episode == 0,
            "A downloaded episode drag must carry its real URI and podcast identity");
    {
        auto feeds = catalogue();
        feeds[1].episodes[0].downloaded_path = "C:/Podcasts/B0.mp3";
        feeds[1].episodes[0].guid = "episode-b0";
        PodcastTreeModel batch;
        batch.replace(std::move(feeds));
        const auto a = batch.index(0, 0), b = batch.index(1, 0);
        batch.fetchMore(a);
        batch.fetchMore(b);
        std::unique_ptr<QMimeData> multiple(batch.mimeData({batch.index(0, 0, a), batch.index(0, 1, a),
                                                           batch.index(1, 0, a), batch.index(0, 0, b)}));
        const auto* drag_rows = dynamic_cast<const PodcastEpisodeDrag*>(multiple.get());
        require(drag_rows && drag_rows->urls().size() == 2 && drag_rows->episodes.size() == 2 &&
                drag_rows->episodes[0].guid == "episode-a0" && drag_rows->episodes[1].guid == "episode-b0" &&
                drag_rows->episodes[1].location.feed == 1 && drag_rows->urls().last().toLocalFile().endsWith("B0.mp3"),
                "A batch drag must preserve each available episode exactly once across feeds and columns");
    }
    require(!(model.flags(show) & Qt::ItemIsDragEnabled) &&
            !(model.flags(model.index(1, 0, show)) & Qt::ItemIsDragEnabled),
            "A show or unavailable episode can start an instant drag");
    require(shown(model, model.index(0, 1, show)) == podcast_date_label(1000),
            "the episode date is wrong");
    require(shown(model, model.index(0, 2, show)) == "1:30", "the episode duration is wrong");
    require(shown(model, model.index(0, 3, show)) == "geladen",
            "the German status label is wrong");
    require(model.location(model.index(1, 0, show)).episode == 1,
            "the second episode location is wrong");
    require(!model.data(model.index(1, 0, show), PodcastTreeModel::ListenedRole).toBool(),
            "an unplayed episode must not read as listened");

    // ── An episode carries its description as a child row (podcastTree.py:149-167). ──
    require(model.hasChildren(first), "an episode with a description offers a child");
    require(model.rowCount(first) == 0, "the description is built on demand");
    require(model.canFetchMore(first), "an unfolded description can be fetched");
    model.fetchMore(first);
    require(model.rowCount(first) == 1, "the description row appears");
    const auto description = model.index(0, 0, first);
    require(description.isValid(), "the description index is valid");
    require(model.parent(description) == first, "the description hangs below its episode");
    require(!model.hasChildren(description) && model.rowCount(description) == 0 &&
                !model.index(0, 0, description).isValid() && !model.index(0, 0, model.index(0, 1, show)).isValid(),
            "A description cannot contain itself and only the title column may own children");
    require(model.data(description, Qt::DisplayRole).toString() == QStringLiteral("Hello & welcome"),
            "the description is plain text");
    const auto description_place = model.location(description);
    require(description_place.description && description_place.episode == 0,
            "the description row names its episode");
    require(!(model.flags(description) & Qt::ItemIsSelectable),
            "the description is not selectable");
    // The delegate paints that row as wrapped notes and offers "mehr" for the rest; its
    // "mehr"/"weniger" state is its own, so the card of the same episode in a flat list
    // keeps its height (podcastTree.py:36-57, 149-167).
    require(model.data(description, PodcastTreeModel::DetailRole).toBool(),
            "the description row does not name itself");
    require(!model.data(first, PodcastTreeModel::DetailRole).toBool() &&
                !model.data(show, PodcastTreeModel::DetailRole).toBool(),
            "an episode or show row claims to be a description row");
    require(!model.data(description, PodcastTreeModel::ExpandedRole).toBool(),
            "the description row starts expanded");
    model.toggleCardExpanded(description);
    require(model.data(description, PodcastTreeModel::ExpandedRole).toBool() &&
                !model.data(first, PodcastTreeModel::ExpandedRole).toBool(),
            "expanding the notes changed the episode's card state");
    model.toggleCardExpanded(description);
    require(!model.data(description, PodcastTreeModel::ExpandedRole).toBool(),
            "the description row did not collapse again");
    require((model.flags(first) & Qt::ItemIsSelectable) != 0, "an episode stays selectable");
    require(!model.hasChildren(model.index(1, 0, show)),
            "an episode without a description has none");

    // ── "Neueste Podcasts": one list across every subscription, newest first. ──
    model.presentation(PodcastPresentation::latest);
    require(model.rowCount() == 4, "the latest list must hold every episode");
    require(shown(model, model.index(0, 0)) == "A1", "the newest episode must come first");
    require(shown(model, model.index(1, 0)) == "B0", "the second row is out of order");
    require(shown(model, model.index(2, 0)) == "A0", "the third row is out of order");
    require(shown(model, model.index(3, 0)) == "B1", "the oldest episode must come last");
    const auto newest = model.location(model.index(0, 0));
    require(newest.feed == 0 && newest.episode == 1, "a latest row must name its catalogue row");
    const auto oldest = model.location(model.index(3, 0));
    require(oldest.feed == 1 && oldest.episode == 1, "the last row must name its catalogue row");
    require(!model.hasChildren(model.index(0, 0)), "a flat list has no children");

    // ── "Nur ungespielte Folgen" hides the listened episode in both views. ──
    model.unplayedOnly(true);
    require(model.rowCount() == 3, "a listened episode must be hidden from the flat list");
    model.presentation(PodcastPresentation::shows);
    require(model.feed(0) != nullptr && model.feed(0)->title == "Show A",
            "feed() must reach the catalogue");
    require(model.feed(7) == nullptr, "an out-of-range feed row must be null");
    require(model.visibleEpisodes(1).size() == 1, "the filter must shrink the show's episode list");
    require(model.visibleEpisodes(7).empty(), "an out-of-range feed has no episodes");
    model.fetchMore(model.index(1, 0));
    require(model.rowCount(model.index(1, 0)) == 1,
            "the listened episode must be hidden in the tree too");
    model.unplayedOnly(false);
    model.fetchMore(model.index(1, 0));
    require(model.rowCount(model.index(1, 0)) == 2, "both episodes must be back");

    // ── "Ungespielt": the flat list of the unheard episodes with card data. ──
    model.presentation(PodcastPresentation::unplayed);
    require(model.rowCount() == 3, "the unplayed view must hold only the unheard episodes");
    require(shown(model, model.index(0, 0)) == "A1", "the unplayed view must start with the newest");
    require(model.data(model.index(0, 0), PodcastTreeModel::ShowTitleRole).toString() == "Show A",
            "an unplayed row must name its show");
    require(model.data(model.index(0, 0), PodcastTreeModel::DateTextRole).toString() ==
                podcast_date_label(3000),
            "an unplayed row must carry its date");
    const auto unplayed_place = model.location(model.index(0, 0));
    require(unplayed_place.feed == 0 && unplayed_place.episode == 1,
            "an unplayed row must name its catalogue row");
    require(model.data(model.index(1, 0), PodcastTreeModel::DurationTextRole).toString() ==
                "1 Std. 1 Min.",
            "an unplayed row must carry its length");
    require(model.data(model.index(1, 0), PodcastTreeModel::ShowTitleRole).toString() == "Show B",
            "the second unplayed row names the wrong show");
    require(!model.hasChildren(model.index(0, 0)), "the unplayed list is flat");
    // ── The card's "mehr" and play glyph read their state from the model. ──
    const auto card = model.index(0, 0);
    require(!model.data(card, PodcastTreeModel::ExpandedRole).toBool(),
            "a card must start collapsed");
    model.toggleCardExpanded(card);
    require(model.data(card, PodcastTreeModel::ExpandedRole).toBool(),
            "toggleCardExpanded did not expand the row");
    model.toggleCardExpanded(card);
    require(!model.data(card, PodcastTreeModel::ExpandedRole).toBool(),
            "toggleCardExpanded did not collapse the row");
    // A1 has no download, B0 is on the iPod: the glyph follows the local state.
    require(!model.data(model.index(0, 0), PodcastTreeModel::PlayableRole).toBool(),
            "an undownloaded episode must not claim to be playable");
    require(!model.data(model.index(1, 0), PodcastTreeModel::PlayableRole).toBool() &&
                model.data(model.index(1, 0), PodcastTreeModel::DownloadableRole).toBool(),
            "an iPod copy without a PC download must offer a download instead of local playback");
    // The flat "Neueste Podcasts" list is a card list too: show over episode,
    // two elided preview lines, click expands, no hover popup.
    model.presentation(PodcastPresentation::latest);
    require(model.data(model.index(0, 0), PodcastTreeModel::ShowTitleRole).toString() == "Show A",
            "a latest card must name its show above the episode");
    require(shown(model, model.index(0, 0)) == "A1",
            "a latest card keeps the episode title");
    require(!model.data(model.index(0, 0), Qt::ToolTipRole).isValid(),
            "a latest card must not offer a hover popup");
    require(!model.hasChildren(model.index(0, 0)), "a latest card has no rows below");

    // ── "Geladene Podcasts": only the episodes whose file is available. ──
    model.presentation(PodcastPresentation::loaded);
    require(model.rowCount() == 2, "the loaded view must hold only the available episodes");
    require(shown(model, model.index(0, 0)) == "B0",
            "the loaded view must start with the newest episode");
    require(shown(model, model.index(1, 0)) == "A0", "the downloaded episode is missing");
    require(model.data(model.index(0, 0), PodcastTreeModel::ShowTitleRole).toString() == "Show B",
            "a loaded row must name its show");
    require(!model.hasChildren(model.index(0, 0)), "the loaded list is flat");

    // ── The download ring: only the running row carries a share. ──
    require(model.data(model.index(0, 0), PodcastTreeModel::ProgressRole).toInt() == -1,
            "an idle row must not carry progress");
    model.setTransferProgress(1, 0, 500);
    require(model.data(model.index(0, 0), PodcastTreeModel::ProgressRole).toInt() == 500,
            "the running row must report its share");
    require(model.data(model.index(1, 0), PodcastTreeModel::ProgressRole).toInt() == -1,
            "another row must stay idle");
    model.setTransferProgress(1, 0, -2);
    require(model.data(model.index(0, 0), PodcastTreeModel::ProgressRole).toInt() == -2,
            "an unknown size must reach the delegate");
    model.setTransferProgress(-1, -1, -1);
    require(model.data(model.index(0, 0), PodcastTreeModel::ProgressRole).toInt() == -1,
            "clearing the transfer must remove the ring");
    model.setTransferProgress(1, 0, 750);
    auto next = catalogue().front().episodes[1];
    next.downloaded_path = "C:/Podcasts/A1.mp3";
    model.setTransferProgress(0, 1, -1, &next);
    require(model.rowCount() == 3 && shown(model, model.index(0, 0)) == "A1" &&
            model.index(1, 0).data(PodcastTreeModel::ProgressRole).toInt() == 750,
            "a finished episode must appear immediately without losing another download");
    model.presentation(PodcastPresentation::shows);

    // ── The active language reaches header and status. ──
    model.language(true);
    require(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == "Podcast / Episode",
            "the English header is wrong");
    model.fetchMore(model.index(0, 0));
    require(shown(model, model.index(0, 3, model.index(0, 0))) == "downloaded",
            "the English status label is wrong");

    // ── A picked show is the only root row and opens with its newest page. ──
    {
        PodcastTreeModel picked;
        picked.replace(catalogue());
        picked.showOnly(1);
        require(picked.showOnly() == 1 && picked.rowCount() == 1,
                "the picked show must be the only root row");
        require(shown(picked, picked.index(0, 0)) == "Show B",
                "the single root row names the wrong show");
        picked.episodeLimit(1);
        picked.fetchEpisodePage(1);
        require(picked.rowCount(picked.index(0, 0)) == 1 && picked.fetchedCount(1) == 1 &&
                    picked.visibleCount(1) == 2,
                "the first page must stop at the limit");
        require(!picked.canFetchMore(picked.index(0, 0)),
                "The PC episode list must not fetch another page automatically");
        picked.fetchEpisodePage(1);
        require(picked.rowCount(picked.index(0, 0)) == 2 && !picked.canFetchMore(picked.index(0, 0)),
                "the second page must add the rest");
        picked.episodeLimit(0);
        picked.showOnly(0);
        picked.fetchAll(0);
        require(picked.rowCount(picked.index(0, 0)) == 2 && picked.fetchedCount(0) == 2,
                "\"alle Folgen\" must materialise every episode");
        picked.showOnly(-1);
        require(picked.rowCount() == 2, "clearing the pick must show every subscription");
    }

    // ── "Neueste Podcasts" honours its day range. ──
    {
        PodcastTreeModel ranged;
        ranged.replace(catalogue());
        ranged.presentation(PodcastPresentation::latest);
        // The fixture's stamps are far in the past: a seven-day window is empty.
        ranged.latestDays(7);
        require(ranged.latestDays() == 7 && ranged.rowCount() == 0,
                "the range must drop old episodes");
        ranged.latestDays(0);
        require(ranged.rowCount() == 4, "the range must return every episode");
        auto fresh = catalogue();
        fresh.front().episodes.front().pub_date = static_cast<double>(std::time(nullptr));
        ranged.replace(fresh);
        ranged.latestDays(7);
        require(ranged.rowCount() == 1, "an episode from today must stay in the window");
        ranged.presentation(PodcastPresentation::loaded);
        PodcastTreeModel all_downloads;
        all_downloads.replace(fresh);
        all_downloads.presentation(PodcastPresentation::loaded);
        require(ranged.rowCount() == all_downloads.rowCount(),
                "The Latest date range also hides downloaded episodes");
    }

    {
        PodcastTreeModel searched; searched.replace(catalogue()); searched.search("b0");
        require(searched.rowCount() == 1 && searched.location(searched.index(0,0)).feed == 1,
            "Filtered shows lost their real catalogue identity");
        const auto parent = searched.index(0,0); searched.fetchMore(parent);
        const auto child = searched.index(0,0,parent);
        require(searched.location(child).feed == 1 && searched.location(child).episode == 0 && searched.parent(child) == parent,
            "Podcast search redirects episode actions to a different catalogue row");
        searched.presentation(PodcastPresentation::latest);
        require(searched.rowCount() == 1 && searched.location(searched.index(0,0)).feed == 1,
            "Flat podcast search uses a different set of matches");
        searched.search("Show B"); require(searched.rowCount() == 2, "Show-title search omits its episodes");
        searched.search("no such episode"); require(searched.rowCount() == 0 && !searched.hasChildren({}), "No search matches falls back to all episodes");
        searched.presentation(PodcastPresentation::shows);
        require(searched.rowCount() == 0, "An unmatched search leaves empty show rows");
        searched.search(""); require(searched.rowCount() == 2, "Clearing podcast search does not restore shows");
        searched.showOnly(1); searched.search("b0"); require(searched.rowCount() == 1, "Search ignores the chosen subscription");
        searched.search("a0"); require(searched.rowCount() == 0, "Searching one subscription leaks another's episodes");
    }
    {
        auto feeds = catalogue();
        feeds[0].episodes.resize(1);
        feeds[0].episodes[0].play_count = 1;
        PodcastTreeModel played;
        played.replace(std::move(feeds));
        const auto parent = played.index(0, 0);
        played.fetchMore(parent);
        require(parent.data(PodcastTreeModel::ShowSummaryRole).toString().contains("1 Folge · 1 gehört") &&
                played.index(0, 0, parent).data(PodcastTreeModel::PlayCountRole).toString() == QStringLiteral(" · 1× gehört"),
                "The podcast summary has an incorrect German play count");
        played.language(true);
        require(played.index(0, 0).data(PodcastTreeModel::ShowSummaryRole).toString() == QStringLiteral(" — 1 episode · 1 played · 1 play"),
                "The podcast summary has an incorrect English play count");
    }
    // ── An empty catalogue keeps the model quiet. ──
    model.replace({});
    require(model.rowCount() == 0, "an empty catalogue must not invent rows");
    require(!model.hasChildren({}), "an empty catalogue has no children");
    require(!model.index(0, 0).isValid(), "an empty catalogue has no first row");
}

void large_show_checks() {
    std::vector<PodcastFeed> feeds(1);
    auto& show = feeds.front();
    show.title = "Nachrichten";
    show.author = "Köln";
    constexpr int last = 65536;
    show.episodes.resize(last + 1);
    auto& end = show.episodes.back();
    end.title = "Letzte Ausgabe";
    end.description = "<p>Ein langer Tag</p>";
    end.guid = "last";
    end.downloaded_path = "C:/Podcasts/last.mp3";
    PodcastTreeModel model;
    model.replace(std::move(feeds));
    model.fetchAll(0);
    const auto parent = model.index(0, 0);
    const auto episode = model.index(last, 0, parent);
    require(model.parent(episode) == parent && model.location(episode).feed == 0 &&
                model.location(episode).episode == last && episode.data().toString() == "Letzte Ausgabe",
            "An episode after 65535 addressed another show or episode");
    model.fetchMore(episode);
    const auto detail = model.index(0, 0, episode);
    require(detail.data().toString() == "Ein langer Tag" && model.parent(detail) == episode,
            "A large show's last description has the wrong parent");
    std::unique_ptr<QMimeData> media(model.mimeData({episode}));
    const auto* drag = dynamic_cast<const PodcastEpisodeDrag*>(media.get());
    require(drag && drag->episodes.front().guid == "last" && drag->episodes.front().location.episode == last,
            "Dragging a late episode selected a different recording");
    model.search("Nachrichten KÖLN letzte");
    model.fetchAll(0);
    const auto filtered = model.index(0, 0, model.index(0, 0));
    require(model.visibleCount(0) == 1 && model.location(filtered).episode == last,
            "Terms from show, author and episode did not combine in the selected show");
    model.setTransferProgress(0, last, 700);
    require(filtered.data(PodcastTreeModel::ProgressRole).toInt() == 700, "A filtered episode lost its progress");
}

void filter_and_update_checks() {
    auto feeds = catalogue();
    // Equal dates must remain in catalogue order through filtering and insertions.
    for (auto& show : feeds)
        for (auto& episode : show.episodes) episode.pub_date = 100;
    feeds[1].author = "Redaktion Köln";
    PodcastTreeModel model;
    model.replace(feeds);
    model.presentation(PodcastPresentation::latest);
    model.search("SHOW  köln b");
    require(model.rowCount() == 2 && model.index(0, 0).data().toString() == "B0" &&
                model.index(1, 0).data().toString() == "B1", "Author search or equal-date order failed");
    model.search("show köln b1");
    require(model.rowCount() == 1 && model.location(model.index(0, 0)).episode == 1,
            "Refining a search returned the wrong episode");
    int notifications = 0;
    QObject::connect(&model, &QAbstractItemModel::dataChanged, &model, [&](const QModelIndex&) {
        ++notifications;
    });
    model.setTransferProgress(1, 0, 100);
    require(notifications == 0, "A filtered transfer repainted an unrelated row");
    model.setTransferProgress(1, 1, 300);
    require(notifications == 1 && model.index(0, 0).data(PodcastTreeModel::ProgressRole).toInt() == 300,
            "The matching progress update did not reach the filtered list");
    model.search("");
    model.presentation(PodcastPresentation::loaded);
    require(model.visibleCount(0) == 1, "The original loaded index was incorrect");
    const QPersistentModelIndex previous(model.index(1, 0));
    auto changed = feeds[0].episodes[1];
    changed.downloaded_path = "C:/Podcasts/A1.mp3";
    model.setTransferProgress(0, 1, -1, &changed);
    require(model.rowCount() == 3 && model.visibleCount(0) == 2 && previous.row() == 2 &&
                previous.data().toString() == "B0" && model.index(1, 0).data().toString() == "A1",
            "A download with an equal date was inserted at the wrong position");
    changed.downloaded_path.clear();
    model.setTransferProgress(0, 1, -1, &changed);
    require(model.rowCount() == 2 && model.visibleCount(0) == 1 && previous.row() == 1 &&
                previous.data().toString() == "B0", "A removed download stayed in the loaded list");
    model.presentation(PodcastPresentation::latest);
    model.search("A1");
    changed.title = "Updated";
    changed.pub_date = 5000;
    changed.play_count = 2;
    model.setTransferProgress(0, 1, -1, &changed);
    require(model.rowCount() == 0, "The old title stayed searchable after an episode update");
    model.search("updated");
    require(model.rowCount() == 1, "The new episode title was not searchable");
    model.search("");
    require(model.index(0, 0).data().toString() == "Updated", "A changed publication date was not reordered");
    model.presentation(PodcastPresentation::shows);
    const auto show = model.index(0, 0);
    require(show.data(PodcastTreeModel::ShowSummaryRole).toString().contains("2× gespielt"),
            "The updated listening count was ignored");
    changed.play_count = 0;
    model.setTransferProgress(0, 1, -1, &changed);
    require(!show.data(PodcastTreeModel::ShowSummaryRole).isValid(), "A cached play count remained visible");
    model.search("updated");
    model.replace(catalogue());
    require(model.rowCount() == 0, "Replacing a catalogue reused a previous search match");
    model.search("");
    model.presentation(PodcastPresentation::latest);
    require(model.index(0, 0).data().toString() == "A1", "Replacing a catalogue kept a previous ordering");
}

} // namespace

int main() {
    try {
        checks();
        large_show_checks();
        filter_and_update_checks();
        std::cout << "Validated the podcast tree: show grouping, lazy episode loading, the "
                     "latest list, the catalogue location of every row, the unplayed filter "
                     "and the language switch\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

