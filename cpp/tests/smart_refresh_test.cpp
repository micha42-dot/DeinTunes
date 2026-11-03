// SPDX-License-Identifier: MIT
#include "deintunes/ipod/smart_refresh.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* text) { if (!value) throw std::runtime_error(text); }
template<class Error, class F> void rejects(F operation, const char* text) {
    try { operation(); } catch (const Error&) { return; }
    throw std::runtime_error(text);
}
void put(Bytes& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(offset + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
SmartRule numeric(std::uint32_t field, std::uint32_t action, std::uint64_t value) {
    SmartRule rule; rule.field = field; rule.action = action; set_smart_rule_numeric(rule, {value}); return rule;
}
RecordDocument playlist(std::uint64_t id, std::vector<SmartRule> rules, bool live = true, bool check = true, bool smart = true) {
    RecordDocument row; row.header.resize(184); std::copy_n("mhyp", 4, row.header.begin());
    set_record_unsigned(row, "playlist_id", id); row.metadata.push_back(write_mhod_text(1, std::to_string(id)));
    if (smart) {
        SmartPreferences prefs; prefs.live_update = live; prefs.check_rules = check;
        row.metadata.push_back(write_smart_preferences(prefs));
        SmartRuleDocument document; document.root.rules = std::move(rules); row.metadata.push_back(write_smart_rules(document));
    }
    row.entries.push_back(read_record(write_playlist_entry({2})));
    return read_record(write_record(row));
}
DatabaseContent database(const std::vector<RecordDocument>& playlists, bool duplicate = false) {
    auto dataset = [](unsigned type, const std::vector<Bytes>& records) {
        Bytes result(28); std::copy_n("mhsd", 4, result.begin()); put(result, 4, 16); put(result, 12, type);
        std::copy_n(type == 1 ? "mhlt" : "mhlp", 4, result.begin() + 16); put(result, 20, 12); put(result, 24, static_cast<std::uint32_t>(records.size()));
        for (const auto& record : records) result.insert(result.end(), record.begin(), record.end());
        put(result, 8, static_cast<std::uint32_t>(result.size())); return result;
    };
    std::vector<Bytes> tracks, rows;
    for (unsigned id = 1; id <= 4; ++id) {
        RecordDocument row; row.header.resize(624); std::copy_n("mhit", 4, row.header.begin());
        set_record_unsigned(row, "track_id", id); set_record_unsigned(row, "db_track_id", 100 + id); set_record_unsigned(row, "play_count_1", id);
        row.metadata.push_back(write_mhod_text(1, std::to_string(id))); tracks.push_back(write_record(row));
    }
    for (const auto& row : playlists) rows.push_back(write_record(row));
    if (duplicate && !rows.empty()) rows.push_back(rows[0]);
    Bytes result(244); std::copy_n("mhbd", 4, result.begin()); put(result, 4, 244); put(result, 12, 1); put(result, 16, 79); put(result, 20, 3); result[32] = 2;
    for (const auto& data : {dataset(1, tracks), dataset(3, rows), dataset(2, rows)}) result.insert(result.end(), data.begin(), data.end());
    put(result, 8, static_cast<std::uint32_t>(result.size())); return read_database(std::move(result));
}
std::vector<std::uint32_t> members(const DatabaseContent& db, std::uint64_t id, unsigned dataset = 2) {
    for (const auto& row : db.playlists) if (row.dataset_type == dataset && std::get<std::uint64_t>(*db.field(row.record.chunk, "playlist_id")) == id) {
        std::vector<std::uint32_t> result;
        for (const auto& item : row.entries) result.push_back(static_cast<std::uint32_t>(std::get<std::uint64_t>(*db.field(item.record.chunk, "track_id"))));
        return result;
    }
    throw std::runtime_error("Missing result playlist");
}
void graph_checks() {
    auto a = playlist(101, {numeric(22, 0x10, 2)});
    auto b = playlist(102, {numeric(40, 1, 101)});
    SmartRule text; text.field = 2; text.action = 0x01000001; set_smart_rule_text(text, "3");
    auto doc = read_smart_rules(b.metadata[2]); doc.root.rules.push_back(text); b.metadata[2] = write_smart_rules(doc);
    const auto c = playlist(103, {numeric(40, 0x02000001, 101)});
    const auto source = database({b, c, a}); const auto original = std::vector<std::uint8_t>(source.bytes().begin(), source.bytes().end());
    SmartPlaylistRefreshOptions options{1700000000};
    const auto result = refresh_all_primary_smart_playlists(source, options);
    require(result.evaluation_order == std::vector<std::uint64_t>({101, 102, 103}), "Dependency order is wrong");
    require(result.rule_evaluations == 26, "Actual shared rule visit count is wrong");
    const auto parsed = read_database(result.database.bytes);
    for (const unsigned dataset : {2, 3}) {
        require(members(parsed, 101, dataset) == std::vector<std::uint32_t>({3, 4}), "Dependency not refreshed first");
        require(members(parsed, 102, dataset) == std::vector<std::uint32_t>{3}, "Dependent membership used stale snapshot");
        require(members(parsed, 103, dataset) == std::vector<std::uint32_t>({1, 2}), "Negative dependency is wrong");
    }
    require(result.playlists[0].playlist_id == 102 && result.playlists[0].changed_records == 2, "Report order or mirror count wrong");
    require(original.size() == source.bytes().size() && std::equal(original.begin(), original.end(), source.bytes().begin()), "Batch mutated source");
    options.max_rule_evaluations = 8;
    rejects<DatabaseError>([&] { refresh_all_primary_smart_playlists(source, options); }, "Per-playlist budgets escaped whole-job budget");
    options.max_rule_evaluations = 26;
    require(refresh_all_primary_smart_playlists(source, options).rule_evaluations == 26, "Exact global work limit rejected");
    SmartRefreshLimits limit; limit.max_playlists = 2;
    rejects<DatabaseError>([&] { refresh_all_primary_smart_playlists(source, options, limit); }, "Playlist limit ignored");
    limit = {}; limit.max_dependency_edges = 1;
    rejects<DatabaseError>([&] { refresh_all_primary_smart_playlists(source, options, limit); }, "Edge limit ignored");
    limit = {}; limit.max_pending_bytes = 1;
    rejects<DatabaseError>([&] { refresh_all_primary_smart_playlists(source, options, limit); }, "Pending bytes limit ignored");
    limit = {}; limit.max_document_bytes = 1;
    rejects<DatabaseError>([&] { refresh_all_primary_smart_playlists(source, options, limit); }, "Document limit ignored");
    limit = {}; limit.max_rule_nodes = 1;
    rejects<DatabaseError>([&] { refresh_all_primary_smart_playlists(source, options, limit); }, "Rule node limit ignored");
    std::stop_source stop; stop.request_stop(); options.stop = stop.get_token();
    try { refresh_all_primary_smart_playlists(source, options); throw std::runtime_error("Cancellation returned partial draft"); }
    catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong cancellation status"); }
}
void frozen_and_invalid_checks() {
    SmartPlaylistRefreshOptions options{0};
    const auto a = playlist(101, {numeric(40, 1, 102)}), b = playlist(102, {numeric(40, 0x02000001, 101)});
    const auto cycle = database({a, b});
    rejects<std::invalid_argument>([&] { refresh_all_primary_smart_playlists(cycle, options); }, "Negative cycle accepted");
    rejects<std::invalid_argument>([&] { refresh_all_primary_smart_playlists(database({playlist(101, {numeric(40, 1, 101)})}), options); }, "Self-reference accepted");
    const auto frozen = playlist(102, {numeric(40, 1, 101)}, false);
    const auto source = database({a, frozen});
    const auto result = refresh_all_primary_smart_playlists(source, options);
    require(result.evaluation_order == std::vector<std::uint64_t>{101} && !result.playlists[1].evaluated, "Frozen dependency was refreshed");
    require(members(read_database(result.database.bytes), 101) == std::vector<std::uint32_t>{2}, "Frozen snapshot membership not used");
    options.mode = SmartRefreshMode::explicit_refresh;
    rejects<std::invalid_argument>([&] { refresh_all_primary_smart_playlists(source, options); }, "Forced frozen dependency cycle accepted");
    options.mode = SmartRefreshMode::live_only;
    const auto disabled = database({playlist(101, {numeric(40, 1, 999)}, true, false)});
    require(members(read_database(refresh_all_primary_smart_playlists(disabled, options).database.bytes), 101).size() == 4, "Disabled dependency was followed");
    const auto missing = database({playlist(101, {numeric(40, 1, 999)})});
    rejects<std::invalid_argument>([&] { refresh_all_primary_smart_playlists(missing, options); }, "Missing dependency guessed empty");
    const auto manual = playlist(900, {}, true, true, false);
    const auto manual_source = database({playlist(101, {numeric(40, 1, 900)}), manual});
    require(members(read_database(refresh_all_primary_smart_playlists(manual_source, options).database.bytes), 101) == std::vector<std::uint32_t>{2}, "Manual playlist dependency failed");
    const auto duplicate = database({manual}, true);
    rejects<std::invalid_argument>([&] { refresh_all_primary_smart_playlists(duplicate, options); }, "Duplicate source identity accepted");
    const auto empty = database({manual});
    const auto kept = refresh_all_primary_smart_playlists(empty, options);
    require(!kept.database.content_changed && kept.playlists.empty() && kept.evaluation_order.empty(), "Manual-only database changed");
    std::vector<RecordDocument> chain;
    for (unsigned i = 1025; i > 0; --i)
        chain.push_back(playlist(10000 + i, {i == 1 ? numeric(22, 0x10, 2) : numeric(40, 1, 9999 + i)}));
    const auto long_source = database(chain);
    const auto long_result = refresh_all_primary_smart_playlists(long_source, options);
    require(long_result.evaluation_order.size() == 1025 && long_result.evaluation_order.front() == 10001 &&
            long_result.evaluation_order.back() == 11025, "Long graph traversal failed");
    require(members(read_database(long_result.database.bytes), 11025) == std::vector<std::uint32_t>({3, 4}), "Long dependency chain used stale data");
}
}
int main() {
    try { graph_checks(); frozen_and_invalid_checks(); std::cout << "Validated atomic smart dependency refresh, frozen leaves, cycles and global budgets\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
