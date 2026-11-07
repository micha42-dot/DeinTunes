// SPDX-License-Identifier: MIT
// The grouped podcast browser: shows with lazily built episodes and the
// cross-subscription "Neueste Podcasts" list (gui/widgets/podcastTree.py).
#include "podcast_tree_model.hpp"
#include "podcast_model.hpp"
#include <iostream>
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
    PodcastFeed second;
    second.feed_url = "https://example.test/b";
    second.title = "Show B";
    second.episodes = {make_episode("B0", 2000, 3661, podcast_status_on_ipod),
                       make_episode("B1", 0, 0, podcast_status_not_downloaded)};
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
    require(model.data(description, Qt::DisplayRole).toString() == QStringLiteral("Hello & welcome"),
            "the description is plain text");
    const auto description_place = model.location(description);
    require(description_place.description && description_place.episode == 0,
            "the description row names its episode");
    require(!(model.flags(description) & Qt::ItemIsSelectable),
            "the description is not selectable");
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
    // The flat "Neueste Podcasts" list keeps its table columns instead of the card.
    model.presentation(PodcastPresentation::latest);
    require(model.data(model.index(0, 0), PodcastTreeModel::ShowTitleRole).toString().isEmpty(),
            "the latest list must not use the card layout");
    model.presentation(PodcastPresentation::shows);

    // ── The active language reaches header and status. ──
    model.language(true);
    require(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == "Podcast / Episode",
            "the English header is wrong");
    model.fetchMore(model.index(0, 0));
    require(shown(model, model.index(0, 3, model.index(0, 0))) == "downloaded",
            "the English status label is wrong");

    // ── An empty catalogue keeps the model quiet. ──
    model.replace({});
    require(model.rowCount() == 0, "an empty catalogue must not invent rows");
    require(!model.hasChildren({}), "an empty catalogue has no children");
    require(!model.index(0, 0).isValid(), "an empty catalogue has no first row");
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated the podcast tree: show grouping, lazy episode loading, the "
                     "latest list, the catalogue location of every row, the unplayed filter "
                     "and the language switch\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

