// SPDX-License-Identifier: MIT
// PC index writer. Reference: retained iOpenPod application/local_index.py and
// sync/pc_library.py. Keys, stamps and the SQLite schema must stay compatible.
#include "host_index_writer.hpp"
#include "itunes_library.hpp"
#include "playback_store.hpp"
#include "playlist_store.hpp"
#include "podcast_store.hpp"
#include "subscription_import.hpp"
#include "deintunes/ipod/media_transfer.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirListing>
#include <QSet>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <algorithm>
#include <ctime>
#include <optional>
#include <set>
#include <stdexcept>

namespace deintunes::desktop::qt {
namespace {
[[noreturn]] void fail(const std::string& what) { throw std::runtime_error(what); }

std::string utf8(const std::filesystem::path& path) {
#ifdef _WIN32
    const auto text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
#else
    return path.string();
#endif
}

// Python json.dumps(..., ensure_ascii=True) escaping, including surrogate pairs.
std::string python_json_string(std::string_view utf8_text) {
    std::string out = "\"";
    std::size_t at = 0;
    while (at < utf8_text.size()) {
        const auto lead = static_cast<unsigned char>(utf8_text[at]);
        std::uint32_t code = lead;
        std::size_t length = 1;
        if (lead >= 0xf0) { code = lead & 0x07U; length = 4; }
        else if (lead >= 0xe0) { code = lead & 0x0fU; length = 3; }
        else if (lead >= 0xc0) { code = lead & 0x1fU; length = 2; }
        if (length > 1) {
            if (at + length > utf8_text.size()) { code = lead; length = 1; }
            else {
                for (std::size_t i = 1; i < length; ++i)
                    code = (code << 6) | (static_cast<unsigned char>(utf8_text[at + i]) & 0x3fU);
            }
        }
        at += length;
        const auto escaped = [&out](std::uint32_t value) {
            constexpr char hex[] = "0123456789abcdef";
            out += "\\u";
            for (int shift = 12; shift >= 0; shift -= 4) out += hex[(value >> shift) & 0xfU];
        };
        switch (code) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (code < 0x20) escaped(code);
            else if (code <= 0x7e) out += static_cast<char>(code);
            else if (code <= 0xffff) escaped(code);
            else {
                const auto rest = code - 0x10000U;
                escaped(0xd800U + (rest >> 10));
                escaped(0xdc00U + (rest & 0x3ffU));
            }
        }
    }
    out += '"';
    return out;
}
} // namespace

