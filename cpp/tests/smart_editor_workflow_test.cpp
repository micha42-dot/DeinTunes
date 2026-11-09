// SPDX-License-Identifier: MIT
#include "host_index_fixture.hpp"
#include "host_index.hpp"
#include "playlist_rules_dialog.hpp"
#include "playlist_store.hpp"
#include "smart_selection.hpp"
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimeZone>
#include <iostream>
#include <stdexcept>

using namespace deintunes::desktop::qt;
namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
qint64 october(int month, int day) {
    return QDateTime(QDate(2026, month, day), QTime(12, 0), QTimeZone::UTC).toSecsSinceEpoch();
}
TextPair language(bool english) {
    return [english](const char* de, const char* en) { return QString::fromUtf8(english ? en : de); };
}
void checks() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "Cannot create smart-playlist workflow profile");
    const auto index = temporary.filePath("media-index.sqlite3");
    host_fixture::write(index);
    {
        host_fixture::Connection connection(index);
        QSqlQuery query(connection.database);
        for (int id = 1; id <= 3; ++id) {
            query.prepare("UPDATE tracks SET added=? WHERE id=?");
            query.addBindValue(id == 1 ? october(9, 15) : october(10, id == 2 ? 6 : 8));
            query.addBindValue(id);
            require(query.exec(), "Cannot set actual indexed addition dates");
        }
    }
    const auto source = read_host_index(std::filesystem::path(index.toStdWString()));
    require(source->tracks.size() == 3 && source->tracks[0].media_type == 1 &&
            source->tracks[1].media_type == 4 && source->tracks[2].media_type == 8,
            "The actual SQLite adapter lost media kinds before rule evaluation");
    PlaylistStore store(std::filesystem::path(temporary.filePath("playlists.sqlite3").toStdWString()));
    std::string error;
    require(store.open(error), "Cannot open the real playlist store");
    const QJsonObject initial{{"Title", "Editor workflow"},
        {"smart_playlist_rules", smart_rules_json(SmartRuleGroup{})},
        {"smart_playlist_data", QJsonObject{{"check_rules", true}, {"check_limits", false}, {"live_update", true}}}};
    for (const bool english : {false, true}) {
        for (const quint64 kind : {0ULL, 1ULL, 2ULL, 4ULL, 8ULL, 0x40ULL}) {
            SmartPlaylistDialog editor({}, language(english)); editor.set_payload(initial);
            auto* media = editor.findChild<QComboBox*>("smartMediaKind");
            media->setCurrentIndex(media->findData(QVariant::fromValue(kind)));
            const auto payload = editor.payload();
            const auto selected = select_smart_playlist(payload, source->tracks, october(10, 8));
            require(selected.error.isEmpty(), "Editor-produced media rule cannot be evaluated against the loaded PC index");
            require(selected.paths.size() == (kind == 0 ? 3 : kind == 2 || kind == 0x40 ? 0 : 1),
                    "Media Kind matches another category or lost valid results");
            const auto id = store.save(QJsonDocument(payload).toJson(QJsonDocument::Compact).toStdString(), error);
            require(id != 0, "Cannot persist editor output");
            for (const auto& saved : store.all()) if (saved.id == id) {
                SmartPlaylistDialog reopened({}, language(english));
                reopened.set_payload(QJsonDocument::fromJson(QByteArray::fromStdString(saved.payload)).object());
                require(reopened.findChild<QComboBox*>("smartMediaKind")->currentData().toULongLong() == kind,
                        "Saving and reopening changed the selected media kind");
            }
        }
        SmartPlaylistDialog editor({}, language(english)); editor.set_payload(initial);
        SmartRule recent; recent.field_id = 0x10; recent.action_id = 0x200;
        recent.from_date = recent.to_date = -7; recent.from_units = recent.to_units = 86400;
        editor.add_rule(recent);
        auto selected = select_smart_playlist(editor.payload(), source->tracks, october(10, 8));
        require(selected.error.isEmpty() && selected.paths.size() == 2,
                "Last-seven-days criteria include September at an October 8 reference clock");
        auto* media = editor.findChild<QComboBox*>("smartMediaKind");
        media->setCurrentIndex(media->findData(QVariant::fromValue<qulonglong>(4)));
        selected = select_smart_playlist(editor.payload(), source->tracks, october(10, 8));
        require(selected.error.isEmpty() && selected.paths.size() == 1 && selected.paths[0].find("2.mp3") != std::string::npos,
                "The media rule and relative date rule do not intersect");
        selected = select_smart_playlist(editor.payload(), source->tracks, october(11, 8));
        require(selected.error.isEmpty() && selected.paths.empty(),
                "Relative date results do not expire as the real clock advances");
    }
}
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    try { checks(); std::cout << "Validated editor -> SQLite store -> reopen -> real index evaluation for every media kind and relative addition dates in DE/EN\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
