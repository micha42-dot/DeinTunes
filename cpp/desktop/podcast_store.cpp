// SPDX-License-Identifier: MIT
// On-device podcast subscriptions. The JSON document is
// {"version": 1, "feeds": [...]} with the stored subset of each model.
#include "podcast_store.hpp"
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <fstream>
#include <map>
#include <stdexcept>

namespace deintunes::desktop::qt {
namespace {
[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(what); }

bool has_local_state(const PodcastEpisode& episode) {
    return episode.status == podcast_status_downloaded || episode.status == podcast_status_downloading ||
           episode.status == podcast_status_on_ipod || episode.play_count > 0 || episode.last_played > 0 ||
           episode.listened_override.has_value() || episode.disliked || episode.archived;
}
std::string text_of(const QJsonObject& row, const char* key) {
    const auto value = row.value(QLatin1String(key));
    return value.isString() ? value.toString().toStdString() : std::string{};
}
qint64 number_of(const QJsonObject& row, const char* key, qint64 fallback = 0) {
    const auto value = row.value(QLatin1String(key));
    return value.isDouble() ? static_cast<qint64>(value.toDouble()) : fallback;
}
std::optional<std::uint32_t> positive_number(const QJsonObject& row, const char* key) {
    const auto value = number_of(row, key, 0);
    if (value <= 0 || value > 0xffffffffLL) return std::nullopt;
    return static_cast<std::uint32_t>(value);
}

QJsonObject episode_to_json(const PodcastEpisode& episode) {
    // Exactly the stored subset: no description, size or episode numbers; they
    // come back from the feed on the next refresh.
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
    row.insert("disliked", episode.disliked);
    if (episode.archived) row.insert("archived", true);
    return row;
}

PodcastEpisode episode_from_json(const QJsonObject& row) {
    PodcastEpisode episode;
    episode.guid = text_of(row, "guid");
    if (episode.guid.empty()) fail("Stored podcast episode has no GUID");
    episode.title = text_of(row, "title");
    episode.description = text_of(row, "description");
    episode.audio_url = text_of(row, "audio_url");
    episode.pub_date = number_of(row, "pub_date");
    episode.duration_seconds =
        static_cast<std::uint32_t>(std::clamp<qint64>(number_of(row, "duration_seconds"), 0, 0xffffffffLL));
    episode.size_bytes =
        static_cast<std::uint32_t>(std::clamp<qint64>(number_of(row, "size_bytes"), 0, 0xffffffffLL));
    episode.episode_number = positive_number(row, "episode_number");
    episode.season_number = positive_number(row, "season_number");
    episode.status = text_of(row, "status");
    if (episode.status.empty()) episode.status = std::string(podcast_status_not_downloaded);
    episode.downloaded_path = text_of(row, "downloaded_path");
    episode.ipod_db_track_id = static_cast<std::uint32_t>(
        std::clamp<qint64>(number_of(row, "ipod_db_track_id", number_of(row, "ipod_db_id")), 0, 0xffffffffLL));
    episode.play_count = static_cast<std::uint32_t>(
        std::clamp<qint64>(number_of(row, "play_count"), 0, 0xffffffffLL));
    episode.last_played = number_of(row, "last_played");
    const auto override = row.value(QLatin1String("listened_override"));
    if (override.isBool()) episode.listened_override = override.toBool();
    episode.disliked = row.value(QLatin1String("disliked")).toBool(false);
    episode.archived = row.value("archived").toBool(false);
    return episode;
}

QJsonObject feed_to_json(const PodcastFeed& feed) {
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
    for (const auto& episode : feed.episodes)
        if (has_local_state(episode)) episodes.append(episode_to_json(episode));
    row.insert("episodes", episodes);
    row.insert("episode_slots", static_cast<qint64>(feed.episode_slots));
    row.insert("fill_mode", QString::fromStdString(feed.fill_mode));
    row.insert("clear_when_listened", feed.clear_when_listened);
    row.insert("clear_older_than", QString::fromStdString(feed.clear_older_than));
    row.insert("clear_method", QString::fromStdString(feed.clear_method));
    row.insert("favorite", feed.favorite);
    return row;
}

PodcastFeed feed_from_json(const QJsonObject& row) {
    PodcastFeed feed;
    feed.feed_url = text_of(row, "feed_url");
    if (feed.feed_url.empty()) fail("Stored podcast feed has no URL");
    feed.title = text_of(row, "title");
    feed.author = text_of(row, "author");
    feed.description = text_of(row, "description");
    feed.artwork_url = normalize_artwork_url(text_of(row, "artwork_url"));
    feed.artwork_path = text_of(row, "artwork_path");
    feed.category = text_of(row, "category");
    feed.language = text_of(row, "language");
    feed.last_refreshed = row.value(QLatin1String("last_refreshed")).toDouble(0.0);
    if (const auto value = positive_number(row, "episode_slots")) feed.episode_slots = *value;
    const auto fill_mode = text_of(row, "fill_mode");
    if (!fill_mode.empty()) feed.fill_mode = fill_mode;
    feed.clear_when_listened = row.value(QLatin1String("clear_when_listened")).toBool(false);
    const auto older = text_of(row, "clear_older_than");
    if (!older.empty()) feed.clear_older_than = older;
    const auto method = text_of(row, "clear_method");
    if (!method.empty()) feed.clear_method = method;
    feed.favorite = row.value(QLatin1String("favorite")).toBool(false);
    for (const auto& value : row.value(QLatin1String("episodes")).toArray())
        if (value.isObject()) feed.episodes.push_back(episode_from_json(value.toObject()));
    return feed;
}

// Episode of the host file (local_store.py:232-238): the whole catalog survives for
// offline browsing, a device track id belongs to one iPod and is therefore zeroed,
// and a transient status is resolved against the disk instead of being trusted.
QJsonObject local_episode_to_json(const PodcastEpisode& episode) {
    auto row = episode_to_json(episode);
    row.insert("description", QString::fromStdString(episode.description));
    row.insert("size_bytes", static_cast<qint64>(episode.size_bytes));
    row.insert("episode_number", episode.episode_number
                                     ? QJsonValue(static_cast<qint64>(*episode.episode_number))
                                     : QJsonValue(QJsonValue::Null));
    row.insert("season_number", episode.season_number
                                    ? QJsonValue(static_cast<qint64>(*episode.season_number))
                                    : QJsonValue(QJsonValue::Null));
    row.insert("ipod_db_track_id", 0);
    auto status = episode.status;
    if (status == podcast_status_on_ipod || status == podcast_status_downloading) {
        std::error_code error;
        const bool present = !episode.downloaded_path.empty() &&
                             std::filesystem::is_regular_file(
                                 std::filesystem::path(episode.downloaded_path), error) &&
                             !error;
        status = present ? std::string(podcast_status_downloaded)
                         : std::string(podcast_status_not_downloaded);
    }
    row.insert("status", QString::fromStdString(status));
    return row;
}

QJsonObject local_feed_to_json(const PodcastFeed& feed) {
    // Same metadata and storage rules as the device file, but every episode and the
    // description the host store keeps at the feed level (local_store.py:226-227).
    auto row = feed_to_json(feed);
    row.insert("description", QString::fromStdString(feed.description));
    QJsonArray episodes;
    for (const auto& episode : feed.episodes) episodes.append(local_episode_to_json(episode));
    row.insert("episodes", episodes);
    return row;
}

std::string read_text(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) fail("Cannot read the podcast subscriptions file");
    const auto end = input.tellg();
    // A real host catalogue is large: the reference stores every episode for offline
    // browsing (29 MB is a measured example), so the guard only rejects files that
    // cannot be a subscription document.
    if (end < 0 || static_cast<std::uintmax_t>(end) > 256ULL * 1024 * 1024)
        fail("The podcast subscriptions file exceeds the size limit");
    input.seekg(0);
    std::string text(static_cast<std::size_t>(end), '\0');
    if (!text.empty() && !input.read(text.data(), static_cast<std::streamsize>(text.size())))
        fail("Cannot read the podcast subscriptions file");
    return text;
}

QJsonObject document_of(const std::string& text) {
    QJsonParseError parse_error;
    const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(text), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject())
        fail("The podcast subscriptions file is malformed; it was left unchanged");
    return document.object();
}

