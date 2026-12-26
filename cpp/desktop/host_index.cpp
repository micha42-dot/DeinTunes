// SPDX-License-Identifier: MIT
#include "host_index.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "deintunes/ipod/smart_evaluation.hpp"
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QUuid>
#include <cmath>
#include <limits>
#include <set>

namespace deintunes::desktop::qt {
namespace {
void check(std::stop_token stop) {
    if (stop.stop_requested()) throw ipod::DatabaseError(ipod::DatabaseErrorCode::cancelled, 0, "PC index request cancelled");
}
[[noreturn]] void fail(const char* message) { throw std::runtime_error(message); }
QString string(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.native());
#else
    return QString::fromUtf8(path.native());
#endif
}
std::filesystem::path path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}
struct Connection {
    QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", name);
    ~Connection() { database.close(); database = {}; QSqlDatabase::removeDatabase(name); }
};
void exec(QSqlQuery& query, const QString& statement) {
    if (!query.exec(statement)) throw std::runtime_error("Cannot read PC index: " + query.lastError().text().toUtf8().toStdString());
}
QJsonDocument json(const QByteArray& bytes, bool array) {
    QJsonParseError error;
    auto result = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || (array ? !result.isArray() : !result.isObject())) fail("Malformed JSON in PC index");
    return result;
}
std::optional<std::string> text(const QJsonObject& object, const char* key) {
    const auto value = object.value(QLatin1String(key));
    if (value.isUndefined() || value.isNull()) return {};
    const auto decoded = value.toString();
    if (!value.isString() || decoded.size() > 65536) fail("Invalid text metadata in PC index");
    return decoded.toStdString();
}
std::optional<std::uint64_t> number(const QJsonObject& object, const char* key) {
    const auto value = object.value(QLatin1String(key));
    if (value.isUndefined() || value.isNull()) return {};
    const auto number = value.toDouble(-1);
    if (!value.isDouble() || !std::isfinite(number) || number < 0 || number > 9007199254740991.0 || std::floor(number) != number) fail("Invalid numeric metadata in PC index");
    return static_cast<std::uint64_t>(number);
}
bool flag(const QJsonObject& object, const char* key) {
    const auto value = object.value(QLatin1String(key));
    if (value.isUndefined() || value.isNull()) return false;
    if (!value.isBool()) fail("Invalid media classification in PC index");
    return value.toBool();
}
MediaCategory category(const QJsonObject& object) {
    if (flag(object, "is_podcast")) return MediaCategory::podcasts;
    if (flag(object, "is_audiobook")) return MediaCategory::audiobooks;
    if (!flag(object, "is_video")) return MediaCategory::music;
    const auto kind = text(object, "video_kind");
    if (kind == "tv_show") return MediaCategory::tv_shows;
    if (kind == "music_video") return MediaCategory::videos;
    return kind == "movie" ? MediaCategory::movies : MediaCategory::unknown;
}

