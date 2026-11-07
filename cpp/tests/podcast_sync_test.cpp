// SPDX-License-Identifier: MIT
// Checks the reconciliation of subscriptions against the device: the matcher
// rules, the playback takeover and what happens when a track disappears.
// Reference: podcasts/podcast_sync.py (PodcastTrackMatcher).
#include "podcast_sync.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace deintunes::desktop::qt;

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

DevicePodcastTrack podcast_track(std::uint32_t id, std::string title, std::string album,
                                 std::string enclosure = {}, std::uint32_t play_count = 0,
                                 std::int64_t last_played = 0) {
    DevicePodcastTrack track;
    track.track_id = id;
    track.media_type = 0x04;
    track.title = std::move(title);
    track.album = std::move(album);
    track.enclosure_url = std::move(enclosure);
    track.play_count = play_count;
    track.last_played = last_played;
    return track;
}

PodcastEpisode episode(std::string guid, std::string title, std::string enclosure) {
    PodcastEpisode entry;
    entry.guid = std::move(guid);
    entry.title = std::move(title);
    entry.audio_url = std::move(enclosure);
    return entry;
}

PodcastFeed feed_with(std::vector<PodcastEpisode> episodes, std::string title = "Sendung") {
    PodcastFeed feed;
    feed.feed_url = "https://example.invalid/feed.xml";
    feed.title = std::move(title);
    feed.episodes = std::move(episodes);
    return feed;
}

// Only the listed paths exist.
std::function<bool(const std::string&)> only(const std::vector<std::string>& existing) {
    return [existing](const std::string& path) {
        return std::find(existing.begin(), existing.end(), path) != existing.end();
    };
}

void matching_checks() {
    const std::vector<DevicePodcastTrack> tracks{podcast_track(
        7, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 5, 1700000000)};
    auto feed = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    require(reconcile_feed(feed, tracks), "A matching track must report a change");
    require(feed.episodes[0].status == std::string(podcast_status_on_ipod),
            "The status was not set to on_ipod");
    require(feed.episodes[0].ipod_db_track_id == 7, "The track id was not stored");
    require(feed.episodes[0].play_count == 5, "The play count was not taken over");
    require(feed.episodes[0].last_played == 1700000000, "The last played time was not taken over");
    require(!reconcile_feed(feed, tracks), "An already reconciled feed must not report a change");

    // The title/album fallback pairs the episode title with the feed title and
    // compares case-insensitively.
    auto fallback = feed_with({episode("ep-9", "FOLGE 9", "https://example.invalid/elsewhere.mp3")},
                              "SENDUNG");
    const std::vector<DevicePodcastTrack> named{podcast_track(11, "Folge 9", "sendung")};
    require(reconcile_feed(fallback, named), "The title/album fallback did not match");
    require(fallback.episodes[0].ipod_db_track_id == 11, "The fallback match was not stored");
    require(fallback.episodes[0].status == std::string(podcast_status_on_ipod),
            "The fallback match did not set on_ipod");

    // Only podcast-flagged tracks are indexed.
    auto music = feed_with({episode("ep-2", "Folge 2", "https://example.invalid/ep-2.mp3")});
    auto music_track = podcast_track(12, "Folge 2", "Sendung", "https://example.invalid/ep-2.mp3");
    music_track.media_type = 0x01;
    require(!reconcile_feed(music, {music_track}), "A music track must not match a podcast episode");
    require(music.episodes[0].status == std::string(podcast_status_not_downloaded),
            "An unmatched episode must fall back to not_downloaded");

    // A different album breaks the fallback when no enclosure is known.
    auto other = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    require(!reconcile_feed(other, {podcast_track(13, "Folge 1", "Andere Sendung")}),
            "A different album must not match without an enclosure");
}

