// SPDX-License-Identifier: MIT
// Podcast subscription store: round trip, stored subset, merge and rejection.
#include "podcast_store.hpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>

using namespace deintunes::desktop::qt;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-podcast-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
PodcastEpisode episode(std::string guid, std::string title, std::int64_t published) {
    PodcastEpisode value;
    value.guid = std::move(guid);
    value.title = std::move(title);
    value.audio_url = "https://example.invalid/" + value.guid + ".mp3";
    value.pub_date = published;
    value.duration_seconds = 600;
    value.size_bytes = 4096;
    return value;
}
PodcastFeed feed() {
    PodcastFeed value;
    value.feed_url = "https://example.invalid/feed.xml";
    value.title = "Sendung";
    value.author = "Netzwerk";
    value.artwork_url = "https://example.invalid/cover.jpg?jpg";
    value.category = "News";
    value.language = "de-de";
    value.episode_slots = 5;
    value.fill_mode = "next";
    value.clear_when_listened = true;
    value.clear_older_than = "1_week";
    value.clear_method = "replace";
    value.favorite = true;
    auto downloaded = episode("ep-1", "Folge 1", 1700000000);
    downloaded.status = std::string(podcast_status_downloaded);
    downloaded.downloaded_path = "C:/cache/ep1.mp3";
    downloaded.play_count = 2;
    downloaded.last_played = 1700000500;
    downloaded.disliked = true;
    auto on_ipod = episode("ep-2", "Folge 2", 1700000100);
    on_ipod.status = std::string(podcast_status_on_ipod);
    on_ipod.ipod_db_track_id = 987654;
    on_ipod.listened_override = true;
    value.episodes.push_back(downloaded);
    value.episodes.push_back(on_ipod);
    value.episodes.push_back(episode("ep-3", "Folge 3 ohne Zustand", 1700000200));
    return value;
}