QJsonObject read_document(const std::filesystem::path& file) { return document_of(read_text(file)); }

std::vector<PodcastFeed> feeds_of(const QJsonObject& document) {
    const auto feeds = document.value(QLatin1String("feeds"));
    if (!feeds.isArray())
        fail("The podcast subscriptions file has no feed list; it was left unchanged");
    std::vector<PodcastFeed> result;
    for (const auto& value : feeds.toArray())
        if (value.isObject()) result.push_back(feed_from_json(value.toObject()));
    return result;
}

void write_bytes(const std::filesystem::path& target, const QByteArray& bytes) {
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    if (error) fail("Cannot create the podcast folder: " + error.message());
    const auto temporary = target.parent_path() / (target.filename().string() + ".deintunes-tmp");
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) fail("Cannot create the temporary subscriptions file");
        out.write(bytes.constData(), bytes.size());
        out.flush();
        if (!out) fail("Cannot write the temporary subscriptions file");
    }
    std::filesystem::rename(temporary, target, error);
    if (error) {
        // Replacing an existing file is not reliable on every filesystem.
        error.clear();
        std::filesystem::remove(target, error);
        error.clear();
        std::filesystem::rename(temporary, target, error);
        if (error) {
            error.clear();
            std::filesystem::remove(temporary, error);
            fail("Cannot replace the podcast subscriptions file");
        }
    }
}

void write_document(const std::filesystem::path& target, const QJsonObject& document) {
    write_bytes(target, QJsonDocument(document).toJson(QJsonDocument::Indented));
}
} // namespace

std::filesystem::path podcast_subscriptions_path(const std::filesystem::path& ipod_root) {
    return ipod_root / "iPod_Control" / "iOpenPodPodcasts" / "subscriptions.json";
}