ipod::SmartTrack smart_metadata(const QJsonObject& object, const QVariant& indexed_plays,
                               const QVariant& indexed_last_played, const QVariant& indexed_unchecked) {
    ipod::SmartTrack result;
    struct Number { std::uint32_t field; const char* key; bool empty_is_zero; };
    for (const auto& entry : {Number{0x05, "bitrate", false}, {0x06, "sample_rate", false},
             {0x07, "year", true}, {0x0B, "track_number", true}, {0x0C, "size", false},
             {0x18, "disc_number", true}, {0x19, "rating", true}, {0x23, "bpm", false},
             {0x44, "skip_count", true}}) {
        if (const auto value = number(object, entry.key)) result.set_number(entry.field, *value);
        else if (entry.empty_is_zero && object.contains(QLatin1String(entry.key))) result.set_number(entry.field, 0);
    }
    struct Text { std::uint32_t field; const char* key; bool known_empty; };
    for (const auto& entry : {Text{0x09, "kind", false}, {0x0E, "comment", true},
             {0x12, "composer", true}, {0x27, "grouping", true}, {0x36, "description", true},
             {0x37, "category", true}, {0x47, "album_artist", true}, {0x4E, "sort_name", false},
             {0x4F, "sort_album", false}, {0x50, "sort_artist", false},
             {0x51, "sort_album_artist", false}, {0x52, "sort_composer", false}, {0x53, "sort_show", false}}) {
        const auto value = text(object, entry.key);
        if (value || (entry.known_empty && object.contains(QLatin1String(entry.key))))
            result.set_text(entry.field, value.value_or(std::string{}));
    }
    if (!result.get(0x09)) if (const auto extension = text(object, "extension")) result.set_text(0x09, *extension);
    for (const auto& [field, key] : {std::pair{0x0Au, "mtime"}, {0x17u, "last_played"}, {0x45u, "last_skipped"}}) {
        const auto value = object.value(QLatin1String(key));
        if (value.isUndefined() || value.isNull()) continue;
        const auto stamp = value.toDouble(-1);
        if (!value.isDouble() || !std::isfinite(stamp) || stamp < 0 || stamp > 9007199254740991.0) fail("Invalid indexed rule timestamp");
        result.set_date(field, static_cast<std::int64_t>(stamp));
    }
    for (const auto& [field, key] : {std::pair{0x1Fu, "compilation"}, {0x29u, "purchased"}, {0x1Du, "checked"}})
        if (object.contains(QLatin1String(key))) result.set_boolean(field, flag(object, key));
    if (object.contains("art_hash")) result.set_boolean(0x25, !text(object, "art_hash").value_or("").empty());
    auto plays = number(object, "play_count");
    if (indexed_plays.isValid() && !indexed_plays.isNull()) {
        bool valid = false;
        const auto count = indexed_plays.toDouble(&valid);
        if (!valid || !std::isfinite(count) || count < 0 || count > 9007199254740991.0 || std::floor(count) != count) fail("Invalid indexed play count");
        plays = std::max(plays.value_or(0), static_cast<std::uint64_t>(count));
    }
    if (plays) result.set_number(0x16, *plays);
    if (!indexed_last_played.isNull() && indexed_last_played.isValid()) {
        bool valid = false; const auto stamp = indexed_last_played.toLongLong(&valid);
        if (!valid || stamp < 0) fail("Invalid indexed last-played timestamp");
        const auto* recorded = result.get(0x17);
        const auto previous = recorded ? std::get<std::int64_t>(*recorded) : 0;
        result.set_date(0x17, std::max(previous, stamp));
    }
    if (!indexed_unchecked.isNull() && indexed_unchecked.isValid()) {
        bool valid = false; const auto unchecked = indexed_unchecked.toInt(&valid);
        if (!valid || (unchecked != 0 && unchecked != 1)) fail("Invalid indexed checked flag");
        result.set_boolean(0x1D, unchecked == 0);
    }
    return result;
}
std::optional<std::uint64_t> mac_date(double unix_date) {
    if (!std::isfinite(unix_date) || unix_date < 0 || unix_date > 9007197091896191.0) fail("Invalid timestamp in PC index");
    return unix_date == 0 ? std::nullopt : std::optional<std::uint64_t>(static_cast<std::uint64_t>(unix_date) + 2082844800ULL);
}
// The flag records whether the join returned the path. Keeping it on the
// membership entry avoids retaining a second copy of every path from SQLite.
using Membership = QHash<QString, bool>;
Membership membership(const QJsonArray& paths, LibraryLimits limits, std::stop_token stop) {
    if (static_cast<std::size_t>(paths.size()) > limits.tracks) fail("PC collection exceeds track budget");
    Membership result;
    result.reserve(paths.size());
    for (const auto& entry : paths) {
        check(stop);
        const auto value = entry.toString();
        if (value.isEmpty() || value.size() > 32768) fail("Invalid PC collection path");
        if (!path(value).is_absolute() || value.contains(QChar::Null)) fail("Ambiguous PC collection path");
        const auto count = result.size();
        result.insert(value, false);
        if (result.size() == count) fail("Ambiguous PC collection path");
    }
    return result;
}
std::filesystem::path checked_path(const QJsonObject& metadata, const QString& indexed) {
    const auto value = metadata.value("path");
    if (value.isUndefined() || value.isNull()) fail("Missing PC track source path");
    auto local = value.toString();
    if (!value.isString() || local.size() > 65536) fail("Invalid text metadata in PC index");
    if (local.contains(QChar::Null)) fail("PC track metadata refers to a different source path");
    auto file = path(local);
    if (!file.is_absolute()) fail("PC track metadata refers to a different source path");
    // Both index writers store normalized keys. Avoid decomposing and rebuilding
    // two filesystem paths when only the Windows separators or case differ.
    if (local == indexed) return file;
#ifdef _WIN32
    if (local.replace(QLatin1Char('/'), QLatin1Char('\\')).compare(indexed, Qt::CaseInsensitive) == 0)
        return file;
#endif
    auto normalized = string(file.lexically_normal()).replace(QLatin1Char('\\'), QLatin1Char('/'));
    auto indexed_normalized = string(path(indexed).lexically_normal()).replace(QLatin1Char('\\'), QLatin1Char('/'));
#ifdef _WIN32
    normalized = normalized.toCaseFolded(); indexed_normalized = indexed_normalized.toCaseFolded();
#endif
    if (normalized != indexed_normalized) fail("PC track metadata refers to a different source path");
    return file;
}
}
std::shared_ptr<const LibrarySnapshot> read_host_index(const std::filesystem::path& source,
    std::string_view configuration, LibraryLimits limits, std::stop_token stop) {
    check(stop);
    const QFileInfo file(string(source));
    if (!file.isFile() || file.isSymLink() || file.size() < 0 || static_cast<std::uintmax_t>(file.size()) > limits.database_bytes)
        fail("PC index is missing, linked or exceeds the byte budget");
    Connection connection;
    connection.database.setDatabaseName(file.absoluteFilePath());
    connection.database.setConnectOptions("QSQLITE_OPEN_READONLY;QSQLITE_BUSY_TIMEOUT=250");
    if (!connection.database.open()) throw std::runtime_error("Cannot open PC index read-only: " + connection.database.lastError().text().toUtf8().toStdString());
    QSqlQuery query(connection.database);
    exec(query, "PRAGMA query_only=ON"); exec(query, "PRAGMA trusted_schema=OFF");
    exec(query, "BEGIN");
    // Reject views: the expected files contain plain tables, not executable SQL.
    exec(query, "SELECT name,type FROM sqlite_master WHERE name IN ('tracks','snapshots')");
    std::set<QString> tables;
    while (query.next()) { if (query.value(1).toString() != "table") fail("PC index schema contains a view"); tables.insert(query.value(0).toString()); }
    if (tables.size() != 2) fail("Not a DeinTunes PC media index");
    struct Collection { QString key; Membership paths; QByteArray encoded; };
    std::vector<Collection> collections;
    exec(query, "SELECT configuration,paths FROM snapshots ORDER BY configuration");
    std::size_t text_bytes = 0, count = 0;
    while (query.next()) {
        check(stop);
        const auto key = query.value(0).toString(); const auto encoded = query.value(1).toByteArray();
        if (++count > 100 || key.isEmpty() || key.size() > 256 || encoded.size() > 16 * 1024 * 1024 || static_cast<std::size_t>(encoded.size()) > 32 * 1024 * 1024 - text_bytes)
            fail("PC collection metadata exceeds budget");
        text_bytes += static_cast<std::size_t>(encoded.size());
        auto paths = membership(json(encoded, true).array(), limits, stop);
        if (configuration.empty() || key.toStdString() == configuration)
            collections.push_back({key, std::move(paths), encoded});
    }
    if (query.lastError().isValid()) fail("Cannot finish reading PC collections");
    if (configuration.empty() && collections.size() > 1) {
        // Labels are only used by the chooser. It displays the alphabetically
        // first directory, so no complete folder list or sort is needed.
        std::vector<LibrarySourceChoice> choices;
        for (const auto& candidate : collections) {
            QString first;
            for (auto it = candidate.paths.keyBegin(); it != candidate.paths.keyEnd(); ++it) {
                check(stop);
                const auto folder = QFileInfo(*it).absolutePath();
                if (first.isNull() || folder < first) first = folder;
            }
            const auto title = (candidate.paths.empty() ? QStringLiteral("0") : first) +
                QStringLiteral(" [%1 · %2]").arg(candidate.paths.size()).arg(candidate.key.left(12));
            choices.push_back({candidate.key.toStdString(), title.toStdString()});
        }
        throw LibrarySourceChoiceRequired(std::move(choices));
    }
    if (!count) fail("PC index has no completed library scan");
    if (collections.empty()) fail("Selected PC collection no longer exists");
    auto& collection = collections.front();
    auto snapshot = std::make_shared<LibrarySnapshot>();
    snapshot->source_path = source; snapshot->source_was_compressed = false; snapshot->host_index = true;
    snapshot->configuration = collection.key.toStdString();
    snapshot->tracks.reserve(collection.paths.size());
    snapshot->search_keys.reserve(collection.paths.size());
    QSet<std::uint32_t> ids;
    ids.reserve(collection.paths.size());
    std::size_t search_bytes = 0;
    query.finish(); query.setForwardOnly(true);
    // SQLite resolves the saved path list through the existing UNIQUE path
    // index. Old scans can leave large metadata blobs behind; do not fetch them.
    const auto columns = connection.database.record(QStringLiteral("tracks"));
    const auto column = [&](const char* name) { return columns.indexOf(QLatin1String(name)) >= 0 ?
        QStringLiteral("tracks.") + QLatin1String(name) : QStringLiteral("NULL"); };
    if (!query.prepare(QStringLiteral("SELECT tracks.id,tracks.path,tracks.metadata,tracks.added,%1,%2,%3 FROM json_each(?) AS selected JOIN tracks ON tracks.path=selected.value ORDER BY tracks.id")
                           .arg(column("plays"), column("last_played"), column("unchecked")))) fail("Cannot prepare PC collection query");
    query.addBindValue(QString::fromUtf8(collection.encoded));
    if (!query.exec()) throw std::runtime_error("Cannot read PC collection: " + query.lastError().text().toUtf8().toStdString());
    while (query.next()) {
        check(stop);
        const auto indexed_path = query.value(1).toString();
        auto member = collection.paths.find(indexed_path);
        if (member == collection.paths.end()) continue; // never resurrect stale cache entries
        const auto encoded = query.value(2).toByteArray();
        if (encoded.size() > 2 * 1024 * 1024) fail("PC track metadata exceeds byte budget");
        const auto metadata = json(encoded, false).object();
        bool valid_id = false; const auto id = query.value(0).toLongLong(&valid_id);
        if (!valid_id || id <= 0 || static_cast<qulonglong>(id) > std::numeric_limits<std::uint32_t>::max() || member.value()) fail("Invalid or duplicate PC track ID/path");
        member.value() = true;
        ids.insert(static_cast<std::uint32_t>(id));
        if (static_cast<std::size_t>(ids.size()) != snapshot->tracks.size() + 1) fail("Invalid or duplicate PC track ID/path");
        auto local_path = checked_path(metadata, indexed_path);
        bool valid_date = false; const auto added = query.value(3).toDouble(&valid_date);
        if (!valid_date) fail("Invalid PC track date");
        LibraryTrack row{static_cast<std::uint32_t>(id), {}, number(metadata, "duration_ms"), mac_date(added), {}, {},
            text(metadata, "title"), text(metadata, "artist"), text(metadata, "album"), text(metadata, "genre"), category(metadata), {}, std::move(local_path)};
        // The evaluator consumes the real media bitmask, not the browser enum.
        // Previously every PC row left this field unavailable, so Media Kind
        // rules failed even though browsing classified the same rows correctly.
        switch (row.category) {
        case MediaCategory::music: row.media_type = 1; break;
        case MediaCategory::movies: row.media_type = 2; break;
        case MediaCategory::podcasts: row.media_type = 4; break;
        case MediaCategory::audiobooks: row.media_type = 8; break;
        case MediaCategory::tv_shows: row.media_type = 0x40; break;
        case MediaCategory::videos:
            if (text(metadata, "video_kind") == "music_video") row.media_type = 0x20;
            break;
        case MediaCategory::unknown: break;
        }
        // Sparse scans commonly store the same rule facts for successive
        // tracks. These are immutable and exclude the track's own identity.
        auto facts = smart_metadata(metadata, query.value(4), query.value(5), query.value(6));
        if (!snapshot->tracks.empty() && *snapshot->tracks.back().smart_metadata == facts)
            row.smart_metadata = snapshot->tracks.back().smart_metadata;
        else
            row.smart_metadata = std::make_shared<const ipod::SmartTrack>(std::move(facts));
        if (const auto released = number(metadata, "date_released")) row.date_released_mac = mac_date(static_cast<double>(*released));
        LibrarySearchKeys keys;
        const std::optional<std::string>* fields[]{&row.title, &row.artist, &row.album, &row.genre};
        for (std::size_t i = 0; i < 4; ++i) if (*fields[i]) {
            const auto& value = **fields[i];
            if (value.size() > (128 * 1024 * 1024 - search_bytes) / 13) fail("PC search index exceeds byte budget");
            search_bytes += value.size() * 13; keys.text[i] = ipod::fold_unicode_text(value);
        }
        snapshot->tracks.push_back(std::move(row)); snapshot->search_keys.push_back(std::move(keys));
    }
    if (query.lastError().isValid()) fail("Cannot finish reading PC tracks");
    if (snapshot->tracks.size() != static_cast<std::size_t>(collection.paths.size())) fail("PC collection references missing index rows");
    exec(query, "ROLLBACK"); check(stop); return snapshot;
}
}