void checks() {
    Temporary temp;
    const auto root = temp.path / "ipod";
    require(load_subscriptions(root).empty(), "A missing file must load as an empty list");

    save_subscriptions(root, std::vector<PodcastFeed>{feed()});
    const auto file = podcast_subscriptions_path(root);
    require(std::filesystem::is_regular_file(file), "The subscriptions file was not written");
    require(!std::filesystem::exists(file.parent_path() / (file.filename().string() + ".deintunes-tmp")),
        "A temporary file was left behind");

    const auto loaded = load_subscriptions(root);
    require(loaded.size() == 1, "The stored feed was not loaded");
    // A show the device merely carries is derived from its database and must never be
    // written as a subscription (it has no feed address).
    {
        auto derived = feed();
        derived.title = "Nur auf dem iPod";
        derived.feed_url.clear();
        derived.device_only = true;
        save_subscriptions(root, std::vector<PodcastFeed>{feed(), derived});
        const auto after = load_subscriptions(root);
        require(after.size() == 1 && after.front().title == "Sendung",
                "A derived show was stored as a subscription");
    }
    const auto& restored = loaded.front();
    require(restored.title == "Sendung" && restored.author == "Netzwerk", "Feed metadata was lost");
    require(restored.artwork_url == "https://example.invalid/cover.jpg?jpg", "Artwork URL was not normalized");
    require(restored.episode_slots == 5 && restored.fill_mode == "next" && restored.clear_when_listened &&
                restored.clear_older_than == "1_week" && restored.clear_method == "replace",
        "Per-feed settings were lost");
    require(restored.favorite, "The favorite mark was lost");
    require(restored.episodes.size() == 2, "Episodes without local state must not be stored");
    for (const auto& entry : restored.episodes) require(entry.guid != "ep-3", "A stateless episode was stored");
    const PodcastEpisode* downloaded = nullptr;
    const PodcastEpisode* on_ipod = nullptr;
    for (const auto& entry : restored.episodes) {
        if (entry.guid == "ep-1") downloaded = &entry;
        if (entry.guid == "ep-2") on_ipod = &entry;
    }
    require(downloaded && on_ipod, "Stored episodes are missing");
    require(downloaded->status == std::string(podcast_status_downloaded) &&
                downloaded->downloaded_path == "C:/cache/ep1.mp3" && downloaded->play_count == 2 &&
                downloaded->last_played == 1700000500,
        "Downloaded episode state was lost");
    require(downloaded->disliked, "The dislike mark was lost");
    require(on_ipod->status == std::string(podcast_status_on_ipod) && on_ipod->ipod_db_track_id == 987654 &&
                on_ipod->listened_override.has_value() && *on_ipod->listened_override,
        "On-iPod episode state was lost");

    // Upsert replaces in place; remove reports whether the feed existed.
    auto feeds = loaded;
    auto updated = feed();
    updated.title = "Sendung neu";
    upsert_feed(feeds, updated);
    require(feeds.size() == 1 && feeds.front().title == "Sendung neu", "Upsert did not replace the feed");
    require(!remove_feed(feeds, "https://example.invalid/other.xml"), "Remove reported a missing feed");
    require(remove_feed(feeds, "https://example.invalid/feed.xml") && feeds.empty(), "Remove kept the feed");

    // Refresh keeps local state, keeps vanished episodes that still matter and
    // takes the fetched metadata.
    {
        auto existing = feed();
        auto fetched = feed();
        fetched.title = "Sendung aktuell";
        fetched.language = "";
        fetched.category = "";
        fetched.last_refreshed = 1800000000.0;
        // A refreshed feed carries the parser default; the stored mark must survive.
        fetched.favorite = false;
        fetched.episodes.clear();
        auto first = episode("ep-1", "Folge 1", 1700000000);
        fetched.episodes.push_back(first);
        fetched.episodes.push_back(episode("ep-9", "Neue Folge", 1700000900));
        const auto merged = merge_fetched_feed(existing, fetched);
        require(merged.title == "Sendung aktuell", "Fetched title did not win");
        require(merged.language == "de-de" && merged.category == "News",
            "Empty fetched metadata replaced stored values");
        require(merged.last_refreshed == 1800000000.0, "Refresh timestamp was not taken from the fetched feed");
        require(merged.episode_slots == 5 && merged.fill_mode == "next", "Per-feed settings were lost on merge");
        require(merged.favorite, "The favorite mark was lost on merge");
        require(merged.episodes.size() == 3, "Merge lost or invented episodes");
        require(merged.episodes.front().guid == "ep-1" &&
                    merged.episodes.front().status == std::string(podcast_status_downloaded) &&
                    merged.episodes.front().play_count == 2,
            "Merge dropped the local episode state");
        require(merged.episodes.front().disliked, "The dislike mark was lost on merge");
        require(merged.episodes[1].guid == "ep-9", "New episodes must keep the feed order");
        require(merged.episodes[2].guid == "ep-2" &&
                    merged.episodes[2].status == std::string(podcast_status_on_ipod),
            "A vanished on-iPod episode was dropped");
    }

    // A malformed file is rejected and left untouched.
    {
        const auto broken = temp.path / "broken";
        std::filesystem::create_directories(podcast_subscriptions_path(broken).parent_path());
        { std::ofstream out(podcast_subscriptions_path(broken), std::ios::binary); out << "not json"; }
        bool rejected = false;
        try { (void)load_subscriptions(broken); } catch (const std::exception&) { rejected = true; }
        require(rejected, "A malformed subscriptions file was accepted");
        std::ifstream in(podcast_subscriptions_path(broken), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        require(text == "not json", "A rejected file was modified");
    }

    // ── host-owned store (podcasts/local_store.py) ─────────────────────────
    {
        const auto library = temp.path / "data" / "library";
        const auto target = local_podcast_subscriptions_path(library);
        require(target == library / "podcasts" / "subscriptions.json",
                "The host store does not use <library>/podcasts/subscriptions.json");
        require(load_local_subscriptions(library).empty(),
                "A missing host file must load as an empty list");
        // The reference keeps these beside the feed list; the port must not drop them.
        std::filesystem::create_directories(target.parent_path());
        {
            std::ofstream out(target, std::ios::binary);
            out << R"({"version":1,"download_directory":"D:/audio",)"
                   R"("download_roots":["D:/audio"],"imported_devices":["X1"],"feeds":[]})";
        }
        auto host_feed = feed();
        host_feed.description = "Beschreibung";
        // An episode that is really on disk keeps its downloaded state, one that is not
        // loses the transient on-device status.
        const auto present = temp.path / "episode.mp3";
        { std::ofstream out(present, std::ios::binary); out << "audio"; }
        host_feed.episodes[1].downloaded_path = present.string();
        save_local_subscriptions(library, std::vector<PodcastFeed>{host_feed});
        const auto after = load_local_subscriptions(library);
        require(after.size() == 1 && after.front().episodes.size() == 3,
                "The host file must keep every episode, not only the local ones");
        require(after.front().description == "Beschreibung", "The feed description was lost");
        // local_store.py:194-204 keeps the accepted document before replacing it.
        const auto previous = target.parent_path() / "subscriptions.previous.json";
        require(std::filesystem::is_regular_file(previous),
                "The host store did not keep the previous document");
        const PodcastEpisode* was_on_ipod = nullptr;
        const PodcastEpisode* never_on_ipod = nullptr;
        for (const auto& entry : after.front().episodes) {
            require(entry.ipod_db_track_id == 0, "A device track id reached the host file");
            if (entry.guid == "ep-2") was_on_ipod = &entry;
            if (entry.guid == "ep-3") never_on_ipod = &entry;
        }
        require(was_on_ipod && was_on_ipod->status == std::string(podcast_status_downloaded),
                "A present file did not become a downloaded host episode");
        require(never_on_ipod && never_on_ipod->status == std::string(podcast_status_not_downloaded),
                "A missing file kept the transient on-iPod status");
        // A raw read proves the untouched keys really stayed in the document.
        std::ifstream in(target, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        require(text.find("download_directory") != std::string::npos &&
                    text.find("download_roots") != std::string::npos &&
                    text.find("imported_devices") != std::string::npos,
                "Keys the reference stores beside the list were dropped");
        // A malformed host file is refused instead of being overwritten.
        {
            std::ofstream out(target, std::ios::binary | std::ios::trunc);
            out << "not json";
        }
        bool rejected = false;
        try {
            save_local_subscriptions(library, std::vector<PodcastFeed>{host_feed});
        } catch (const std::exception&) {
            rejected = true;
        }
        require(rejected, "A malformed host file was overwritten");
        std::ifstream kept(target, std::ios::binary);
        const std::string kept_text((std::istreambuf_iterator<char>(kept)), std::istreambuf_iterator<char>());
        require(kept_text == "not json", "A rejected host file was modified");
        require(std::filesystem::is_regular_file(previous),
                "A rejected write removed the previous document");
    }

    // ── The very first save creates the document. ──
    {
        // Reading the target before it existed made the first subscription throw,
        // so nothing was ever written and every subscription looked "not saved".
        const auto fresh = temp.path / "fresh" / "library";
        auto first = feed();
        save_local_subscriptions(fresh, std::vector<PodcastFeed>{first});
        require(std::filesystem::exists(local_podcast_subscriptions_path(fresh)),
                "the first save did not create subscriptions.json");
        const auto reloaded = load_local_subscriptions(fresh);
        require(reloaded.size() == 1 && reloaded.front().episodes.size() == 3,
                "the first save did not store the feed");
    }

    // ── A second save replaces the previous document instead of failing. ──
    // local_store.py:194-204 keeps each accepted document; a plain copy fails on
    // Windows when subscriptions.previous.json already exists.
    {
        const auto twice = temp.path / "twice" / "library";
        auto first = feed();
        save_local_subscriptions(twice, std::vector<PodcastFeed>{first});
        first.title = "Zweiter Lauf";
        std::string failure;
        bool rejected = false;
        try {
            save_local_subscriptions(twice, std::vector<PodcastFeed>{first});
        } catch (const std::exception& error) {
            rejected = true;
            failure = error.what();
        }
        require(!rejected, ("the second save failed: " + failure).c_str());
        const auto reloaded = load_local_subscriptions(twice);
        require(reloaded.size() == 1 && reloaded.front().title == "Zweiter Lauf",
                "the second save did not replace the document");
        require(std::filesystem::is_regular_file(
                    local_podcast_subscriptions_path(twice).parent_path() /
                    "subscriptions.previous.json"),
                "the second save did not keep the previous document");
    }
}

QJsonObject to_json(const PodcastEpisode& episode) {
    QJsonObject row;
    row.insert("guid", QString::fromStdString(episode.guid));
    row.insert("title", QString::fromStdString(episode.title));
    row.insert("audio_url", QString::fromStdString(episode.audio_url));
    row.insert("pub_date", static_cast<qint64>(episode.pub_date));
    row.insert("duration_seconds", static_cast<qint64>(episode.duration_seconds));
    row.insert("status", QString::fromStdString(episode.status));
    row.insert("downloaded_path", QString::fromStdString(episode.downloaded_path));
    row.insert("ipod_db_track_id", static_cast<qint64>(episode.ipod_db_track_id));
    row.insert("play_count", static_cast<qint64>(episode.play_count));
    row.insert("last_played", static_cast<qint64>(episode.last_played));
    if (episode.listened_override) row.insert("listened_override", *episode.listened_override);
    else row.insert("listened_override", QJsonValue(QJsonValue::Null));
    return row;
}
QJsonObject to_json(const PodcastFeed& feed) {
    QJsonObject row;
    row.insert("feed_url", QString::fromStdString(feed.feed_url));
    row.insert("title", QString::fromStdString(feed.title));
    row.insert("author", QString::fromStdString(feed.author));
    row.insert("artwork_url", QString::fromStdString(feed.artwork_url));
    row.insert("artwork_path", QString::fromStdString(feed.artwork_path));
    row.insert("category", QString::fromStdString(feed.category));
    row.insert("language", QString::fromStdString(feed.language));
    row.insert("last_refreshed", feed.last_refreshed);
    QJsonArray episodes;
    for (const auto& entry : feed.episodes) episodes.append(to_json(entry));
    row.insert("episodes", episodes);
    row.insert("episode_slots", static_cast<qint64>(feed.episode_slots));
    row.insert("fill_mode", QString::fromStdString(feed.fill_mode));
    row.insert("clear_when_listened", feed.clear_when_listened);
    row.insert("clear_older_than", QString::fromStdString(feed.clear_older_than));
    row.insert("clear_method", QString::fromStdString(feed.clear_method));
    return row;
}
std::filesystem::path argument(const char* value) {
#ifdef _WIN32
    return std::filesystem::path(QString::fromLocal8Bit(value).toStdWString());
#else
    return std::filesystem::path(QString::fromLocal8Bit(value).toUtf8().constData());
#endif
}
} // namespace

int main(int argc, char** argv) {
    // Reference parity harness: --load <root> prints the stored document,
    // --save <root> writes the fixed fixture feed.
    if (argc >= 3 && QByteArray(argv[1]) == "--load") {
        const auto feeds = load_subscriptions(argument(argv[2]));
        QJsonArray array;
        for (const auto& entry : feeds) array.append(to_json(entry));
        QJsonObject document;
        document.insert("version", 1);
        document.insert("feeds", array);
        std::cout << QJsonDocument(document).toJson(QJsonDocument::Compact).constData() << '\n';
        return 0;
    }
    if (argc >= 3 && QByteArray(argv[1]) == "--save") {
        try {
            save_subscriptions(argument(argv[2]), std::vector<PodcastFeed>{feed()});
            std::cout << "{\"ok\":true}\n";
            return 0;
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
    try {
        checks();
        std::cout << "Validated podcast subscriptions: stored subset, round trip, upsert, merge and rejection\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}