std::string index_path_key(const std::filesystem::path& path) {
    std::error_code error;
    auto absolute = std::filesystem::absolute(path, error);
    if (error) absolute = path;
    std::string text = utf8(absolute.lexically_normal());
#ifdef _WIN32
    for (auto& ch : text) {
        if (ch == '/') ch = '\\';
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
#endif
    return text;
}

std::string file_stamp(const std::filesystem::path& path) {
    const QFileInfo file(QString::fromStdString(utf8(path)));
    if (!file.exists() || !file.isFile()) fail("Import source is not a regular file: " + utf8(path));
    const auto nanoseconds = file.lastModified().toMSecsSinceEpoch() * 1000000LL;
    return "v1:" + std::to_string(nanoseconds) + ":" + std::to_string(file.size());
}

std::string configuration_key(const std::filesystem::path& folder, bool recurse,
                              const std::vector<std::string>& media_types) {
    // json.dumps([...], sort_keys=True): keys are directory, media_types, recurse.
    // The reference keeps the folder string verbatim (it only normcases the
    // dedupe key), so a normcased path would produce a different collection.
    // Video support adds "video" (and "photo" when the photo database lands) to
    // the same list the retained application writes.
    std::error_code error;
    auto absolute = std::filesystem::absolute(folder, error);
    if (error) absolute = folder;
    std::string types;
    for (const auto& type : media_types) {
        if (!types.empty()) types += ", ";
        types += python_json_string(type);
    }
    if (types.empty()) types = "\"music\"";
    const auto text = "[{\"directory\": " + python_json_string(utf8(absolute)) +
                      ", \"media_types\": [" + types + "], \"recurse\": " + (recurse ? "true" : "false") + "}]";
    return QCryptographicHash::hash(QByteArray::fromStdString(text), QCryptographicHash::Sha256)
        .toHex().toStdString();
}

namespace {
struct Connection {
    QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", name);
    ~Connection() { database.close(); database = {}; QSqlDatabase::removeDatabase(name); }
};
void exec(QSqlQuery& query, const QString& statement) {
    if (!query.exec(statement)) fail("PC index write failed: " + query.lastError().text().toStdString());
}
bool audio_extension(const QString& suffix) {
    const auto lower = suffix.toLower();
    return lower == ".mp3" || lower == ".m4a" || lower == ".m4b";
}
bool video_extension(const QString& suffix) {
    const auto lower = suffix.toLower();
    return lower == ".m4v" || lower == ".mp4";
}
QJsonValue nullable(const std::string& value) {
    return value.empty() ? QJsonValue(QJsonValue::Null) : QJsonValue(QString::fromStdString(value));
}
QJsonValue nullable(std::uint64_t value, bool present) {
    return present ? QJsonValue(static_cast<qint64>(value)) : QJsonValue(QJsonValue::Null);
}
std::optional<int> rating_from_popm(const ipod::MediaFileTags& tags) {
    if (!tags.has_rating) return std::nullopt;
    const auto value = tags.rating;
    if (value == 0) return 0;
    if (value <= 31) return 20;
    if (value <= 95) return 40;
    if (value <= 159) return 60;
    if (value <= 223) return 80;
    return 100;
}

// Mirrors PCTrack.asdict() so the retained Python reader can load the row.
QByteArray metadata_json(const std::filesystem::path& file, const std::filesystem::path& root,
                         const ipod::MediaFileFacts& facts, const ipod::MediaFileTags& tags) {
    const QFileInfo info(QString::fromStdString(utf8(file)));
    const auto suffix = info.suffix().toLower();
    // Videos carry no extracted artwork hash in the reference index.
    // QFileInfo::suffix() drops the leading dot, so compare without it.
    const bool is_video = suffix == "m4v" || suffix == "mp4";
    std::error_code error;
    const auto relative = std::filesystem::relative(file, root, error);
    std::string title = tags.title;
    if (title.empty()) title = utf8(file.stem());
    QJsonObject row;
    row.insert("path", QString::fromStdString(utf8(file)));
    row.insert("relative_path", QString::fromStdString(error ? utf8(file.filename()) : utf8(relative)));
    row.insert("filename", QString::fromStdString(utf8(file.filename())));
    row.insert("extension", info.suffix().toLower());
    row.insert("mtime", static_cast<double>(info.lastModified().toMSecsSinceEpoch()) / 1000.0);
    row.insert("size", static_cast<qint64>(info.size()));
    row.insert("title", QString::fromStdString(title));
    row.insert("artist", QString::fromStdString(tags.artist));
    row.insert("album", QString::fromStdString(tags.album));
    row.insert("album_artist", nullable(tags.album_artist));
    row.insert("genre", nullable(tags.genre));
    row.insert("year", nullable(tags.year, tags.year != 0));
    row.insert("track_number", nullable(tags.track_number, tags.track_number != 0));
    row.insert("track_total", nullable(tags.total_tracks, tags.total_tracks != 0));
    row.insert("disc_number", nullable(tags.disc_number, tags.disc_number > 1));
    row.insert("disc_total", nullable(tags.total_discs, tags.total_discs > 1));
    row.insert("duration_ms", static_cast<qint64>(facts.duration_ms));
    row.insert("bitrate", nullable(facts.bitrate_kbps, facts.bitrate_kbps != 0));
    row.insert("sample_rate", nullable(facts.sample_rate_hz, facts.sample_rate_hz != 0));
    if (const auto rating = rating_from_popm(tags)) row.insert("rating", *rating);
    else row.insert("rating", QJsonValue(QJsonValue::Null));
    for (const char* key : {"sort_artist", "sort_name", "sort_album", "sort_album_artist", "sort_composer",
                            "bpm", "lyrics", "long_description"})
        row.insert(QLatin1String(key), QJsonValue(QJsonValue::Null));
    row.insert("compilation", false);
    row.insert("comment", nullable(tags.comment));
    row.insert("composer", nullable(tags.composer));
    row.insert("grouping", nullable(tags.grouping));
    row.insert("sound_check", 0);
    row.insert("pregap", 0);
    row.insert("postgap", 0);
    row.insert("sample_count", 0);
    row.insert("gapless_data", 0);
    row.insert("gapless_track_flag", 0);
    row.insert("vbr", facts.vbr);
    row.insert("play_count", 0);
    row.insert("date_released", 0);
    row.insert("subtitle", nullable(tags.subtitle));
    row.insert("explicit_flag", 0);
    row.insert("has_lyrics", false);
    row.insert("art_hash",
        tags.cover_art.empty() || is_video
            ? QJsonValue(QJsonValue::Null)
            : QJsonValue(QString::fromStdString(
                  QCryptographicHash::hash(QByteArray(reinterpret_cast<const char*>(tags.cover_art.data()),
                                                      static_cast<qsizetype>(tags.cover_art.size())),
                                           QCryptographicHash::Md5).toHex().toStdString())));
    row.insert("is_video", is_video);
    row.insert("video_kind", is_video ? QString::fromStdString(tags.video_kind.empty() ? "movie" : tags.video_kind)
                                       : QString());
    row.insert("show_name", nullable(tags.show_name));
    row.insert("season_number", nullable(tags.tv_season, tags.tv_season != 0));
    row.insert("episode_number", nullable(tags.tv_episode, tags.tv_episode != 0));
    row.insert("episode_id", nullable(tags.episode_id));
    row.insert("description", nullable(tags.description));
    row.insert("network_name", nullable(tags.network_name));
    row.insert("sort_show", nullable(tags.sort_show));
    row.insert("is_podcast", tags.is_podcast);
    row.insert("is_audiobook", tags.is_audiobook || suffix == "m4b");
    row.insert("category", nullable(tags.category));
    row.insert("podcast_url", nullable(tags.podcast_rss_url));
    row.insert("podcast_enclosure_url", nullable(tags.podcast_enclosure_url));
    QJsonArray chapters;
    for (const auto& chapter : tags.chapters) {
        QJsonObject entry;
        entry.insert("startpos", static_cast<qint64>(chapter.start_ms));
        entry.insert("title", QString::fromStdString(chapter.title));
        chapters.append(entry);
    }
    row.insert("chapters", chapters);
    return QJsonDocument(row).toJson(QJsonDocument::Compact);
}

// An unreadable source can be skipped. A failed index write must roll back the scan.
bool import_track(QSqlQuery& upsert, const std::filesystem::path& file,
                  const std::filesystem::path& folder, const QString& key,
                  double added, std::stop_token stop) {
    QString stamp, metadata;
    try {
        const auto facts = ipod::probe_media_file(file, {}, stop);
        const auto tags = ipod::read_media_tags(file);
        stamp = QString::fromStdString(file_stamp(file));
        metadata = QString::fromUtf8(metadata_json(file, folder, facts, tags));
    } catch (const ipod::DatabaseError&) {
        throw;
    } catch (const std::runtime_error&) {
        return false;
    }
    upsert.bindValue(0, key);
    upsert.bindValue(1, stamp);
    upsert.bindValue(2, metadata);
    upsert.bindValue(3, added);
    if (!upsert.exec()) fail("Cannot write PC track: " + upsert.lastError().text().toStdString());
    return true;
}
} // namespace

HostImportResult import_media_folder(const std::filesystem::path& index, const std::filesystem::path& folder,
                                     bool recurse, std::stop_token stop,
                                     const std::vector<std::string>& media_types) {
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error) || error)
        fail("Import folder is missing or not a directory: " + utf8(folder));
    const auto wants_audio = std::find(media_types.begin(), media_types.end(), "music") != media_types.end();
    const auto wants_video = std::find(media_types.begin(), media_types.end(), "video") != media_types.end();
    std::vector<std::filesystem::path> files;
    const auto collect = [&](const std::filesystem::directory_entry& entry) {
        if (!entry.is_regular_file(error) || error) { error.clear(); return; }
        const auto suffix = QString::fromStdString(utf8(entry.path().extension()));
        if (wants_audio && audio_extension(suffix)) { files.push_back(entry.path()); return; }
        if (wants_video && video_extension(suffix)) files.push_back(entry.path());
    };
    const auto options = std::filesystem::directory_options::skip_permission_denied;
    if (recurse) {
        for (std::filesystem::recursive_directory_iterator it(folder, options, error), end; it != end; it.increment(error)) {
            if (stop.stop_requested())
                throw ipod::DatabaseError(ipod::DatabaseErrorCode::cancelled, 0, "Import cancelled");
            if (error) { error.clear(); continue; }
            if (it->is_symlink(error)) { error.clear(); continue; }
            collect(*it);
        }
    } else {
        for (std::filesystem::directory_iterator it(folder, options, error), end; it != end; it.increment(error)) {
            if (stop.stop_requested())
                throw ipod::DatabaseError(ipod::DatabaseErrorCode::cancelled, 0, "Import cancelled");
            if (error) { error.clear(); continue; }
            if (it->is_symlink(error)) { error.clear(); continue; }
            collect(*it);
        }
    }
    std::sort(files.begin(), files.end());
    HostImportResult result;
    result.candidates = files.size();
    result.configuration = configuration_key(folder, recurse, media_types);

    Connection connection;
    connection.database.setDatabaseName(QString::fromStdString(utf8(index)));
    if (!connection.database.open())
        fail("Cannot open PC index for writing: " + connection.database.lastError().text().toStdString());
    {
        QSqlQuery query(connection.database);
        exec(query, "PRAGMA journal_mode=WAL");
        exec(query, "CREATE TABLE IF NOT EXISTS tracks (id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL, "
                    "stamp TEXT NOT NULL, metadata TEXT NOT NULL, added REAL NOT NULL, "
                    "plays INTEGER NOT NULL DEFAULT 0)");
        exec(query, "CREATE TABLE IF NOT EXISTS snapshots (configuration TEXT PRIMARY KEY, paths TEXT NOT NULL)");
        exec(query, "PRAGMA table_info(tracks)");
        std::set<QString> columns;
        while (query.next()) columns.insert(query.value(1).toString());
        for (const auto& name : {QStringLiteral("last_played"), QStringLiteral("unchecked")})
            if (!columns.contains(name))
                exec(query, "ALTER TABLE tracks ADD COLUMN " + name + " INTEGER NOT NULL DEFAULT 0");
    }
    if (!connection.database.transaction()) fail("Cannot start the PC index transaction");
    try {
        const auto now = static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
        QSqlQuery upsert(connection.database);
        if (!upsert.prepare("INSERT INTO tracks(path,stamp,metadata,added) VALUES(?,?,?,?) "
                            "ON CONFLICT(path) DO UPDATE SET stamp=excluded.stamp,metadata=excluded.metadata"))
            fail("Cannot prepare the PC track statement");
        QJsonArray paths;
        for (const auto& file : files) {
            if (stop.stop_requested())
                throw ipod::DatabaseError(ipod::DatabaseErrorCode::cancelled, 0, "Import cancelled");
            const auto key = QString::fromStdString(index_path_key(file));
            if (import_track(upsert, file, folder, key, now, stop)) {
                paths.append(key);
                ++result.tracks_written;
            } else {
                ++result.skipped;
            }
        }
        QSqlQuery snapshot(connection.database);
        if (!snapshot.prepare("INSERT OR REPLACE INTO snapshots VALUES(?,?)"))
            fail("Cannot prepare the PC snapshot statement");
        snapshot.addBindValue(QString::fromStdString(result.configuration));
        snapshot.addBindValue(QString::fromUtf8(QJsonDocument(paths).toJson(QJsonDocument::Compact)));
        if (!snapshot.exec()) fail("Cannot write the PC snapshot: " + snapshot.lastError().text().toStdString());
        if (!connection.database.commit()) fail("Cannot commit the PC index import");
    } catch (...) {
        connection.database.rollback();
        throw;
    }
    return result;
}
HostImportResult import_media_files(const std::filesystem::path& index,
                                    const std::vector<std::filesystem::path>& files,
                                    std::stop_token stop,
                                    const std::vector<std::string>& media_types) {
    const auto wants_audio =
        std::find(media_types.begin(), media_types.end(), "music") != media_types.end();
    const auto wants_video =
        std::find(media_types.begin(), media_types.end(), "video") != media_types.end();
    // Each file belongs to the collection of its own folder.
    std::map<std::filesystem::path, std::vector<std::filesystem::path>> by_folder;
    for (const auto& file : files) {
        if (stop.stop_requested())
            throw ipod::DatabaseError(ipod::DatabaseErrorCode::cancelled, 0, "Import cancelled");
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error) || error) continue;
        const auto suffix = QString::fromStdString(utf8(file.extension()));
        if (!(wants_audio && audio_extension(suffix)) &&
            !(wants_video && video_extension(suffix)))
            continue;
        by_folder[file.parent_path()].push_back(file);
    }
    if (by_folder.empty()) fail("The selection holds no supported media file");

    HostImportResult total;
    for (auto& [folder, list] : by_folder) {
        std::sort(list.begin(), list.end());
        // The schema setup mirrors import_media_folder: both writers share these
        // tables, so the two must stay identical.
        Connection connection;
        connection.database.setDatabaseName(QString::fromStdString(utf8(index)));
        if (!connection.database.open())
            fail("Cannot open PC index for writing: " +
                 connection.database.lastError().text().toStdString());
        {
            QSqlQuery query(connection.database);
            exec(query, "PRAGMA journal_mode=WAL");
            exec(query, "CREATE TABLE IF NOT EXISTS tracks (id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL, "
                        "stamp TEXT NOT NULL, metadata TEXT NOT NULL, added REAL NOT NULL, "
                        "plays INTEGER NOT NULL DEFAULT 0)");
            exec(query, "CREATE TABLE IF NOT EXISTS snapshots (configuration TEXT PRIMARY KEY, paths TEXT NOT NULL)");
            exec(query, "PRAGMA table_info(tracks)");
            std::set<QString> columns;
            while (query.next()) columns.insert(query.value(1).toString());
            for (const auto& name : {QStringLiteral("last_played"), QStringLiteral("unchecked")})
                if (!columns.contains(name))
                    exec(query, "ALTER TABLE tracks ADD COLUMN " + name + " INTEGER NOT NULL DEFAULT 0");
        }
        const auto configuration = configuration_key(folder, false, media_types);
        if (total.configuration.empty()) total.configuration = configuration;
        if (!connection.database.transaction()) fail("Cannot start the PC index transaction");
        try {
            const auto now = static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
            QSqlQuery upsert(connection.database);
            if (!upsert.prepare("INSERT INTO tracks(path,stamp,metadata,added) VALUES(?,?,?,?) "
                                "ON CONFLICT(path) DO UPDATE SET stamp=excluded.stamp,metadata=excluded.metadata"))
                fail("Cannot prepare the PC track statement");
            // The collection keeps what it had: adding files never shrinks it.
            QJsonArray paths;
            QSet<QString> known_paths;
            {
                QSqlQuery existing(connection.database);
                existing.prepare("SELECT paths FROM snapshots WHERE configuration=?");
                existing.addBindValue(QString::fromStdString(configuration));
                if (!existing.exec()) fail("Cannot read the PC snapshot: " + existing.lastError().text().toStdString());
                if (existing.next()) {
                    const auto saved = QJsonDocument::fromJson(existing.value(0).toString().toUtf8());
                    if (!saved.isArray()) fail("Invalid path list in PC snapshot");
                    paths = saved.array();
                    known_paths.reserve(paths.size());
                    for (const auto& entry : paths) known_paths.insert(entry.toString());
                }
            }
            total.candidates += list.size();
            for (const auto& file : list) {
                if (stop.stop_requested())
                    throw ipod::DatabaseError(ipod::DatabaseErrorCode::cancelled, 0, "Import cancelled");
                const auto key = QString::fromStdString(index_path_key(file));
                if (import_track(upsert, file, folder, key, now, stop)) {
                    if (!known_paths.contains(key)) {
                        paths.append(key);
                        known_paths.insert(key);
                    }
                    ++total.tracks_written;
                } else {
                    ++total.skipped;
                }
            }
            QSqlQuery snapshot(connection.database);
            if (!snapshot.prepare("INSERT OR REPLACE INTO snapshots VALUES(?,?)"))
                fail("Cannot prepare the PC snapshot statement");
            snapshot.addBindValue(QString::fromStdString(configuration));
            snapshot.addBindValue(QString::fromUtf8(QJsonDocument(paths).toJson(QJsonDocument::Compact)));
            if (!snapshot.exec()) fail("Cannot write the PC snapshot: " + snapshot.lastError().text().toStdString());
            if (!connection.database.commit()) fail("Cannot commit the PC index import");
        } catch (...) {
            connection.database.rollback();
            throw;
        }
    }
    return total;
}