void playback_checks() {
    const std::vector<DevicePodcastTrack> tracks{podcast_track(
        1, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 9, 1700000000)};

    // A negative override keeps the stored history.
    auto kept = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    kept.episodes[0].listened_override = false;
    kept.episodes[0].play_count = 1;
    require(reconcile_feed(kept, tracks), "The link itself must be stored");
    require(kept.episodes[0].play_count == 1, "A negative override must keep the play count");
    require(kept.episodes[0].last_played == 0, "A negative override must keep the last played time");
    require(kept.episodes[0].listened_override.has_value() && !*kept.episodes[0].listened_override,
            "The override must survive");

    // A recent play clears the override, then the history is taken over.
    auto cleared = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    cleared.episodes[0].listened_override = false;
    auto with_recent = tracks;
    with_recent[0].recent_play_count = 3;
    require(reconcile_feed(cleared, with_recent), "A recent play must report a change");
    require(!cleared.episodes[0].listened_override.has_value(), "The override was not cleared");
    require(cleared.episodes[0].play_count == 9, "The play count did not follow the device");

    // A lower count on the device never rewinds the stored history.
    auto ahead = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    ahead.episodes[0].play_count = 40;
    ahead.episodes[0].last_played = 1800000000;
    reconcile_feed(ahead, tracks);
    require(ahead.episodes[0].play_count == 40 && ahead.episodes[0].last_played == 1800000000,
            "The stored history must win when it is ahead");
}

void removal_checks() {
    // The episode left the device but its file is still there.
    auto keep = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    keep.episodes[0].status = std::string(podcast_status_on_ipod);
    keep.episodes[0].ipod_db_track_id = 5;
    keep.episodes[0].downloaded_path = "C:/cache/ep-1.mp3";
    require(reconcile_feed(keep, std::vector<DevicePodcastTrack>{}, only({"C:/cache/ep-1.mp3"})), "A lost track must report a change");
    require(keep.episodes[0].ipod_db_track_id == 0, "The stale track link was not cleared");
    require(keep.episodes[0].status == std::string(podcast_status_downloaded),
            "An existing file must fall back to downloaded");

    // The file is gone as well.
    auto gone = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    gone.episodes[0].status = std::string(podcast_status_downloaded);
    gone.episodes[0].downloaded_path = "C:/cache/gone.mp3";
    require(reconcile_feed(gone, std::vector<DevicePodcastTrack>{}, only({})), "A missing file must report a change");
    require(gone.episodes[0].downloaded_path.empty(), "The path of a missing file was not cleared");
    require(gone.episodes[0].status == std::string(podcast_status_not_downloaded),
            "A missing file must fall back to not_downloaded");

    // A running transfer keeps its transient state.
    auto running = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    running.episodes[0].status = std::string(podcast_status_downloading);
    running.episodes[0].downloaded_path = "C:/cache/partial.mp3";
    require(!reconcile_feed(running, std::vector<DevicePodcastTrack>{}, only({})), "A running transfer must not change");
    require(running.episodes[0].status == std::string(podcast_status_downloading),
            "A running transfer must keep its status");

    // An untouched episode reports no change at all.
    auto fresh = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3")});
    require(!reconcile_feed(fresh, std::vector<DevicePodcastTrack>{}, only({})), "A clean episode must not report a change");
}

void listened_checks() {
    PodcastEpisode entry;
    require(!episode_was_listened(entry), "An unheard episode must not count as listened");
    entry.play_count = 2;
    require(episode_was_listened(entry), "A play count must count as listened");
    entry.listened_override = false;
    require(!episode_was_listened(entry), "A negative override must win");
    entry.listened_override = true;
    entry.play_count = 0;
    require(episode_was_listened(entry), "A positive override must win");
    entry.listened_override.reset();
    const auto silent = podcast_track(1, "Folge", "Sendung");
    require(!episode_was_listened(entry, &silent), "A silent track must not count as listened");
    auto played = silent;
    played.recent_play_count = 1;
    require(episode_was_listened(entry, &played), "A recent play on the device must count");
}

// ── reading the columns from a real device database ──────────────────────
using Bytes = std::vector<std::uint8_t>;
using deintunes::ipod::RecordDocument;

void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index)
        bytes.at(at + index) = static_cast<std::uint8_t>(value >> (8 * index));
}

Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size);
    std::copy_n(magic, 4, bytes.begin());
    put(bytes, 4, static_cast<std::uint32_t>(size));
    return bytes;
}