std::vector<PodcastFeed> load_subscriptions(const std::filesystem::path& ipod_root) {
    const auto file = podcast_subscriptions_path(ipod_root);
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return {};
    return feeds_of(read_document(file));
}

void save_subscriptions(const std::filesystem::path& ipod_root, std::span<const PodcastFeed> feeds) {
    QJsonArray array;
    // Shows the device merely carries are derived from its database on every
    // reconciliation; writing them would turn them into subscriptions without a
    // feed address.
    for (const auto& feed : feeds)
        if (!feed.device_only) array.append(feed_to_json(feed));
    QJsonObject document;
    document.insert("version", 1);
    document.insert("feeds", array);
    write_document(podcast_subscriptions_path(ipod_root), document);
}

std::filesystem::path local_podcast_directory(const std::filesystem::path& library_directory) {
    // local_store.py:34 resolves <data>/library/podcasts the same way.
    return library_directory / "podcasts";
}

std::filesystem::path local_podcast_subscriptions_path(
    const std::filesystem::path& library_directory) {
    return local_podcast_directory(library_directory) / "subscriptions.json";
}

std::vector<PodcastFeed> load_local_subscriptions(const std::filesystem::path& library_directory) {
    const auto file = local_podcast_subscriptions_path(library_directory);
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return {};
    return feeds_of(read_document(file));
}

void save_local_subscriptions(const std::filesystem::path& library_directory,
                              std::span<const PodcastFeed> feeds) {
    const auto target = local_podcast_subscriptions_path(library_directory);
    // The reference keeps `download_directory`, `download_roots` and
    // `imported_devices` beside the list (local_store.py:240). The port does not
    // interpret them, so they travel through unchanged instead of disappearing.
    // A document that does not exist yet has nothing to preserve: reading it
    // unconditionally made the very first save throw (read_document fails on a
    // missing file), so no subscription was ever written.
    QJsonObject document;
    std::error_code probe;
    if (std::filesystem::is_regular_file(target, probe) && !probe) {
        // local_store.py:194-204: a malformed file is refused before anything is
        // replaced, and the accepted document is kept byte for byte as
        // subscriptions.previous.json so a bad bulk change can be recovered. It is
        // written like the main file (temp + rename): a plain copy_file reports
        // `file_exists` as soon as a previous document exists on some filesystems,
        // which aborted every save after the first one.
        const auto text = read_text(target);
        document = document_of(text);
        const auto previous = target.parent_path() / (target.stem().string() + ".previous.json");
        write_bytes(previous, QByteArray::fromStdString(text));
    }
    document.insert("version", 1);
    QJsonArray array;
    // Device-only shows are derived from the device database, never subscribed: they
    // must not end up in the PC's subscription file either.
    for (const auto& feed : feeds)
        if (!feed.device_only) array.append(local_feed_to_json(feed));
    document.insert("feeds", array);
    write_document(target, document);
}

void upsert_feed(std::vector<PodcastFeed>& feeds, const PodcastFeed& feed) {
    for (auto& existing : feeds) {
        if (existing.feed_url != feed.feed_url) continue;
        existing = feed;
        return;
    }
    feeds.push_back(feed);
}

bool remove_feed(std::vector<PodcastFeed>& feeds, std::string_view feed_url) {
    const auto before = feeds.size();
    std::erase_if(feeds, [feed_url](const PodcastFeed& feed) { return feed.feed_url == feed_url; });
    return feeds.size() != before;
}

PodcastFeed merge_fetched_feed(const PodcastFeed& existing, const PodcastFeed& fetched) {
    std::map<std::string, PodcastEpisode> previous;
    for (const auto& episode : existing.episodes) previous[episode.guid] = episode;
    PodcastFeed merged = existing;
    merged.episodes.clear();
    for (auto episode : fetched.episodes) {
        if (const auto found = previous.find(episode.guid); found != previous.end()) {
            episode.status = found->second.status;
            episode.downloaded_path = found->second.downloaded_path;
            episode.ipod_db_track_id = found->second.ipod_db_track_id;
            episode.play_count = found->second.play_count;
            episode.last_played = found->second.last_played;
            episode.listened_override = found->second.listened_override;
            episode.disliked = found->second.disliked;
            episode.archived = found->second.archived;
            previous.erase(found);
        }
        merged.episodes.push_back(std::move(episode));
    }
    // Episodes that left the feed stay while they still carry local state.
    for (const auto& entry : previous)
        if (has_local_state(entry.second)) merged.episodes.push_back(entry.second);
    if (!fetched.title.empty()) merged.title = fetched.title;
    if (!fetched.author.empty()) merged.author = fetched.author;
    if (!fetched.description.empty()) merged.description = fetched.description;
    if (!fetched.artwork_url.empty()) merged.artwork_url = fetched.artwork_url;
    if (!fetched.category.empty()) merged.category = fetched.category;
    if (!fetched.language.empty()) merged.language = fetched.language;
    merged.last_refreshed = fetched.last_refreshed;
    return merged;
}

} // namespace deintunes::desktop::qt
