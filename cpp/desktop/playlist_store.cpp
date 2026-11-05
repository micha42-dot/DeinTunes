// SPDX-License-Identifier: MIT
#include "playlist_store.hpp"
#include "playback_store.hpp"
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QString>
#include <QUuid>
#include <QVariant>
#include <algorithm>
#include <stdexcept>

namespace deintunes::desktop::qt {
namespace {

QString q_text(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.native());
#else
    return QString::fromUtf8(path.native());
#endif
}

std::string utf8_of(const QString& value) { return value.toUtf8().toStdString(); }

QJsonObject parse_payload(const std::string& payload, bool& ok) {
    QJsonParseError parse{};
    const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(payload), &parse);
    ok = parse.error == QJsonParseError::NoError && document.isObject();
    return ok ? document.object() : QJsonObject{};
}

} // namespace

std::filesystem::path playlists_database_path() {
    // local_playlists.py:31 keeps the file beside the PC index and the journal.
    auto path = playback_database_path();
    path.replace_filename("playlists.sqlite3");
    return path;
}

std::int64_t new_playlist_id() {
    // local_playlists.py:42: secrets.randbits(61) | (1 << 61).
    const auto bits = QRandomGenerator::system()->generate64() & ((std::uint64_t{1} << 61) - 1);
    return static_cast<std::int64_t>(bits | (std::uint64_t{1} << 61));
}

struct PlaylistStore::Impl {
    QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", name);
    bool opened = false;
    ~Impl() {
        database.close();
        database = {};
        QSqlDatabase::removeDatabase(name);
    }
};

PlaylistStore::PlaylistStore(std::filesystem::path path) : path_(std::move(path)),
                                                          impl_(std::make_unique<Impl>()) {}

PlaylistStore::~PlaylistStore() = default;

bool PlaylistStore::open(std::string& error) {
    error.clear();
    if (impl_->opened) return true;
    std::error_code code;
    std::filesystem::create_directories(path_.parent_path(), code);
    if (code) {
        error = "cannot create " + utf8_of(q_text(path_.parent_path()));
        return false;
    }
    impl_->database.setDatabaseName(q_text(path_));
    if (!impl_->database.open()) {
        error = utf8_of(impl_->database.lastError().text());
        return false;
    }
    QSqlQuery query(impl_->database);
    // local_playlists.py:33-35: create the table if it is missing.
    if (!query.exec("CREATE TABLE IF NOT EXISTS playlists (id INTEGER PRIMARY KEY, payload TEXT NOT NULL)")) {
        error = utf8_of(query.lastError().text());
        impl_->database.close();
        return false;
    }
    impl_->opened = true;
    return true;
}

void PlaylistStore::close() {
    if (!impl_->opened) return;
    impl_->database.close();
    impl_->opened = false;
}

bool PlaylistStore::opened() const { return impl_->opened; }

std::vector<LocalPlaylist> PlaylistStore::all() {
    std::vector<LocalPlaylist> playlists;
    if (!impl_->opened) return playlists;
    QSqlQuery query(impl_->database);
    // local_playlists.py:36-38 selects the payloads ordered by id.
    if (!query.exec("SELECT id, payload FROM playlists ORDER BY id")) return playlists;
    while (query.next()) {
        LocalPlaylist entry;
        entry.id = query.value(0).toLongLong();
        entry.payload = utf8_of(query.value(1).toString());
        bool ok = false;
        const auto object = parse_payload(entry.payload, ok);
        if (ok) entry.title = utf8_of(object.value(QStringLiteral("Title")).toString());
        playlists.push_back(std::move(entry));
    }
    return playlists;
}

std::int64_t PlaylistStore::save(const std::string& payload_json, std::string& error) {
    error.clear();
    if (!impl_->opened) {
        error = "the playlist store is not open";
        return 0;
    }
    bool ok = false;
    auto object = parse_payload(payload_json, ok);
    if (!ok) {
        error = "the payload is not a JSON object";
        return 0;
    }
    // local_playlists.py:42: setdefault("playlist_id", …) — an existing id keeps
    // its row, a new payload gets the reference's id range. The id is written as
    // an integer value, so the 61-bit range survives the JSON round trip.
    auto id = object.value(QStringLiteral("playlist_id")).toInteger();
    if (id == 0) {
        id = new_playlist_id();
        object.insert(QStringLiteral("playlist_id"), QJsonValue(id));
    }
    const auto text = QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
    QSqlQuery query(impl_->database);
    // local_playlists.py:47: INSERT OR REPLACE INTO playlists VALUES (?,?).
    query.prepare("INSERT OR REPLACE INTO playlists VALUES (?,?)");
    query.addBindValue(QVariant::fromValue<qint64>(id));
    query.addBindValue(text);
    if (!query.exec()) {
        error = utf8_of(query.lastError().text());
        return 0;
    }
    return id;
}

bool PlaylistStore::remove(std::int64_t id, std::string& error) {
    error.clear();
    if (!impl_->opened) {
        error = "the playlist store is not open";
        return false;
    }
    QSqlQuery query(impl_->database);
    // local_playlists.py:50-52.
    query.prepare("DELETE FROM playlists WHERE id=?");
    query.addBindValue(QVariant::fromValue<qint64>(id));
    if (!query.exec()) {
        error = utf8_of(query.lastError().text());
        return false;
    }
    return true;
}

} // namespace deintunes::desktop::qt
