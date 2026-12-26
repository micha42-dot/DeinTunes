// SPDX-License-Identifier: MIT
#include "device_playlist_edit.hpp"
#include "background_operation.hpp"
#include "playlist_rules_dialog.hpp"
#include "deintunes/ipod/device_write.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <QApplication>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QDateTime>
#include <QTimer>
#include <QTimeZone>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <chrono>
#include <future>
#include <iostream>
#include <set>
#include <thread>
using namespace deintunes::desktop::qt;
namespace {
namespace ipod = deintunes::ipod;
using Bytes = std::vector<std::uint8_t>;
constexpr std::uint64_t smart_id = 0xfedcba9876543210ULL;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size); std::copy_n(magic, 4, bytes.begin()); put(bytes, 4, size); return bytes;
}
std::int64_t october(int day) { return QDateTime(QDate(2026,10,day), QTime(12,0), QTimeZone::UTC).toSecsSinceEpoch(); }
ipod::RecordDocument playlist(std::uint64_t id, bool smart) {
    ipod::RecordDocument doc; doc.header = header("mhyp", 192);
    ipod::set_record_unsigned(doc, "playlist_id", id);
    doc.metadata.push_back(ipod::write_mhod_text(1, smart ? "Smart" : "Regular"));
    if (smart) {
        ipod::SmartPreferences preferences; preferences.source_body.resize(73, 0); preferences.source_body.back() = 0x72;
        doc.metadata.push_back(ipod::write_smart_preferences(preferences));
        ipod::SmartRule rule; rule.field = 0x3C; rule.action = 1; rule.opaque_header[3] = 0x63;
        ipod::SmartNumericValue value; value.from_value = value.to_value = 1; value.from_units = value.to_units = 1; value.opaque[0] = 71;
        ipod::set_smart_rule_numeric(rule, value); ipod::SmartRuleDocument rules; rules.root.rules.push_back(rule);
        doc.metadata.push_back(ipod::write_smart_rules(rules));
    }
    auto opaque = header("mhod", 29); put(opaque, 8, opaque.size()); put(opaque, 12, 999); opaque.back() = 0x7e;
    doc.metadata.push_back(opaque);
    for (std::uint32_t track : smart ? std::vector<std::uint32_t>{1} : std::vector<std::uint32_t>{1,2,1}) {
        ipod::PlaylistEntryValues values; values.track_id = track; values.track_persistent_id = 1000 + track; values.position = static_cast<std::uint32_t>(doc.entries.size());
        doc.entries.push_back(ipod::read_record(ipod::write_playlist_entry(values)));
    }
    return doc;
}
Bytes fixture() {
    const auto dataset = [](unsigned type, const std::vector<Bytes>& rows) {
        auto bytes = header("mhsd", 16); put(bytes, 12, type);
        auto list = header(type == 1 ? "mhlt" : "mhlp", 12); put(list, 8, rows.size());
        bytes.insert(bytes.end(), list.begin(), list.end());
        for (const auto& row : rows) bytes.insert(bytes.end(), row.begin(), row.end());
        put(bytes, 8, bytes.size()); return bytes;
    };
    std::vector<Bytes> tracks;
    for (unsigned id = 1; id <= 3; ++id) {
        ipod::RecordDocument row; row.header = header("mhit", 624);
        ipod::set_record_unsigned(row, "track_id", id); ipod::set_record_unsigned(row, "db_track_id", 1000 + id);
        ipod::set_record_unsigned(row, "media_type", id == 1 ? 1 : id == 2 ? 4 : 8);
        ipod::set_record_unsigned(row, "date_added", static_cast<std::uint64_t>(october(id == 2 ? 6 : 1)) + 2082844800ULL);
        row.metadata.push_back(ipod::write_mhod_text(1, "Track " + std::to_string(id))); tracks.push_back(ipod::write_record(row));
    }
    auto result = header("mhbd", 244); put(result, 12, 1); put(result, 16, 79); put(result, 20, 3); put(result, 32, 2, 2);
    const std::vector<Bytes> lists{ipod::write_record(playlist(100, false)), ipod::write_record(playlist(smart_id, true)), ipod::write_record(playlist(300, false))};
    for (const auto& bytes : {dataset(1, tracks), dataset(2, lists), dataset(3, lists)}) result.insert(result.end(), bytes.begin(), bytes.end());
    put(result, 8, result.size()); return result;
}
std::uint64_t number(const ipod::DatabaseContent& db, const ipod::RecordIndex& row, const char* key) { return std::get<std::uint64_t>(*db.field(row, key)); }
void checks() {
    const auto original = fixture(); const auto db = ipod::read_database(original);
    auto payload = device_playlist_payload(db, smart_id);
    SmartPlaylistDialog dialog({}, [](const char* de, const char*) { return QString::fromUtf8(de); }); dialog.set_payload(payload);
    auto* media = dialog.findChild<QComboBox*>("smartMediaKind"); media->setCurrentIndex(media->findData(QVariant::fromValue<qulonglong>(4)));
    SmartRule recent; recent.field_id = 0x10; recent.action_id = 0x200; recent.from_date = recent.to_date = -7; recent.from_units = recent.to_units = 86400; dialog.add_rule(recent);
    const auto draft = edit_device_playlist(db, smart_id, dialog.payload(), {}, ipod::DeviceTimeContext::utc(), october(8));
    require(draft.database.content_changed && draft.added == std::vector<std::uint32_t>{2} && draft.removed == std::vector<std::uint32_t>{1}, "Device Smart Playlist did not intersect Podcast and seven-day addition criteria");
    const auto updated = ipod::read_database(draft.database.bytes);
    require(updated.tracks.size() == db.tracks.size() && updated.playlists.size() == db.playlists.size(), "A playlist edit changed database media/list counts");
    for (std::size_t i = 0; i < db.tracks.size(); ++i) {
        const auto a = db.bytes({db.tracks[i].chunk.offset, db.tracks[i].chunk.total_length});
        const auto b = updated.bytes({updated.tracks[i].chunk.offset, updated.tracks[i].chunk.total_length});
        require(std::equal(a.begin(), a.end(), b.begin(), b.end()), "Playlist edit changed a media record");
    }
    for (const auto& copy : updated.playlists) if (number(updated, copy.record.chunk, "playlist_id") == smart_id) {
        require(copy.entries.size() == 1 && number(updated, copy.entries[0].record.chunk, "track_id") == 2, "Mirrored Smart Playlist retained Music or stale matches");
        const auto doc = ipod::read_record(updated.bytes({copy.record.chunk.offset, copy.record.chunk.total_length}));
        require(doc.metadata.back().back() == 0x7e, "An unrelated opaque playlist object was dropped");
        const auto rules = ipod::read_smart_rules(doc.metadata[2]);
        require(rules.root.rules[0].opaque_header[3] == 0x63 && ipod::smart_rule_numeric(rules.root.rules[0])->opaque[0] == 71,
            "Changing Media Kind dropped retained native rule bytes");
    }
    SmartPlaylistDialog reopened({}, [](const char* de, const char*) { return QString::fromUtf8(de); }); reopened.set_payload(device_playlist_payload(updated, smart_id));
    require(reopened.findChild<QComboBox*>("smartMediaKind")->currentData().toULongLong() == 4, "Device save/reopen changed Podcasts to Music");
    constexpr std::uint64_t copied_id = 0x2000000000000042ULL;
    const auto copied = copy_smart_playlist_to_device(db, copied_id, dialog.payload(), ipod::DeviceTimeContext::utc(), october(8));
    require(copied.added == std::vector<std::uint32_t>{2}, "Copying a local Smart Playlist ignored its media or date rules");
    const auto copied_database = ipod::read_database(copied.database.bytes);
    const auto copied_payload = device_playlist_payload(copied_database, copied_id);
    require(copied_payload.contains("smart_playlist_rules") && copied_database.tracks.size() == db.tracks.size(),
        "Copying a Smart Playlist flattened its rules or changed the media inventory");
    const auto recopied = copy_smart_playlist_to_device(copied_database, copied_id, dialog.payload(), ipod::DeviceTimeContext::utc(), october(8));
    require(!recopied.database.content_changed, "Copying the same Smart Playlist again created a duplicate or rewrote unchanged rules");
    const auto empty_copy = copy_smart_playlist_to_device(db, copied_id, dialog.payload(), ipod::DeviceTimeContext::utc(), october(31));
    require(empty_copy.database.content_changed && empty_copy.added.empty(), "An empty result cannot be copied as a Smart Playlist");
    auto cycle = payload;
    cycle.insert("smart_playlist_rules", QJsonObject{{"conjunction", "AND"}, {"rules", QJsonArray{QJsonObject{{"field_id", 0x28}, {"action_id", 1}, {"from_value", static_cast<qint64>(smart_id)}, {"to_value", static_cast<qint64>(smart_id)}}}}});
    bool rejected_cycle = false;
    try { (void)edit_device_playlist(db, smart_id, cycle, {}, ipod::DeviceTimeContext::utc(), october(8)); }
    catch (const std::exception&) { rejected_cycle = true; }
    require(rejected_cycle, "A device playlist with a high-bit 64-bit identity accepted a self-reference");
    auto regular = device_playlist_payload(db, 100); regular.insert("Title", "Reordered");
    const std::vector<std::uint64_t> members{3,1,1};
    const auto changed = edit_device_playlist(db, 100, regular, members, ipod::DeviceTimeContext::utc(), october(8));
    const auto reordered = ipod::read_database(changed.database.bytes);
    require(changed.added == std::vector<std::uint32_t>{3} && changed.removed == std::vector<std::uint32_t>{2}, "Regular membership deltas are wrong");
    for (std::size_t i = 0; i < db.playlists.size(); ++i) {
        const auto& before = db.playlists[i]; const auto& after = reordered.playlists[i];
        if (number(db, before.record.chunk, "playlist_id") == 100) {
            require(after.entries.size() == 3 && number(reordered, after.entries[0].record.chunk, "track_id") == 3 && number(reordered, after.entries[1].record.chunk, "track_id") == 1 && number(reordered, after.entries[2].record.chunk, "track_id") == 1, "Device playlist order or repeated track entries were lost");
        } else {
            const auto a = db.bytes({before.record.chunk.offset, before.record.chunk.total_length}); const auto b = reordered.bytes({after.record.chunk.offset, after.record.chunk.total_length});
            require(std::equal(a.begin(), a.end(), b.begin(), b.end()), "Editing one playlist changed an unrelated playlist");
        }
    }
    require(device_playlist_payload(reordered, 100).value("Title") == "Reordered", "Device playlist rename was ignored");
    require(std::equal(db.bytes().begin(), db.bytes().end(), original.begin(), original.end()), "Playlist authoring mutated the source snapshot");
}