namespace {

// Opens the index for maintenance and guarantees the columns older indexes lack.
template <class Work>
void with_index(const std::filesystem::path& index, Work work) {
    Connection connection;
    connection.database.setDatabaseName(QString::fromStdString(utf8(index)));
    if (!connection.database.open())
        fail("Cannot open the PC index: " + connection.database.lastError().text().toStdString());
    QSqlQuery query(connection.database);
    exec(query, "PRAGMA journal_mode=WAL");
    exec(query, "CREATE TABLE IF NOT EXISTS tracks (id INTEGER PRIMARY KEY, path TEXT UNIQUE NOT NULL, "
                "stamp TEXT NOT NULL, metadata TEXT NOT NULL, added REAL NOT NULL, "
                "plays INTEGER NOT NULL DEFAULT 0)");
    exec(query, "PRAGMA table_info(tracks)");
    std::set<QString> columns;
    while (query.next()) columns.insert(query.value(1).toString());
    for (const auto& name : {QStringLiteral("last_played"), QStringLiteral("unchecked")})
        if (!columns.contains(name))
            exec(query, "ALTER TABLE tracks ADD COLUMN " + name + " INTEGER NOT NULL DEFAULT 0");
    work(connection.database);
}

QString index_key(const std::filesystem::path& path) {
    return QString::fromStdString(index_path_key(path));
}

void merge_itunes_feeds(std::vector<PodcastFeed>& stored, std::vector<PodcastFeed>& imported) {
    std::map<QString, size_t> by_url;
    for (size_t i = 0; i < stored.size(); ++i)
        if (auto key = feed_key(QString::fromStdString(stored[i].feed_url))) by_url[*key] = i;
    for (auto& incoming : imported) {
        const auto key = QString::fromStdString(incoming.feed_url);
        const auto [pos, fresh] = by_url.emplace(key, stored.size());
        if (fresh) stored.emplace_back().feed_url = incoming.feed_url;
        auto& current = stored[pos->second];
        if (current.title.empty()) current.title = incoming.title.empty() ? incoming.feed_url : incoming.title;
        if (current.author.empty()) current.author = incoming.author;
        std::map<std::string,size_t> guids;
        for (size_t i = 0; i < current.episodes.size(); ++i) {
            const auto& ep = current.episodes[i];
            guids.emplace(ep.guid, i);
        }
        for (auto& episode : incoming.episodes) {
            auto match = guids.find(episode.guid);
            if (match == guids.end()) {
                guids.emplace(episode.guid, current.episodes.size());
                current.episodes.push_back(std::move(episode));
            } else {
                auto& known = current.episodes[match->second];
                known.archived = true;
                known.play_count = std::max(known.play_count, episode.play_count);
                known.last_played = std::max(known.last_played, episode.last_played);
                if (known.downloaded_path.empty() && !episode.downloaded_path.empty()) {
                    known.downloaded_path = episode.downloaded_path;
                    known.status = episode.status;
                }
            }
        }
    }
}

} // namespace

