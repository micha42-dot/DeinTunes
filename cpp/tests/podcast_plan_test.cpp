// SPDX-License-Identifier: MIT
// Checks the per-feed slot planning: what the device keeps, what it drops and
// which episode fills the freed slot. Reference: podcasts/podcast_sync.py
// (build_podcast_managed_plan).
#include "podcast_plan.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace deintunes::desktop::qt;

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

constexpr std::int64_t kNow = 1'700'000'000;

PodcastEpisode episode(std::string guid, std::int64_t pub_date, std::uint32_t size = 100) {
    PodcastEpisode entry;
    entry.guid = std::move(guid);
    entry.title = entry.guid;
    entry.audio_url = "https://example.invalid/" + entry.guid + ".mp3";
    entry.pub_date = pub_date;
    entry.size_bytes = size;
    return entry;
}

// Marks an episode as being on the device with this track.
void mark_on_ipod(PodcastEpisode& entry, std::uint32_t track_id) {
    entry.status = std::string(podcast_status_on_ipod);
    entry.ipod_db_track_id = track_id;
}

DevicePodcastTrack track(std::uint32_t id, const std::string& guid, std::uint64_t size = 100,
                         std::int64_t date_added = kNow - 3600) {
    DevicePodcastTrack entry;
    entry.track_id = id;
    entry.media_type = 0x04;
    entry.title = guid;
    entry.album = "Sendung";
    entry.enclosure_url = "https://example.invalid/" + guid + ".mp3";
    entry.size_bytes = size;
    entry.date_added = date_added;
    return entry;
}

// ("slots" is a Qt keyword macro, hence the parameter name.)
PodcastFeed feed(std::vector<PodcastEpisode> episodes, std::uint32_t slot_count = 2,
                 std::string fill_mode = "newest", std::string clear_method = "remove") {
    PodcastFeed result;
    result.feed_url = "https://example.invalid/feed.xml";
    result.title = "Sendung";
    result.episode_slots = slot_count;
    result.fill_mode = std::move(fill_mode);
    result.clear_method = std::move(clear_method);
    result.episodes = std::move(episodes);
    return result;
}

std::vector<std::string> guids(const PodcastFeed& source, const PodcastSlotPlan& plan, bool adds) {
    std::vector<std::string> result;
    for (const auto& entry : adds ? plan.add : plan.remove)
        result.push_back(source.episodes[entry.episode].guid);
    return result;
}

void newest_checks() {
    // Nothing on the device: the newest episodes fill the slots.
    auto source = feed({episode("a", 100), episode("b", 300), episode("c", 200)}, 2);
    auto plan = plan_podcast_slots({source}, {}, kNow);
    require(plan.remove.empty(), "An empty device needs no removal");
    require(guids(source, plan, true) == std::vector<std::string>{"b", "c"},
            "The newest episodes were not chosen");
    require(plan.bytes_to_add == 200, "The bytes to add are wrong");

    // The device holds two older episodes: they make room for the newer ones.
    source = feed({episode("a", 100), episode("b", 300), episode("c", 200), episode("d", 400)}, 2);
    mark_on_ipod(source.episodes[0], 11);
    mark_on_ipod(source.episodes[2], 13);
    plan = plan_podcast_slots({source}, {track(11, "a"), track(13, "c")}, kNow);
    require(guids(source, plan, false) == std::vector<std::string>{"a", "c"},
            "The episodes outside the top slots were not removed");
    require(guids(source, plan, true) == std::vector<std::string>{"d", "b"},
            "The freed slots were not filled with the newest episodes");
    require(plan.bytes_to_remove == 200 && plan.bytes_to_add == 200, "The byte accounting is wrong");

    // "replace" keeps an over-budget device in check even without partners.
    source = feed({episode("a", 100), episode("b", 200)}, 1, "newest", "replace");
    mark_on_ipod(source.episodes[0], 11);
    mark_on_ipod(source.episodes[1], 12);
    plan = plan_podcast_slots({source}, {track(11, "a"), track(12, "b")}, kNow);
    require(guids(source, plan, false) == std::vector<std::string>{"a"},
            "The over-budget device was not trimmed");
    require(plan.add.empty(), "Nothing has to be added for a trim");

    // Already correct: no decisions at all.
    source = feed({episode("a", 100), episode("b", 200)}, 2);
    mark_on_ipod(source.episodes[0], 11);
    mark_on_ipod(source.episodes[1], 12);
    plan = plan_podcast_slots({source}, {track(11, "a"), track(12, "b")}, kNow);
    require(plan.empty(), "A correct device must not produce any action");
}

