// SPDX-License-Identifier: MIT
#include "host_index_fixture.hpp"
#include "host_index.hpp"
#include "playlist_rules_dialog.hpp"
#include "playlist_store.hpp"
#include "smart_selection.hpp"
#include "smart_library.hpp"
#include "playback_store.hpp"
#include "host_index_writer.hpp"
#include <QCheckBox>
#include <QFile>
#include <QJsonArray>
#include <QApplication>
#include <QComboBox>
#include <QDateTime>
#include <QJsonDocument>
#include <QPushButton>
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
            query.prepare("UPDATE tracks SET metadata=json_set(metadata,'$.year',?,'$.rating',?,'$.bitrate',?,'$.sample_rate',44100,'$.size',?,'$.comment',?,'$.compilation',json(?),'$.checked',json(?)),plays=? WHERE id=?");
            query.addBindValue(2000 + id); query.addBindValue(id * 20); query.addBindValue(id * 64);
            query.addBindValue(id * 1048576); query.addBindValue(QStringLiteral("Comment %1").arg(id));
            query.addBindValue(id == 2 ? "true" : "false"); query.addBindValue(id == 2 ? "false" : "true");
            query.addBindValue(id * 3); query.addBindValue(id);
            require(query.exec(), "Cannot write actual indexed rich metadata");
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
        bool previewed = false;
        editor.set_preview([&](const QJsonObject& rules) {
            const auto result = evaluate_smart_library(rules, source->tracks, {}, october(10, 8));
            previewed = result.error.isEmpty() && result.paths == selected.paths;
        });
        editor.findChild<QPushButton*>("smartPlaylistPreview")->click();
        require(previewed, "Preview did not evaluate the current, unsaved rule intersection");
        selected = select_smart_playlist(editor.payload(), source->tracks, october(11, 8));
        require(selected.error.isEmpty() && selected.paths.empty(),
                "Relative date results do not expire as the real clock advances");
    }
    const auto run_rule = [&](SmartRule rule, std::size_t expected) {
        SmartPlaylistDialog editor({}, language(false)); editor.set_payload(initial); editor.add_rule(rule);
        const auto selected = evaluate_smart_library(editor.payload(), source->tracks, {}, october(10, 8));
        require(selected.error.isEmpty(), ("Actual index metadata unavailable: " + selected.error.toStdString()).c_str());
        require(selected.paths.size() == expected, "An editor criterion ignored actual indexed metadata");
    };
    for (const auto& [field, value] : {std::pair{0x07u, 2002u}, {0x19u, 40u}, {0x05u, 128u},
             {0x06u, 44100u}, {0x0Cu, 2097152u}, {0x16u, 6u}}) {
        SmartRule rule; rule.field_id = field; rule.action_id = 1; rule.from_value = rule.to_value = value;
        run_rule(rule, field == 0x06 ? 3 : 1);
    }
    SmartRule comment; comment.field_id = 0x0E; comment.action_id = 0x01000002; comment.string_value = "Comment 2";
    run_rule(comment, 1);
    SmartRule compilation; compilation.field_id = 0x1F; compilation.action_id = 1; run_rule(compilation, 1);
    // Unchecked Match ignores invalid/inactive criteria but still applies the
    // independent checked-only policy and the actual native limit sort.
    SmartPlaylistDialog all({}, language(false)); all.set_payload(initial);
    all.findChild<QCheckBox*>("smartMatchRules")->setChecked(false);
    all.findChild<QCheckBox*>("smartCheckedOnly")->setChecked(true);
    auto selected = evaluate_smart_library(all.payload(), source->tracks, {}, october(10, 8));
    require(selected.error.isEmpty() && selected.paths.size() == 2, "Checked-only depends incorrectly on limits or Match");
    // A live reference must recalculate its rules instead of using stale paths.
    SmartRule media; media.field_id = 0x3C; media.action_id = 1; media.from_value = media.to_value = 4;
    SmartPlaylistDialog referenced({}, language(false)); referenced.set_payload(initial); referenced.add_rule(media);
    auto dependency = referenced.payload(); dependency.insert("playlist_id", 77);
    dependency.insert("local_paths", QJsonArray{QString::fromStdWString(source->tracks[0].local_path->wstring())});
    SmartPlaylistDialog parent({PlaylistOption{77, "Podcasts"}}, language(false)); parent.set_payload(initial);
    SmartRule member; member.field_id = 0x28; member.action_id = 1; member.from_value = member.to_value = 77;
    parent.add_rule(member);
    selected = evaluate_smart_library(parent.payload(), source->tracks, QJsonObject{{"77", dependency}}, october(10, 8));
    require(selected.error.isEmpty() && selected.paths.size() == 1 && selected.paths[0].find("2.mp3") != std::string::npos,
        "A live referenced playlist returned its old Music paths instead of Podcast matches");
    auto cyclic = parent.payload(); cyclic.insert("playlist_id", 77);
    selected = evaluate_smart_library(cyclic, source->tracks, QJsonObject{{"77", cyclic}}, october(10, 8));
    require(!selected.error.isEmpty() && selected.paths.empty(), "Self-references returned partial matches");
    selected = evaluate_smart_library(parent.payload(), source->tracks, {}, october(10, 8));
    require(!selected.error.isEmpty(), "A missing referenced playlist was silently ignored");
    // Downloaded RSS episodes belong to the PC playlist source even without a
    // Music index. Publication time is never substituted for file addition time.
    const auto downloaded = temporary.filePath("actual-download.mp3");
    QFile file(downloaded); require(file.open(QIODevice::WriteOnly), "Cannot create isolated downloaded file");
    file.write("ID3"); file.close();
    PodcastFeed feed; feed.title = "Actual show"; feed.author = "Author";
    PodcastEpisode episode; episode.title = "Downloaded episode"; episode.downloaded_path = downloaded.toUtf8().toStdString();
    episode.pub_date = october(9, 15); episode.duration_seconds = 60; episode.play_count = 2;
    feed.episodes.push_back(episode);
    const auto podcast_source = playlist_library_snapshot(nullptr, {feed}, std::filesystem::path(temporary.path().toStdWString()));
    require(podcast_source->host_playlist_projection && podcast_source->tracks.size() == 1 &&
        podcast_source->tracks[0].media_type == 4 && podcast_source->tracks[0].date_added_mac != podcast_source->tracks[0].date_released_mac,
        "Downloaded podcast projection needs Music or substitutes publication date for addition");
    selected = evaluate_smart_library(dependency, podcast_source->tracks, {}, october(10, 8));
    require(selected.error.isEmpty() && selected.paths.size() == 1, "Downloaded episodes cannot be used in Podcast smart playlists");
    const auto merged = playlist_library_snapshot(source.get(), {feed}, std::filesystem::path(temporary.path().toStdWString()));
    require(merged->tracks.size() == 4 && source->tracks.size() == 3, "Playlist projection mutates or loses the canonical Music index");
    const auto longest = evaluate_smart_library(smart_playlist_preset("Längste Titel"), source->tracks, {}, october(10, 8));
    require(longest.error.isEmpty() && longest.paths.size() == 3 && longest.paths[0].find("3.mp3") != std::string::npos,
        "The longest-tracks preset ignores its actual duration ordering");
    SmartRule played; played.field_id = 0x16; played.action_id = 0x10; played.from_value = 10;
    SmartPlaylistDialog listening({}, language(false)); listening.set_payload(initial); listening.add_rule(played);
    PlaybackFacts facts{{PlaybackStore::key(*source->tracks[0].local_path), {8, october(10, 8)}}};
    auto listened = evaluate_smart_library(listening.payload(), source->tracks, {}, october(10, 8), facts);
    require(listened.error.isEmpty() && listened.paths.size() == 1 && listened.paths[0].find("1.mp3") != std::string::npos,
        "New journal plays do not update criteria without reloading the Music index");
    facts.begin()->second.first = 0;
    listened = evaluate_smart_library(listening.payload(), source->tracks, {}, october(10, 8), facts);
    require(listened.error.isEmpty() && listened.paths.empty(), "Journal counts were baked into the immutable source or counted twice");
    // Exercise every numeric operator through the editor against known index
    // values 2001, 2002, 2003, including both inclusive range endpoints.
    for (const auto& [action, expected] : {std::pair{1u, 1u}, {0x02000001u, 2u}, {0x10u, 1u},
            {0x40u, 1u}, {0x100u, 2u}, {0x02000100u, 1u}}) {
        SmartRule year; year.field_id = 0x07; year.action_id = action;
        year.from_value = 2002; year.to_value = 2003; run_rule(year, expected);
    }
    // One exact week boundary plus one second either side, using the user's
    // October 8 reference clock rather than the test machine's current date.
    auto boundary = source->tracks;
    const auto week_ago = static_cast<std::uint64_t>(october(10, 8) - 7 * 86400) + 2082844800ULL;
    boundary[0].date_added_mac = week_ago - 1; boundary[1].date_added_mac = week_ago;
    boundary[2].date_added_mac = week_ago + 1;
    for (const bool negative : {false, true}) {
        SmartPlaylistDialog editor({}, language(false)); editor.set_payload(initial);
        SmartRule recent; recent.field_id = 0x10; recent.action_id = negative ? 0x02000200 : 0x200;
        recent.from_date = recent.to_date = -1; recent.from_units = recent.to_units = 604800;
        editor.add_rule(recent);
        const auto result = evaluate_smart_library(editor.payload(), boundary, {}, october(10, 8));
        require(result.error.isEmpty() && result.paths.size() == (negative ? 2 : 1),
            "Relative week unit or strict boundary/negation changed in the editor");
    }
    // Use the production writer, not a JSON-only checkbox surrogate.
    const std::vector<std::filesystem::path> unchecked{*source->tracks[0].local_path, *source->tracks[2].local_path};
    set_index_checked(std::filesystem::path(index.toStdWString()), unchecked, false);
    const auto marked = read_host_index(std::filesystem::path(index.toStdWString()));
    selected = evaluate_smart_library(all.payload(), marked->tracks, {}, october(10, 8));
    require(selected.error.isEmpty() && selected.paths.size() == 1 && selected.paths[0].find("2.mp3") != std::string::npos,
        "The real unchecked SQLite column is not used by Match only checked items");

}
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    try { checks(); std::cout << "Validated editor -> SQLite store -> reopen -> real index evaluation for every media kind and relative addition dates in DE/EN\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