ItunesImportResult import_itunes_library(const std::filesystem::path& file,
                                         const std::filesystem::path& directory, bool podcasts_only) {
    auto library = read_itunes_library(file);
    ItunesImportResult result;
    result.configuration = "itunes:" + configuration_key(file, false, {"itunes"});
    result.feeds = library.feeds.size();
    for (const auto& feed : library.feeds) {
        std::set<std::string_view> unique;
        for (const auto& episode : feed.episodes) unique.insert(episode.guid);
        result.episodes += unique.size();
    }
    std::filesystem::create_directories(directory);
    auto stored = load_local_subscriptions(directory);
    merge_itunes_feeds(stored, library.feeds);
    if (podcasts_only) {
        if (result.feeds) save_local_subscriptions(directory, stored);
        return result;
    }
    with_index(directory / "media-index.sqlite3", [&](QSqlDatabase& db) {
        QSqlQuery query(db);
        auto run = [](QSqlQuery& q) {
            if (!q.exec()) fail("iTunes import: " + q.lastError().text().toStdString());
        };
        query.prepare("ATTACH DATABASE ? AS lists");
        query.addBindValue(QString::fromStdString(utf8(directory / "playlists.sqlite3")));
        run(query);
        if (!db.transaction()) fail("Cannot start iTunes import transaction");
        exec(query, "CREATE TABLE IF NOT EXISTS snapshots (configuration TEXT PRIMARY KEY, paths TEXT NOT NULL)");
        exec(query, "CREATE TABLE IF NOT EXISTS lists.playlists (id INTEGER PRIMARY KEY, payload TEXT NOT NULL)");
        QSqlQuery track(db);
        track.prepare("INSERT INTO tracks(path,stamp,metadata,added) VALUES(?,?,?,?) "
                      "ON CONFLICT(path) DO UPDATE SET metadata=json_patch(tracks.metadata,excluded.metadata)");
        QHash<quint32,QString> members;
        // A later import of the same ITL must keep confirmed file locations.
        QHash<QString, QString> relocated;
        exec(query, "SELECT json_extract(metadata,'$.itunes_original_key'),json_extract(metadata,'$.path') "
                    "FROM tracks WHERE json_extract(metadata,'$.itunes_original_key') IS NOT NULL");
        while (query.next()) relocated.insert(query.value(0).toString(), query.value(1).toString());
        query.finish();
        QSet<QString> seen;
        QJsonArray paths;
        for (auto& song : library.tracks) {
            if (song.path.isEmpty()) {
                if (!song.episode_key.isEmpty()) members.insert(song.id, song.episode_key);
                continue;
            }
            const auto mapped = relocated.constFind(index_key(QFileInfo(song.path).filesystemFilePath()));
            if (mapped != relocated.cend()) song.path = mapped.value();
            members.insert(song.id,song.path);
            const auto key = index_key(QFileInfo(song.path).filesystemFilePath());
            if (seen.contains(key)) continue;
            seen.insert(key);
            if (!song.metadata.value("is_podcast").toBool()) ++result.music;
            song.metadata["path"] = song.path;
            const QFileInfo info(song.path);
            song.metadata["filename"] = info.fileName();
            song.metadata["extension"] = info.suffix().toLower();
            if (song.metadata.value("title").toString().isEmpty()) song.metadata["title"] = info.completeBaseName();
            track.bindValue(0,key); track.bindValue(1,QStringLiteral("itunes"));
            track.bindValue(2,QString::fromUtf8(QJsonDocument(song.metadata).toJson(QJsonDocument::Compact)));
            track.bindValue(3,song.added);
            run(track);
            paths.append(key);
        }
        result.files = size_t(paths.size());
        const auto source = QString::fromStdString(result.configuration);
        query.prepare("INSERT OR REPLACE INTO snapshots(configuration,paths) VALUES(?,?)");
        query.addBindValue(source);
        query.addBindValue(QString::fromUtf8(QJsonDocument(paths).toJson(QJsonDocument::Compact))); run(query);
        QHash<QString,qint64> saved;
        query.prepare("SELECT id,json_extract(payload,'$.itunes_id') FROM lists.playlists "
                      "WHERE json_extract(payload,'$.itunes_source')=?");
        query.addBindValue(source); run(query);
        while (query.next()) saved.insert(query.value(1).toString(),query.value(0).toLongLong());
        query.finish();
        QSqlQuery playlist(db);
        playlist.prepare("INSERT OR REPLACE INTO lists.playlists(id,payload) VALUES(?,?)");
        for (size_t i = 0; i < library.playlists.size(); ++i) {
            const auto& list = library.playlists[i];
            if (list.title.isEmpty()) continue;
            const auto identity = list.identity.isEmpty() || list.identity=="0000000000000000"
                ? QStringLiteral("row-%1").arg(i) : list.identity;
            const qint64 id = saved.contains(identity) ? saved.value(identity) : new_playlist_id();
            QJsonArray ordered, local;
            for (const auto member : list.members) {
                auto value = members.constFind(member);
                if (value == members.cend()) continue;
                ordered.append(*value);
                if (QDir::isAbsolutePath(*value)) local.append(*value);
            }
            QJsonObject payload{{"playlist_id",id},{"Title",list.title},{"sort_order",1},
                                {"local_paths",local},{"itunes_source",source},{"itunes_id",identity}};
            if (ordered.size() > local.size()) payload.insert("itunes_members",ordered);
            playlist.bindValue(0,id);
            playlist.bindValue(1,QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)));
            run(playlist);
            ++result.playlists;
        }
        if (result.feeds) save_local_subscriptions(directory, stored);
        if (!db.commit()) fail("Cannot commit iTunes import: " + db.lastError().text().toStdString());
    });
    return result;
}

