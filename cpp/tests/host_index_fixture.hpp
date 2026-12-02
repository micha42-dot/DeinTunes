// SPDX-License-Identifier: MIT
#pragma once
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <stdexcept>
#include <vector>

namespace host_fixture {
struct Connection {
    QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", name);
    explicit Connection(const QString& file) { database.setDatabaseName(file); if (!database.open()) throw std::runtime_error("Cannot create host fixture"); }
    ~Connection() { database.close(); database = {}; QSqlDatabase::removeDatabase(name); }
};
inline void sql(QSqlQuery& query, const QString& statement) {
    if (!query.exec(statement)) throw std::runtime_error(query.lastError().text().toStdString());
}
inline QString key(QString path) {
#ifdef _WIN32
    path = QDir::toNativeSeparators(path).toLower();
#endif
    return path;
}
struct Entry {
    QString title, artist, album, genre;
    int duration_ms;
    bool podcast = false, audiobook = false, selected = true;
    qint64 date_released = 1700000000;
};
inline void write(const QString& file, const std::vector<Entry>& entries) {
    Connection connection(file); QSqlQuery query(connection.database);
    sql(query, "CREATE TABLE tracks (id INTEGER PRIMARY KEY,path TEXT UNIQUE NOT NULL,stamp TEXT NOT NULL,metadata TEXT NOT NULL,added REAL NOT NULL,plays INTEGER NOT NULL DEFAULT 0)");
    sql(query, "CREATE TABLE snapshots (configuration TEXT PRIMARY KEY,paths TEXT NOT NULL)");
    QJsonArray selected;
    int i = 0;
    for (const auto& entry : entries) {
        ++i;
        const auto path = QFileInfo(file).absolutePath() + QStringLiteral("/Straße %1.mp3").arg(i);
        QJsonObject metadata{{"path", QDir::toNativeSeparators(path)}, {"title", entry.title}, {"artist", entry.artist}, {"album", entry.album},
            {"genre", entry.genre.isNull() ? QJsonValue(QJsonValue::Null) : QJsonValue(entry.genre)},
            {"duration_ms", entry.duration_ms}, {"date_released", entry.date_released}, {"is_podcast", entry.podcast}, {"is_audiobook", entry.audiobook}, {"is_video", false}};
        query.prepare("INSERT INTO tracks(id,path,stamp,metadata,added) VALUES(?,?,'v1:0:0',?,1700000000.5)");
        query.addBindValue(i); query.addBindValue(key(path)); query.addBindValue(QString::fromUtf8(QJsonDocument(metadata).toJson(QJsonDocument::Compact)));
        if (!query.exec()) throw std::runtime_error("Cannot insert host fixture");
        if (entry.selected) selected.push_back(key(path));
    }
    query.prepare("INSERT INTO snapshots VALUES('one',?)"); query.addBindValue(QString::fromUtf8(QJsonDocument(selected).toJson(QJsonDocument::Compact)));
    if (!query.exec()) throw std::runtime_error("Cannot save host fixture snapshot");
}
inline void write(const QString& file) {
    std::vector<Entry> entries;
    for (int i = 1; i <= 4; ++i)
        entries.push_back({QStringLiteral("PC Track %1").arg(i), "Straße", "PC Album", {}, i * 1000, i == 2, i == 3, i < 4});
    write(file, entries);
}
}