void listened_checks() {
    // clear_when_listened drops a played episode from the wanted set.
    auto source = feed({episode("a", 100), episode("b", 200)}, 2);
    source.clear_when_listened = true;
    mark_on_ipod(source.episodes[1], 12);
    auto played = track(12, "b");
    played.play_count = 3;
    auto plan = plan_podcast_slots({source}, {played}, kNow);
    require(guids(source, plan, false) == std::vector<std::string>{"b"}, "The played episode stayed");
    require(guids(source, plan, true) == std::vector<std::string>{"a"}, "The free slot was not filled");

    // The override protects an episode that was played on the device.
    source = feed({episode("a", 100), episode("b", 200)}, 2);
    source.clear_when_listened = true;
    mark_on_ipod(source.episodes[1], 12);
    source.episodes[1].listened_override = false;
    plan = plan_podcast_slots({source}, {played}, kNow);
    require(plan.remove.empty(), "A negative override must keep the episode");
}

void age_checks() {
    // The age threshold is measured from the moment the track was added.
    auto source = feed({episode("a", 100), episode("b", 200)}, 2, "next", "remove");
    source.clear_older_than = "1_day";
    mark_on_ipod(source.episodes[0], 11);
    auto old = track(11, "a");
    old.date_added = kNow - 3 * 86400;
    auto plan = plan_podcast_slots({source}, {old}, kNow);
    require(guids(source, plan, false) == std::vector<std::string>{"a"},
            "An episode older than the threshold was kept");

    // "never" and unknown values never clear by age.
    for (const auto& value : {std::string("never"), std::string("bogus")}) {
        auto keep = feed({episode("a", 100)}, 2, "next", "remove");
        keep.clear_older_than = value;
        mark_on_ipod(keep.episodes[0], 11);
        plan = plan_podcast_slots({keep}, {old}, kNow);
        require(plan.remove.empty(), "The threshold " + value + " must not clear");
    }
}

void next_checks() {
    auto played = track(12, "b");
    played.play_count = 1;

    // "next" continues after the newest episode the device already holds.
    auto source = feed({episode("a", 100), episode("b", 200), episode("c", 300), episode("d", 400)}, 2,
                       "next", "replace");
    source.clear_when_listened = true;
    mark_on_ipod(source.episodes[1], 12);
    auto plan = plan_podcast_slots({source}, {played}, kNow);
    require(guids(source, plan, false) == std::vector<std::string>{"b"}, "The played episode stayed");
    // Two slots are free, so the two episodes after the current position fill
    // them — the reference does not stop at the replaced one.
    require(guids(source, plan, true) == std::vector<std::string>{"c", "d"},
            "The next episodes are wrong");

    // Without a newer episode "replace" adds nothing.
    source = feed({episode("a", 100), episode("b", 200)}, 2, "next", "replace");
    source.clear_when_listened = true;
    mark_on_ipod(source.episodes[1], 12);
    plan = plan_podcast_slots({source}, {played}, kNow);
    require(plan.remove.empty() && plan.add.empty(), "Replace must not act without a successor");

    // "remove" clears and then fills the slot from the oldest end.
    source = feed({episode("a", 100), episode("b", 200), episode("c", 300)}, 2, "next", "remove");
    source.clear_when_listened = true;
    mark_on_ipod(source.episodes[1], 12);
    plan = plan_podcast_slots({source}, {played}, kNow);
    require(guids(source, plan, false) == std::vector<std::string>{"b"}, "The played episode stayed");
    // Nothing is left on the device, so the fill restarts at the oldest
    // available episode instead of continuing after the cleared one.
    require(guids(source, plan, true) == std::vector<std::string>{"a", "c"},
            "Remove mode must fill from the oldest available episode onwards");
}

void multi_feed_checks() {
    const auto first = feed({episode("a", 100), episode("b", 300)}, 1);
    const auto second = feed({episode("x", 100), episode("y", 400)}, 1);
    const auto plan = plan_podcast_slots({first, second}, {}, kNow);
    require(plan.add.size() == 2, "Both feeds need one episode");
    require(plan.add[0].feed == 0 && plan.add[1].feed == 1, "The feeds are not planned in order");
    require(second.episodes[plan.add[1].episode].guid == "y", "The newest of the second feed is wrong");
}