std::vector<MissingItunesFile> find_itunes_files(const std::filesystem::path& directory,
                                                 const QString& music_folder, std::stop_token stop) {
    std::vector<MissingItunesFile> missing;
    const auto index = directory / "media-index.sqlite3";
    if (!std::filesystem::exists(index)) return missing;
    if (!QFileInfo(music_folder).isDir()) fail("Music folder is unavailable");
    QHash<QString, QList<size_t>> wanted;
    QSet<QString> occupied;
    {
        Connection connection;
        auto& db = connection.database;
        db.setDatabaseName(QString::fromStdString(utf8(index)));
        db.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=500");
        if (!db.open()) fail(db.lastError().text().toStdString());
        QSqlQuery q(db);
        exec(q, "SELECT path FROM tracks");
        while (q.next()) occupied.insert(q.value(0).toString());
        exec(q, "SELECT json_extract(metadata,'$.path'),json_extract(metadata,'$.size') FROM tracks "
                "WHERE path IN (SELECT j.value FROM snapshots s,json_each(s.paths) j "
                "WHERE s.configuration LIKE 'itunes:%') AND NOT coalesce(json_extract(metadata,'$.is_podcast'),0) "
                "AND NOT coalesce(json_extract(metadata,'$.is_audiobook'),0) AND NOT coalesce(json_extract(metadata,'$.is_video'),0)");
        const QSet<QString> audio{"mp3","m4a","aac","wav","aiff","aif","alac","flac","ogg","opus"};
        while (q.next()) {
            const QFileInfo original(q.value(0).toString());
            if (stop.stop_requested()) return {};
            if (!audio.contains(original.suffix().toLower()) || original.exists()) continue;
            wanted[original.fileName().toCaseFolded()].append(missing.size());
            missing.push_back({original.filePath(), q.value(1).toLongLong(), {}});
        }
    }
    if (missing.empty()) return missing;
    using Flag = QDirListing::IteratorFlag;
    for (const auto& entry : QDirListing(music_folder, Flag::Recursive | Flag::FilesOnly)) {
        if (stop.stop_requested()) return {};
        const auto group = wanted.constFind(entry.fileName().toCaseFolded());
        if (group == wanted.cend()) continue;
        const auto file = entry.fileInfo();
        if (occupied.contains(index_key(file.filesystemFilePath()))) continue;
        for (const auto i : group.value())
            if (missing[i].size <= 0 || missing[i].size == file.size())
                missing[i].candidates.append(file.absoluteFilePath());
    }
    for (auto& item : missing) item.candidates.sort();
    return missing;
}