Bytes dataset(std::uint32_t type, const char* magic, const std::vector<Bytes>& records) {
    auto out = header("mhsd", 16);
    put(out, 12, type);
    auto list = header(magic, 12);
    put(list, 8, static_cast<std::uint32_t>(records.size()));
    out.insert(out.end(), list.begin(), list.end());
    for (const auto& record : records) out.insert(out.end(), record.begin(), record.end());
    put(out, 8, static_cast<std::uint32_t>(out.size()));
    return out;
}

Bytes track_row(std::uint32_t id, std::uint32_t media_type, const char* title, const char* album,
                const char* enclosure, std::uint32_t plays, std::uint32_t last_played_mac) {
    RecordDocument row;
    row.header = header("mhit", 624);
    deintunes::ipod::set_record_unsigned(row, "track_id", id);
    deintunes::ipod::set_record_unsigned(row, "media_type", media_type);
    deintunes::ipod::set_record_unsigned(row, "play_count_1", plays);
    deintunes::ipod::set_record_unsigned(row, "last_played", last_played_mac);
    row.metadata = {deintunes::ipod::write_mhod_text(1, title),
                    deintunes::ipod::write_mhod_text(3, album)};
    // Type 15 is a UTF-8 URL MHOD, not one of the standard text types.
    if (enclosure) row.metadata.push_back(deintunes::ipod::write_mhod_url(15, enclosure));
    return deintunes::ipod::write_record(row);
}

Bytes device_database() {
    // 1700000000 is 3782844800 in Mac seconds.
    const std::vector<Bytes> tracks{
        track_row(1, 0x04, "Folge 1", "Sendung", "https://example.invalid/ep-1.mp3", 4, 3782844800),
        track_row(2, 0x01, "Song", "Album", nullptr, 0, 0),
        track_row(3, 0x04, "Folge 2", "Sendung", nullptr, 0, 0)};
    auto root = header("mhbd", 244);
    put(root, 12, 0);
    put(root, 16, 79);
    put(root, 20, 2);
    for (const auto& child : {dataset(1, "mhlt", tracks), dataset(2, "mhlp", {})})
        root.insert(root.end(), child.begin(), child.end());
    put(root, 8, static_cast<std::uint32_t>(root.size()));
    return root;
}

deintunes::ipod::DeviceTimeContext ipod_time() {
    return deintunes::ipod::DeviceTimeContext::utc();
}

