// SPDX-License-Identifier: MIT
// PC index writer. Reference: retained iOpenPod application/local_index.py and
// sync/pc_library.py. Keys, stamps and the SQLite schema must stay compatible.
#include "host_index_writer.hpp"
#include "deintunes/ipod/media_transfer.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <algorithm>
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

std::string configuration_key(const std::filesystem::path& folder, bool recurse) {
    // json.dumps([...], sort_keys=True): keys are directory, media_types, recurse.
    // The reference keeps the folder string verbatim (it only normcases the
    // dedupe key), so a normcased path would produce a different collection.
    // Only audio is imported, so the collection declares the music media type.
    std::error_code error;
    auto absolute = std::filesystem::absolute(folder, error);
    if (error) absolute = folder;
    const auto text = "[{\"directory\": " + python_json_string(utf8(absolute)) +
                      ", \"media_types\": [\"music\"], \"recurse\": " + (recurse ? "true" : "false") + "}]";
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
        tags.cover_art.empty()
            ? QJsonValue(QJsonValue::Null)
            : QJsonValue(QString::fromStdString(
                  QCryptographicHash::hash(QByteArray(reinterpret_cast<const char*>(tags.cover_art.data()),
                                                      static_cast<qsizetype>(tags.cover_art.size())),
                                           QCryptographicHash::Md5).toHex().toStdString())));
    row.insert("is_video", false);
    row.insert("video_kind", QString());
    row.insert("show_name", nullable(tags.show_name));
    row.insert("season_number", nullable(tags.tv_season, tags.tv_season != 0));
    row.insert("episode_number", QJsonValue(QJsonValue::Null));
    row.insert("episode_id", nullable(tags.episode_id));
    row.insert("description", nullable(tags.description));
    row.insert("network_name", nullable(tags.network_name));
    row.insert("sort_show", nullable(tags.sort_show));
    row.insert("is_podcast", tags.is_podcast);
    row.insert("is_audiobook", tags.is_audiobook || info.suffix().toLower() == ".m4b");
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
} // namespace

HostImportResult import_media_folder(const std::filesystem::path& index, const std::filesystem::path& folder,
                                     bool recurse, std::stop_token stop) {
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error) || error)
        fail("Import folder is missing or not a directory: " + utf8(folder));
    std::vector<std::filesystem::path> files;
    const auto collect = [&](const std::filesystem::directory_entry& entry) {
        if (!entry.is_regular_file(error) || error) { error.clear(); return; }
        if (!audio_extension(QString::fromStdString(utf8(entry.path().extension())))) return;
        files.push_back(entry.path());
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
    result.configuration = configuration_key(folder, recurse);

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
            try {
                const auto facts = ipod::probe_media_file(file);
                const auto tags = ipod::read_media_tags(file);
                const auto key = index_path_key(file);
                upsert.addBindValue(QString::fromStdString(key));
                upsert.addBindValue(QString::fromStdString(file_stamp(file)));
                upsert.addBindValue(QString::fromUtf8(metadata_json(file, folder, facts, tags)));
                upsert.addBindValue(now);
                if (!upsert.exec()) fail("Cannot write PC track: " + upsert.lastError().text().toStdString());
                paths.append(QString::fromStdString(key));
                ++result.tracks_written;
            } catch (const ipod::DatabaseError&) {
                throw; // cancellation must abort the whole import
            } catch (const std::exception&) {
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

} // namespace deintunes::desktop::qt