// ── JSON probe for the reference parity harness ───────────────────────────
QJsonObject answer_for(const QJsonObject& request) {
    const auto now = static_cast<std::int64_t>(request.value("now").toInteger());
    std::vector<PodcastFeed> feeds;
    for (const auto& entry : request.value("feeds").toArray()) {
        const auto row = entry.toObject();
        PodcastFeed feed;
        feed.title = row.value("title").toString().toUtf8().toStdString();
        feed.feed_url = "https://example.invalid/feed.xml";
        feed.episode_slots = static_cast<std::uint32_t>(row.value("slots").toInt());
        feed.fill_mode = row.value("fill_mode").toString().toUtf8().toStdString();
        feed.clear_method = row.value("clear_method").toString().toUtf8().toStdString();
        feed.clear_when_listened = row.value("clear_when_listened").toBool();
        feed.clear_older_than = row.value("clear_older_than").toString().toUtf8().toStdString();
        for (const auto& item : row.value("episodes").toArray()) {
            const auto fields = item.toObject();
            PodcastEpisode episode;
            episode.guid = fields.value("guid").toString().toUtf8().toStdString();
            episode.title = episode.guid;
            // An episode without a download URL never takes part in a plan.
            if (fields.value("url").toBool(true))
                episode.audio_url = "https://example.invalid/" + episode.guid + ".mp3";
            episode.pub_date = static_cast<std::int64_t>(fields.value("pub_date").toInteger());
            episode.size_bytes = static_cast<std::uint32_t>(fields.value("size_bytes").toInteger());
            episode.status = fields.value("status").toString().toUtf8().toStdString();
            episode.ipod_db_track_id =
                static_cast<std::uint32_t>(fields.value("ipod_db_track_id").toInteger());
            const auto override = fields.value("listened_override");
            if (!override.isNull() && !override.isUndefined()) episode.listened_override = override.toBool();
            feed.episodes.push_back(std::move(episode));
        }
        feeds.push_back(std::move(feed));
    }
    std::vector<DevicePodcastTrack> tracks;
    for (const auto& entry : request.value("tracks").toArray()) {
        const auto row = entry.toObject();
        DevicePodcastTrack track;
        track.track_id = static_cast<std::uint32_t>(row.value("track_id").toInteger());
        track.media_type = static_cast<std::uint32_t>(row.value("media_type").toInteger());
        track.title = row.value("title").toString().toUtf8().toStdString();
        track.album = row.value("album").toString().toUtf8().toStdString();
        track.enclosure_url = row.value("enclosure_url").toString().toUtf8().toStdString();
        track.play_count = static_cast<std::uint32_t>(row.value("play_count").toInteger());
        track.recent_play_count = static_cast<std::uint32_t>(row.value("recent_play_count").toInteger());
        track.size_bytes = static_cast<std::uint64_t>(row.value("size_bytes").toInteger());
        track.date_added = static_cast<std::int64_t>(row.value("date_added").toInteger());
        tracks.push_back(std::move(track));
    }

    const auto plan = plan_podcast_slots(feeds, tracks, now);
    QJsonArray add, remove;
    for (const auto& entry : plan.add)
        add.append(QString::fromStdString(feeds[entry.feed].episodes[entry.episode].guid));
    for (const auto& entry : plan.remove)
        remove.append(static_cast<qint64>(feeds[entry.feed].episodes[entry.episode].ipod_db_track_id));
    QJsonObject answer;
    answer.insert("add", add);
    answer.insert("remove", remove);
    answer.insert("bytes_to_add", static_cast<qint64>(plan.bytes_to_add));
    answer.insert("bytes_to_remove", static_cast<qint64>(plan.bytes_to_remove));
    return answer;
}

void probe() {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        const auto request = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
        std::cout << QJsonDocument(answer_for(request)).toJson(QJsonDocument::Compact).toStdString()
                  << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && QByteArray(argv[1]) == "--probe") {
        probe();
        return 0;
    }
    try {
        newest_checks();
        listened_checks();
        age_checks();
        next_checks();
        multi_feed_checks();
        std::cout << "Validated podcast slot planning: newest/next mode, clear rules and trimming\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