void write_bytes(const std::filesystem::path& file, const std::vector<std::uint8_t>& bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// The device clock decides how a Mac timestamp becomes a Unix one. Measured on
// a real iPod mini: header offset 7200 (UTC+2).
void device_time_checks(const std::filesystem::path& base) {
    const auto root = base / "clock-ipod";
    std::filesystem::create_directories(root / "iPod_Control" / "iTunes");
    std::filesystem::create_directories(root / "iPod_Control" / "Device");
    const auto database = root / "iPod_Control" / "iTunes" / "iTunesDB";
    std::vector<std::uint8_t> header(0x70, 0);
    std::copy_n("mhbd", 4, header.begin());
    put(header, 0x6c, 7200);
    write_bytes(database, header);
    // A Preferences file whose size the reference does not know: the header wins.
    write_bytes(root / "iPod_Control" / "Device" / "Preferences", std::vector<std::uint8_t>(2876, 0));

    auto context = read_device_time(root, database);
    require(context.source() == deintunes::ipod::TimeContextSource::database_header,
            "The database offset was not used");
    require(context.offset_at_unix(1702390475) == 7200, "The offset is wrong");
    // 3785242475 is the Mac timestamp the device recorded for a played episode.
    require(context.mac_to_unix(3785242475U) == 1702390475,
            "The device-local timestamp was not converted with the header offset");

    // A known Preferences layout wins over the header.
    std::vector<std::uint8_t> preferences(2892, 0);
    preferences[0xB10] = 0x1D; // ((0x1D - 0x19) >> 1) * 3600 + 3600 = 10800
    write_bytes(root / "iPod_Control" / "Device" / "Preferences", preferences);
    context = read_device_time(root, database);
    require(context.source() == deintunes::ipod::TimeContextSource::device_preferences,
            "A usable Preferences zone was ignored");
    require(context.offset_at_unix(1702390475) == 10800, "The Preferences offset is wrong");

    // Nothing usable at all: UTC, never a guess.
    std::error_code ignored;
    std::filesystem::remove(root / "iPod_Control" / "Device" / "Preferences", ignored);
    std::filesystem::remove(database, ignored);
    context = read_device_time(root, database);
    require(context.source() == deintunes::ipod::TimeContextSource::utc, "A missing device must mean UTC");
    std::filesystem::remove_all(root, ignored);
}

void device_read_checks() {
    const auto database = deintunes::ipod::read_database(device_database());
    const auto tracks = read_device_podcast_tracks(database);
    require(tracks.size() == 3, "The database rows were not read");
    require(tracks[0].track_id == 1 && tracks[0].media_type == 0x04, "track_id or media_type is wrong");
    require(tracks[0].title == "Folge 1" && tracks[0].album == "Sendung", "The MHOD texts are wrong");
    require(tracks[0].enclosure_url == "https://example.invalid/ep-1.mp3",
            "The enclosure URL was not read");
    require(tracks[0].play_count == 4, "The play count was not read");
    require(tracks[0].last_played == ipod_time().mac_to_unix(3782844800),
            "The Mac timestamp was not converted to Unix seconds");
    require(tracks[1].enclosure_url.empty() && tracks[2].enclosure_url.empty(),
            "A missing enclosure must stay empty");

    // The whole feed against the real rows: only the podcast episode matches.
    auto feed = feed_with({episode("ep-1", "Folge 1", "https://example.invalid/ep-1.mp3"),
                           episode("ep-2", "Song", "https://example.invalid/song.mp3")});
    require(reconcile_feed(feed, tracks), "The device rows did not reconcile");
    require(feed.episodes[0].status == std::string(podcast_status_on_ipod) &&
                feed.episodes[0].ipod_db_track_id == 1,
            "The podcast episode was not linked to its track");
    require(feed.episodes[0].play_count == 4, "The stored play count was not taken over");
    require(feed.episodes[1].status == std::string(podcast_status_not_downloaded) &&
                feed.episodes[1].ipod_db_track_id == 0,
            "A music track must not be linked to an episode");
}

// ── JSON probe for the reference parity harness ───────────────────────────
// One request per line: a feed, the device tracks and which local files exist.
// One answer per line: the resulting episode state and whether it changed.
std::string utf8(const QString& value) { return value.toUtf8().toStdString(); }

QJsonObject to_json(const PodcastEpisode& source) {
    QJsonObject row;
    row.insert("guid", QString::fromStdString(source.guid));
    row.insert("title", QString::fromStdString(source.title));
    row.insert("audio_url", QString::fromStdString(source.audio_url));
    row.insert("status", QString::fromStdString(source.status));
    row.insert("downloaded_path", QString::fromStdString(source.downloaded_path));
    row.insert("ipod_db_track_id", static_cast<qint64>(source.ipod_db_track_id));
    row.insert("play_count", static_cast<qint64>(source.play_count));
    row.insert("last_played", static_cast<qint64>(source.last_played));
    if (source.listened_override) row.insert("listened_override", *source.listened_override);
    else row.insert("listened_override", QJsonValue(QJsonValue::Null));
    return row;
}

void probe() {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(line));
        const auto request = document.object();
        PodcastFeed feed;
        feed.title = utf8(request.value("feed_title").toString());
        for (const auto& entry : request.value("episodes").toArray()) {
            const auto row = entry.toObject();
            PodcastEpisode episode;
            episode.guid = utf8(row.value("guid").toString());
            episode.title = utf8(row.value("title").toString());
            episode.audio_url = utf8(row.value("audio_url").toString());
            episode.status = utf8(row.value("status").toString());
            episode.downloaded_path = utf8(row.value("downloaded_path").toString());
            episode.ipod_db_track_id = static_cast<std::uint32_t>(row.value("ipod_db_track_id").toInteger());
            episode.play_count = static_cast<std::uint32_t>(row.value("play_count").toInteger());
            episode.last_played = static_cast<std::int64_t>(row.value("last_played").toInteger());
            const auto override = row.value("listened_override");
            if (!override.isNull() && !override.isUndefined())
                episode.listened_override = override.toBool();
            feed.episodes.push_back(std::move(episode));
        }
        std::vector<DevicePodcastTrack> tracks;
        for (const auto& entry : request.value("tracks").toArray()) {
            const auto row = entry.toObject();
            DevicePodcastTrack track;
            track.track_id = static_cast<std::uint32_t>(row.value("track_id").toInteger());
            track.media_type = static_cast<std::uint32_t>(row.value("media_type").toInteger());
            track.title = utf8(row.value("title").toString());
            track.album = utf8(row.value("album").toString());
            track.enclosure_url = utf8(row.value("enclosure_url").toString());
            track.play_count = static_cast<std::uint32_t>(row.value("play_count").toInteger());
            track.recent_play_count = static_cast<std::uint32_t>(row.value("recent_play_count").toInteger());
            track.last_played = static_cast<std::int64_t>(row.value("last_played").toInteger());
            tracks.push_back(std::move(track));
        }
        std::set<std::string> existing;
        for (const auto& entry : request.value("existing_paths").toArray())
            existing.insert(utf8(entry.toString()));

        const auto changed = reconcile_feed(feed, tracks, [&existing](const std::string& path) {
            return existing.count(path) != 0;
        });
        QJsonArray episodes;
        for (const auto& entry : feed.episodes) episodes.append(to_json(entry));
        QJsonObject answer;
        answer.insert("changed", changed);
        answer.insert("episodes", episodes);
        std::cout << QJsonDocument(answer).toJson(QJsonDocument::Compact).toStdString() << '\n';
    }
}