void relink_itunes_files(const std::filesystem::path& directory,
                         const std::vector<std::pair<MissingItunesFile, QString>>& choices) {
    if (choices.empty()) return;
    with_index(directory / "media-index.sqlite3", [&](QSqlDatabase& db) {
        QSqlQuery q(db);
        const auto run = [](QSqlQuery& query) {
            if (!query.exec()) fail(query.lastError().text().toStdString());
        };
        const auto attach = [&](const char* file, const char* statement) {
            if (!std::filesystem::exists(directory / file)) return false;
            q.prepare(statement);
            q.addBindValue(QString::fromStdString(utf8(directory / file)));
            run(q);
            return true;
        };
        const bool lists = attach("playlists.sqlite3", "ATTACH DATABASE ? AS lists");
        const bool history = attach("playback.sqlite3", "ATTACH DATABASE ? AS history");
        if (!db.transaction()) fail(db.lastError().text().toStdString());
        exec(q, "CREATE TEMP TABLE itunes_paths(path TEXT PRIMARY KEY) WITHOUT ROWID");
        exec(q, "INSERT OR IGNORE INTO itunes_paths SELECT j.value FROM snapshots s,json_each(s.paths) j "
                "WHERE s.configuration LIKE 'itunes:%'");
        QHash<QString, QString> replacements;
        for (const auto& [item, target] : choices) {
            const QFileInfo from(item.path), to(target);
            if (from.exists() || !to.isFile() || !item.candidates.contains(target) ||
                (item.size > 0 && to.size() != item.size)) fail("File locations changed. Please search again.");
            const QString old_key = index_key(from.filesystemFilePath());
            const QString new_key = index_key(to.filesystemFilePath());
            q.prepare("UPDATE tracks SET path=?,metadata=json_set(metadata,'$.path',?,"
                      "'$.itunes_original_key',coalesce(json_extract(metadata,'$.itunes_original_key'),path)) "
                      "WHERE path=? AND path IN itunes_paths");
            q.addBindValue(new_key);
            q.addBindValue(target);
            q.addBindValue(old_key);
            run(q);
            if (q.numRowsAffected() != 1) fail("The library changed. Please search again.");
            replacements.insert(old_key, target);
            if (history) {
                q.prepare("UPDATE history.playback SET path=? WHERE path=?");
                q.addBindValue(QString::fromStdString(PlaybackStore::key(to.filesystemFilePath())));
                q.addBindValue(QString::fromStdString(PlaybackStore::key(from.filesystemFilePath())));
                run(q);
            }
        }
        const auto replace_paths = [&](QJsonArray& values, bool keys) {
            bool changed = false;
            for (qsizetype i = 0; i < values.size(); ++i) {
                const auto value = values.at(i).toString();
                if (!keys && !QDir::isAbsolutePath(value)) continue;
                const auto replacement = replacements.constFind(keys ? value : index_key(QFileInfo(value).filesystemFilePath()));
                if (replacement == replacements.cend()) continue;
                values[i] = keys ? index_key(QFileInfo(*replacement).filesystemFilePath()) : *replacement;
                changed = true;
            }
            return changed;
        };
        const auto update_documents = [&](bool playlists) {
            exec(q, playlists ? "SELECT id,payload FROM lists.playlists" : "SELECT configuration,paths FROM snapshots");
            QList<std::pair<QVariant, QByteArray>> updates;
            while (q.next()) {
                auto doc = QJsonDocument::fromJson(q.value(1).toByteArray());
                if (playlists) {
                    if (!doc.isObject()) fail("Invalid playlist document");
                    auto object = doc.object();
                    bool changed = false;
                    for (const auto name : {"local_paths","itunes_members"}) {
                        auto array = object.value(name).toArray();
                        if (replace_paths(array, false)) { object.insert(name, array); changed = true; }
                    }
                    if (!changed) continue;
                    doc.setObject(object);
                } else {
                    if (!doc.isArray()) fail("Invalid library collection");
                    auto array = doc.array();
                    if (!replace_paths(array, true)) continue;
                    doc.setArray(array);
                }
                updates.append({q.value(0), doc.toJson(QJsonDocument::Compact)});
            }
            q.finish();
            q.prepare(playlists ? "UPDATE lists.playlists SET payload=? WHERE id=?" :
                                  "UPDATE snapshots SET paths=? WHERE configuration=?");
            for (const auto& [id, data] : updates) {
                q.bindValue(0, QString::fromUtf8(data));
                q.bindValue(1, id);
                run(q);
            }
        };
        update_documents(false);
        if (lists) update_documents(true);
        if (!db.commit()) fail(db.lastError().text().toStdString());
    });
}