void background_write_checks() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "Cannot create the isolated playlist device");
    const auto root_text = temporary.path() + "/device";
    require(QDir().mkpath(root_text + "/iPod_Control/iTunes"), "Cannot create the playlist database directory");
    const auto file_text = root_text + "/iPod_Control/iTunes/iTunesDB";
    const auto original = fixture();
    {
        QFile file(file_text);
        require(file.open(QIODevice::WriteOnly), "Cannot write the playlist database");
        require(file.write(reinterpret_cast<const char*>(original.data()), original.size()) ==
                    static_cast<qint64>(original.size()), "Cannot finish the playlist database");
    }
#ifdef _WIN32
    const auto root = std::filesystem::path(root_text.toStdWString());
#else
    const auto root = std::filesystem::path(root_text.toStdString());
#endif
    const auto gui_thread = std::this_thread::get_id();
    bool heartbeat_seen = false, close_refused = false;
    std::promise<void> dialog_checked;
    QTimer heartbeat;
    QObject::connect(&heartbeat, &QTimer::timeout, [&] {
        heartbeat_seen = std::this_thread::get_id() == gui_thread;
        if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
            if (modal->objectName() != QLatin1String("backgroundOperationDialog")) return;
            modal->reject();
            close_refused = modal->isVisible();
            heartbeat.stop();
            dialog_checked.set_value();
        }
    });
    heartbeat.start(0);
    const auto result = run_background_operation(nullptr, "Saving playlist",
            [root, original, gui_thread, checked = dialog_checked.get_future()] {
        require(std::this_thread::get_id() != gui_thread, "Playlist I/O still runs on the GUI thread");
        // Even a fast write must leave time for the test to try closing the dialog.
        require(checked.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
                "The progress dialog did not process events during the write");
        const auto db = ipod::read_database(original);
        auto payload = device_playlist_payload(db, 100);
        payload.insert("Title", "Saved on worker");
        const std::vector<std::uint64_t> members{3, 1, 1};
        const auto draft = edit_device_playlist(db, 100, payload, members,
            ipod::DeviceTimeContext::utc(), october(8));
        return ipod::commit_database_edit(ipod::inspect_device(root), db.bytes(), draft.database.bytes);
    });
    heartbeat.stop();
    require(heartbeat_seen && close_refused, "The GUI stopped processing events or abandoned an active playlist write");
    const auto saved = ipod::read_database_file(result.database);
    require(device_playlist_payload(saved, 100).value("Title") == "Saved on worker",
            "The background playlist edit did not reach the device database");
    require(std::filesystem::is_regular_file(result.backup), "The background edit omitted the previous database backup");
    for (const auto& row : saved.playlists) if (number(saved, row.record.chunk, "playlist_id") == 100)
        require(row.entries.size() == 3 && number(saved, row.entries[0].record.chunk, "track_id") == 3 &&
                    number(saved, row.entries[1].record.chunk, "track_id") == 1 &&
                    number(saved, row.entries[2].record.chunk, "track_id") == 1,
                "Background save changed the reviewed order or dropped repeated entries");
    bool stale_refused = false;
    try {
        run_background_operation(nullptr, "Saving stale playlist", [root, original] {
            (void)ipod::commit_database_edit(ipod::inspect_device(root), original, original);
        });
    } catch (const std::runtime_error& error) {
        stale_refused = std::string(error.what()).find("database changed") != std::string::npos;
    }
    require(stale_refused && !QApplication::activeModalWidget(),
            "A stale background write was accepted, hid its exception, or left a blocking dialog");
    const auto retained = ipod::read_database_file(result.database);
    require(std::equal(saved.bytes().begin(), saved.bytes().end(), retained.bytes().begin(), retained.bytes().end()),
            "The rejected stale background edit changed the saved device database");
}
}
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    try { checks(); background_write_checks(); std::cout << "Validated device playlist rules, mirrors, ordering, background disk writes, responsive GUI and stale-write refusal\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