void device_only_shows() {
    // The podcast page lists what the device holds, not only the subscriptions this PC
    // knows: tracks no feed claims become a show of their own (podcastTree.py groups
    // the device's podcast tracks by show). They must never become a subscription.
    std::vector<PodcastFeed> feeds(1);
    feeds[0].feed_url = "https://example.invalid/abo.xml";
    feeds[0].title = "Abonniert";
    feeds[0].episodes = {episode("gemeldet", "Abonnierte Folge", "")};
    feeds[0].episodes[0].ipod_db_track_id = 7;

    std::vector<DevicePodcastTrack> tracks{
        podcast_track(7, "Abonnierte Folge", "Abonniert"),
        podcast_track(8, "Alte Folge", "Otherworld", "https://example.invalid/8.mp3"),
        podcast_track(9, "Neueste Folge", "Otherworld", "https://example.invalid/9.mp3"),
        podcast_track(10, "Einzelstück", "The Daily")};
    tracks[1].media_type = 0x04;
    tracks[1].date_added = 1700000000;
    tracks[2].date_added = 1700086400;
    tracks[3].date_added = 1690000000;
    // A music track of the same album name is not a podcast row.
    tracks.push_back(podcast_track(11, "Song", "Otherworld"));
    tracks.back().media_type = 0x01;

    const auto shows = device_only_podcast_feeds(tracks, feeds);
    require(shows.size() == 2, "the device's unclaimed shows were not grouped: " +
                                   std::to_string(shows.size()));
    require(shows[0].title == "Otherworld" && shows[1].title == "The Daily",
            "the derived shows are not ordered by name");
    require(shows[0].device_only && shows[0].feed_url.empty(),
            "a derived show must not look like a subscription");
    require(shows[0].episodes.size() == 2,
            "an episode of a subscribed show leaked into the derived list");
    require(shows[0].episodes[0].ipod_db_track_id == 9 &&
                shows[0].episodes[0].status == std::string(podcast_status_on_ipod),
            "the derived episodes are not the device's own, newest first");
    require(shows[1].episodes.size() == 1 && shows[1].episodes[0].guid == "device:10",
            "a derived episode has no stable identity");
    std::cout << "device-only shows ok\n";
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && QByteArray(argv[1]) == "--probe") {
        probe();
        return 0;
    }
    try {
        matching_checks();
        playback_checks();
        removal_checks();
        listened_checks();
        device_read_checks();
        device_only_shows();
        device_time_checks(std::filesystem::temp_directory_path() /
                           ("deintunes-device-time-" + std::to_string(std::random_device{}())));
        std::cout << "Validated podcast reconciliation: matcher rules, playback takeover, "
                     "device columns and the shows the device carries without a "
                     "subscription\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