void set_index_checked(const std::filesystem::path& index,
                       std::span<const std::filesystem::path> paths, bool checked) {
    with_index(index, [&](QSqlDatabase& database) {
        if (!database.transaction()) fail("Cannot start the PC index transaction");
        try {
            for (const auto& path : paths) {
                QSqlQuery query(database);
                if (!query.prepare("UPDATE tracks SET unchecked=? WHERE path=?"))
                    fail("Cannot prepare the checked statement");
                query.addBindValue(checked ? 0 : 1);
                query.addBindValue(index_key(path));
                if (!query.exec())
                    fail("Cannot update the checked flag: " + query.lastError().text().toStdString());
            }
            if (!database.commit()) fail("Cannot commit the checked flag");
        } catch (...) {
            database.rollback();
            throw;
        }
    });
}

void invalidate_index_entries(const std::filesystem::path& index,
                              std::span<const std::filesystem::path> paths) {
    with_index(index, [&](QSqlDatabase& database) {
        if (!database.transaction()) fail("Cannot start the PC index transaction");
        try {
            for (const auto& path : paths) {
                QSqlQuery query(database);
                if (!query.prepare("UPDATE tracks SET stamp='' WHERE path=?"))
                    fail("Cannot prepare the invalidate statement");
                query.addBindValue(index_key(path));
                if (!query.exec())
                    fail("Cannot invalidate the PC entry: " + query.lastError().text().toStdString());
            }
            if (!database.commit()) fail("Cannot commit the invalidation");
        } catch (...) {
            database.rollback();
            throw;
        }
    });
}

