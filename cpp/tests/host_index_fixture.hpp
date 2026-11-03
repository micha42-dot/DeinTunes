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
inline void write(const QString& file) {
    Connection connection(file); QSqlQuery query(connection.database);
    sql(query, "CREATE TABLE tracks (id INTEGER PRIMARY KEY,path TEXT UNIQUE NOT NULL,stamp TEXT NOT NULL,metadata TEXT NOT NULL,added REAL NOT NULL,plays INTEGER NOT NULL DEFAULT 0)");
    sql(query, "CREATE TABLE snapshots (configuration TEXT PRIMARY KEY,paths TEXT NOT NULL)");
    QJsonArray selected;
    for (int i = 1; i <= 4; ++i) {
        const auto path = QFileInfo(file).absolutePath() + QStringLiteral("/Straße %1.mp3").arg(i);
        QJsonObject metadata{{"path", QDir::toNativeSeparators(path)}, {"title", QStringLiteral("PC Track %1").arg(i)}, {"artist", "Straße"}, {"album", "PC Album"}, {"genre", QJsonValue::Null},
            {"duration_ms", i * 1000}, {"date_released", 1700000000}, {"is_podcast", i == 2}, {"is_audiobook", i == 3}, {"is_video", false}};
        query.prepare("INSERT INTO tracks(id,path,stamp,metadata,added) VALUES(?,?,'v1:0:0',?,1700000000.5)");
        query.addBindValue(i); query.addBindValue(key(path)); query.addBindValue(QString::fromUtf8(QJsonDocument(metadata).toJson(QJsonDocument::Compact)));
        if (!query.exec()) throw std::runtime_error("Cannot insert host fixture");
        if (i < 4) selected.push_back(key(path));
    }
    query.prepare("INSERT INTO snapshots VALUES('one',?)"); query.addBindValue(QString::fromUtf8(QJsonDocument(selected).toJson(QJsonDocument::Compact)));
    if (!query.exec()) throw std::runtime_error("Cannot save host fixture snapshot");
}
}
