// SPDX-License-Identifier: MIT
#include "deintunes/ipod/smart_materialization.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/hash58.hpp"
#include <algorithm>
#include <array>
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
using IDs = std::vector<std::uint64_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Error, class Operation> void rejects(Operation operation, const char* message) {
    try { operation(); } catch (const Error&) { return; }
    throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
std::uint32_t word(const Bytes& bytes, std::size_t at) {
    std::uint32_t value = 0;
    for (unsigned i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(bytes.at(at + i)) << (8 * i);
    return value;
}
std::vector<SmartTrack> tracks() {
    std::vector<SmartTrack> result;
    for (unsigned id : {100, 200, 300}) {
        SmartTrack track; track.track_id = id; track.persistent_id = id * 10;
        track.set_number(22, id); track.set_text(2, std::to_string(id)); result.push_back(std::move(track));
    }
    return result;
}
RecordDocument playlist(bool live = true) {
    RecordDocument result; result.header.resize(192); std::copy_n("mhyp", 4, result.header.begin());
    result.header.back() = 0x37; result.playlist_string_count_bias = 2; result.trailing_bytes = {0x91, 0x27};
    set_record_unsigned(result, "playlist_id", 0xfedcba9876543210ULL);
    result.metadata.push_back(write_mhod_text(1, "Smart Playlist"));
    SmartPreferences prefs; prefs.live_update = live; prefs.check_limits = 1; prefs.limit_sort = 20; prefs.limit_value = 2;
    result.metadata.push_back(write_smart_preferences(prefs));
    result.metadata.push_back(write_smart_rules({}));
    Bytes unknown(29, 0x5b); std::copy_n("mhod", 4, unknown.begin());
    put(unknown, 4, 24); put(unknown, 8, unknown.size()); put(unknown, 12, 999); result.metadata.push_back(unknown);
    for (const unsigned id : {200, 100}) {
        PlaylistEntryValues values; values.track_id = id; values.position = static_cast<std::uint32_t>(result.entries.size());
        values.group_id = id + 7; values.timestamp_unix = 1700000000;
        values.track_persistent_id = id * 10; values.entry_persistent_id = 0xffff000000000000ULL + id;
        auto entry = read_record(write_playlist_entry(values));
        entry.header.resize(84, 0x73); entry.trailing_bytes = {0x52, 0x83}; entry.metadata.push_back(unknown);
        auto& pos = entry.metadata[0]; pos.insert(pos.begin() + 24, {0x11, 0x22, 0x33, 0x44});
        put(pos, 4, 28); put(pos, 8, pos.size()); std::fill(pos.begin() + 32, pos.end(), 0xa3);
        result.entries.push_back(std::move(entry));
    }
    return read_record(write_record(result));
}
Bytes database_for(const RecordDocument& primary, const RecordDocument* mirror = nullptr, std::uint32_t mirror_type = 3) {
    const auto dataset = [](std::uint32_t type, const std::vector<Bytes>& rows) {
        Bytes bytes(28); std::copy_n("mhsd", 4, bytes.begin()); put(bytes, 4, 16); put(bytes, 12, type);
        std::copy_n(type == 1 ? "mhlt" : "mhlp", 4, bytes.begin() + 16); put(bytes, 20, 12); put(bytes, 24, rows.size());
        for (const auto& row : rows) bytes.insert(bytes.end(), row.begin(), row.end());
        put(bytes, 8, bytes.size()); return bytes;
    };
    std::vector<Bytes> rows;
    for (const auto& track : tracks()) {
        RecordDocument row; row.header.resize(624); std::copy_n("mhit", 4, row.header.begin());
        set_record_unsigned(row, "track_id", track.track_id); set_record_unsigned(row, "db_track_id", track.persistent_id);
        set_record_unsigned(row, "play_count_1", track.track_id); row.metadata.push_back(write_mhod_text(1, std::to_string(track.track_id)));
        rows.push_back(write_record(row));
    }
    Bytes result(244); std::copy_n("mhbd", 4, result.begin()); put(result, 4, 244); put(result, 12, 1);
    put(result, 16, 79); put(result, 20, mirror ? 3 : 2); result[32] = 2;
    for (const auto& data : {dataset(1, rows), dataset(2, {write_record(primary)})}) result.insert(result.end(), data.begin(), data.end());
    if (mirror) { const auto data = dataset(mirror_type, {write_record(*mirror)}); result.insert(result.end(), data.begin(), data.end()); }
    put(result, 8, result.size()); return result;
}
void preservation_checks() {
    const auto source = playlist(); const auto before = write_record(source);
    const auto result = materialize_smart_playlist(source, tracks(), IDs{100, 300});
    require(result.content_changed && result.selection_changed, "Membership edit not reported");
    require(result.added_track_ids == std::vector<std::uint32_t>{300} && result.removed_track_ids == std::vector<std::uint32_t>{200}, "Membership delta is wrong");
    const auto parsed = read_record(result.bytes);
    require(parsed.metadata == source.metadata && parsed.trailing_bytes == source.trailing_bytes && parsed.playlist_string_count_bias == 2, "Playlist metadata or trailer lost");
    auto expected_header = source.header; put(expected_header, 8, result.bytes.size());
    require(parsed.header == expected_header, "Playlist edit changed unrelated header fields");
    auto retained = source.entries[1]; put(retained.metadata[0], 28, 0);
    require(write_record(parsed.entries[0]) == write_record(retained), "Retained entry lost opaque or persistent fields");
    PlaylistEntryValues added; added.track_id = 300; added.position = 1; added.track_persistent_id = 3000;
    require(write_record(parsed.entries[1]) == write_playlist_entry(added), "New entry differs from canonical format");
    require(write_record(source) == before, "Materialization mutated input");
    const auto identical = materialize_smart_playlist(source, tracks(), IDs{200, 100});
    require(!identical.content_changed && !identical.selection_changed && identical.bytes == before, "Unchanged membership is not byte-identical");
    const auto empty = materialize_smart_playlist(source, tracks(), {});
    require(empty.removed_track_ids == std::vector<std::uint32_t>({200, 100}) && read_record(empty.bytes).entries.empty(), "Empty selection was not materialized");
    auto missing = source; missing.entries[0].metadata.erase(missing.entries[0].metadata.begin());
    const auto repair = materialize_smart_playlist(missing, tracks(), IDs{200, 100});
    require(repair.content_changed && !repair.selection_changed, "Missing position was not repaired independently of membership");
    require(word(read_record(repair.bytes).entries[0].metadata.back(), 24) == 0, "Repaired position is wrong");
    auto stale = source; put(stale.entries[0].metadata[0], 28, 99);
    require(materialize_smart_playlist(stale, tracks(), IDs{200, 100}).content_changed, "Stale position was not repaired");
}
void rejection_checks() {
    const auto source = playlist(); const auto before = write_record(source);
    for (const IDs ids : {IDs{0}, IDs{999}, IDs{100, 100}, IDs{0x100000000ULL}})
        rejects<std::invalid_argument>([&] { materialize_smart_playlist(source, tracks(), ids); }, "Invalid selection accepted");
    auto duplicate_tracks = tracks(); duplicate_tracks.push_back(duplicate_tracks[0]);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(source, duplicate_tracks, {}); }, "Duplicate track snapshot accepted");
    auto invalid = source; set_record_unsigned(invalid, "master_flag", 1);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Master playlist accepted");
    invalid = source; set_record_unsigned(invalid, "playlist_kind_flags", 0x100);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Playlist folder accepted");
    invalid = source; set_record_unsigned(invalid, "mhsd5_type", 4);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Device category accepted");
    invalid = source; invalid.metadata.push_back(invalid.metadata[1]);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Duplicate preferences accepted");
    invalid = source; invalid.metadata.erase(invalid.metadata.begin() + 2);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Missing rules accepted");
    invalid = source; invalid.entries.push_back(invalid.entries[0]);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Repeated old track accepted");
    for (const auto field : {"podcast_group_flag", "group_id_ref", "unk0x24_group_persistent_id"}) {
        invalid = source; set_record_unsigned(invalid.entries[0], field, 1);
        rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Grouped entry accepted");
    }
    invalid = source; set_record_unsigned(invalid.entries[0], "track_persistent_id", 999);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Stale persistent identity accepted");
    invalid = source; invalid.entries[0].metadata.push_back(invalid.entries[0].metadata[0]);
    rejects<std::invalid_argument>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Ambiguous position accepted even on removed entry");
    invalid = source; invalid.entries[0].metadata[0].resize(28); put(invalid.entries[0].metadata[0], 8, 28);
    rejects<DatabaseError>([&] { materialize_smart_playlist(invalid, tracks(), {}); }, "Truncated position accepted");
    const IDs excessive(100001, 100);
    rejects<DatabaseError>([&] { materialize_smart_playlist(source, tracks(), excessive); }, "Selection budget ignored");
    std::stop_source stop; stop.request_stop();
    try { materialize_smart_playlist(source, tracks(), {}, stop.get_token()); throw std::runtime_error("Cancellation returned a playlist"); }
    catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong cancellation error"); }
    require(write_record(source) == before, "Rejected operation mutated source");
}
void database_checks() {
    const auto source = playlist(); auto mirror = source;
    mirror.header.back() = 0x29; mirror.trailing_bytes.push_back(0x63);
    auto bytes = database_for(source, &mirror);
    const std::array<std::uint8_t, 8> firewire{0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    sign_hash58(bytes, firewire);
    const auto database = read_database(bytes); SmartPlaylistRefreshOptions options{1700000000}; options.random_seed = 42;
    const auto result = refresh_primary_smart_playlist(database, 0xfedcba9876543210ULL, options);
    require(result.evaluated && result.selection_changed && result.changed_records == 2, "Primary and mirror not updated together");
    require(result.added_track_ids == std::vector<std::uint32_t>{300} && result.removed_track_ids == std::vector<std::uint32_t>{100}, "Primary preview delta is wrong");
    require(database.bytes().size() == bytes.size() && std::equal(bytes.begin(), bytes.end(), database.bytes().begin()), "Database source mutated");
    require(!verify_hash58(result.database.bytes, firewire), "Changed database still claims a valid old signature");
    const auto parsed = read_database(result.database.bytes);
    for (const auto& row : parsed.playlists) {
        const auto record = read_record(parsed.bytes({row.record.chunk.offset, row.record.chunk.total_length}));
        require(word(record.entries[0].header, 24) == 300 && word(record.entries[1].header, 24) == 200, "Mirror selection/order differs");
        const auto& original = row.dataset_type == 2 ? source : mirror;
        require(record.metadata == original.metadata && record.trailing_bytes == original.trailing_bytes &&
                record.header.back() == original.header.back(), "Mirror-specific opaque data lost");
    }
    require(parsed.tracks.size() == 3, "Membership removal deleted a media record");
    const auto frozen_source = playlist(false); const auto frozen = read_database(database_for(frozen_source));
    const auto kept = refresh_primary_smart_playlist(frozen, 0xfedcba9876543210ULL, options);
    require(!kept.evaluated && !kept.database.content_changed && kept.changed_records == 0, "Frozen playlist changed automatically");
    require(kept.database.bytes.size() == frozen.bytes().size() &&
            std::equal(kept.database.bytes.begin(), kept.database.bytes.end(), frozen.bytes().begin()), "Frozen database is not byte-identical");
    options.mode = SmartRefreshMode::explicit_refresh;
    require(refresh_primary_smart_playlist(frozen, 0xfedcba9876543210ULL, options).evaluated, "Explicit refresh of frozen playlist failed");
    mirror = source; auto prefs = read_smart_preferences(mirror.metadata[1]); prefs.limit_value = 1; mirror.metadata[1] = write_smart_preferences(prefs);
    const auto conflict = read_database(database_for(source, &mirror));
    rejects<std::invalid_argument>([&] { refresh_primary_smart_playlist(conflict, 0xfedcba9876543210ULL, options); }, "Conflicting mirror accepted");
    mirror = source; set_record_unsigned(mirror.entries[0], "podcast_group_flag", 256);
    const auto grouped = read_database(database_for(source, &mirror, 5));
    rejects<std::invalid_argument>([&] { refresh_primary_smart_playlist(grouped, 0xfedcba9876543210ULL, options); }, "Grouped auxiliary mirror accepted");
    auto unknown_frozen = playlist(false); SmartRuleDocument unknown;
    SmartRule work; work.field = 0x9f; work.action = 0x01000001; set_smart_rule_text(work, "Unknown host field");
    unknown.root.rules.push_back(std::move(work)); unknown_frozen.metadata[2] = write_smart_rules(unknown);
    const auto unsupported = read_database(database_for(unknown_frozen));
    options.mode = SmartRefreshMode::live_only;
    require(!refresh_primary_smart_playlist(unsupported, 0xfedcba9876543210ULL, options).evaluated, "Frozen unknown rule was evaluated");
    options.mode = SmartRefreshMode::explicit_refresh;
    rejects<std::invalid_argument>([&] { refresh_primary_smart_playlist(unsupported, 0xfedcba9876543210ULL, options); }, "Explicit refresh silently guessed an unknown rule");
    rejects<std::invalid_argument>([&] { refresh_primary_smart_playlist(database, 123, options); }, "Missing primary accepted");
    std::stop_source stop; stop.request_stop(); options.stop = stop.get_token();
    rejects<DatabaseError>([&] { refresh_primary_smart_playlist(database, 0xfedcba9876543210ULL, options); }, "Database cancellation ignored");
}
}
int main() {
    try {
        preservation_checks(); rejection_checks(); database_checks();
        std::cout << "Validated smart MHIP preservation, membership deltas, frozen lists, mirrors and draft isolation\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