void record_index_play(const std::filesystem::path& index, const std::filesystem::path& path) {
    with_index(index, [&](QSqlDatabase& database) {
        QSqlQuery query(database);
        if (!query.prepare("UPDATE tracks SET plays=plays+1,last_played=? WHERE path=?"))
            fail("Cannot prepare the play statement");
        query.addBindValue(static_cast<qlonglong>(std::time(nullptr)));
        query.addBindValue(index_key(path));
        if (!query.exec()) fail("Cannot count the play: " + query.lastError().text().toStdString());
    });
}

std::size_t remove_index_entries(const std::filesystem::path& index,
                                 std::span<const std::filesystem::path> paths) {
    std::size_t removed = 0;
    with_index(index, [&](QSqlDatabase& database) {
        if (!database.transaction()) fail("Cannot start the PC index transaction");
        try {
            std::set<QString> removed_keys;
            for (const auto& path : paths) {
                QSqlQuery query(database);
                if (!query.prepare("DELETE FROM tracks WHERE path=?"))
                    fail("Cannot prepare the removal statement");
                query.addBindValue(index_key(path));
                if (!query.exec()) fail("Cannot remove the PC entry: " + query.lastError().text().toStdString());
                if (query.numRowsAffected() > 0) {
                    removed += static_cast<std::size_t>(query.numRowsAffected());
                    removed_keys.insert(index_key(path));
                }
            }
            // Snapshots must not keep pointing at rows that no longer exist.
            if (!removed_keys.empty()) {
                QSqlQuery snapshots(database);
                if (!snapshots.exec("SELECT configuration, paths FROM snapshots"))
                    fail("Cannot read the PC snapshots");
                std::vector<std::pair<QString, QString>> updates;
                while (snapshots.next()) {
                    const auto document = QJsonDocument::fromJson(snapshots.value(1).toString().toUtf8());
                    if (!document.isArray()) continue;
                    QJsonArray kept;
                    bool changed = false;
                    for (const auto& value : document.array()) {
                        if (removed_keys.contains(value.toString())) {
                            changed = true;
                            continue;
                        }
                        kept.append(value);
                    }
                    if (changed)
                        updates.emplace_back(snapshots.value(0).toString(),
                                             QString::fromUtf8(QJsonDocument(kept).toJson(QJsonDocument::Compact)));
                }
                snapshots.finish();
                for (const auto& [configuration, paths_json] : updates) {
                    QSqlQuery statement(database);
                    if (!statement.prepare("UPDATE snapshots SET paths=? WHERE configuration=?"))
                        fail("Cannot prepare the snapshot update");
                    statement.addBindValue(paths_json);
                    statement.addBindValue(configuration);
                    if (!statement.exec())
                        fail("Cannot update the PC snapshot: " + statement.lastError().text().toStdString());
                }
            }
            if (!database.commit()) fail("Cannot commit the PC index removal");
        } catch (...) {
            database.rollback();
            throw;
        }
    });
    return removed;
}

} // namespace deintunes::desktop::qt
