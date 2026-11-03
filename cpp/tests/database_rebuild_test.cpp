// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/metadata.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <algorithm>
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) { try { operation(); } catch (const std::exception&) { return; } throw std::runtime_error(message); }
void put(Bytes& bytes, std::size_t at, std::uint32_t value) { for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (i * 8)); }
Bytes header(const char* magic, std::size_t size) { Bytes bytes(size, 0xa5); std::copy_n(magic, 4, bytes.begin()); put(bytes, 4, static_cast<std::uint32_t>(size)); return bytes; }
Bytes track(std::uint32_t id, const std::string& title) {
    RecordDocument record; record.header = header("mhit", 212);
    set_record_unsigned(record, "track_id", id); set_record_unsigned(record, "db_track_id", 1000 + id);
    record.metadata = {write_mhod_text(1, title)}; record.trailing_bytes = {0xab, 0xcd, 0xef}; return write_record(record);
}
Bytes playlist(const std::string& title) {
    RecordDocument record; record.header = header("mhyp", 184);
    record.metadata = {write_mhod_text(1, title)}; record.entries = {read_record(write_playlist_entry({1})), read_record(write_playlist_entry({2, 1}))};
    return write_record(record);
}
Bytes dataset(std::uint32_t type, const char* magic, const std::vector<Bytes>& records) {
    auto bytes = header("mhsd", 24); put(bytes, 12, type);
    auto list = header(magic, 28); put(list, 8, static_cast<std::uint32_t>(records.size())); bytes.insert(bytes.end(), list.begin(), list.end());
    for (const auto& record : records) bytes.insert(bytes.end(), record.begin(), record.end());
    put(bytes, 8, static_cast<std::uint32_t>(bytes.size())); return bytes;
}
Bytes database() {
    auto bytes = header("mhbd", 272); put(bytes, 12, 1); put(bytes, 16, 79); put(bytes, 20, 6);
    for (const auto& child : {dataset(1, "mhlt", {track(1, "One"), track(2, std::string(500, 'B'))}),
            dataset(3, "mhlp", {playlist("Distinct type 3")}), dataset(2, "mhlp", {playlist("Type 2")}),
            dataset(5, "mhlp", {playlist("Distinct type 5")}), dataset(6, "mhlt", {})}) bytes.insert(bytes.end(), child.begin(), child.end());
    auto opaque = header("mhsd", 24); put(opaque, 12, 999); opaque.insert(opaque.end(), {0, 1, 2, 3, 4}); put(opaque, 8, static_cast<std::uint32_t>(opaque.size()));
    bytes.insert(bytes.end(), opaque.begin(), opaque.end()); put(bytes, 8, static_cast<std::uint32_t>(bytes.size())); return bytes;
}
Bytes slice(const Bytes& source, const RecordIndex& index) { return {source.begin() + static_cast<std::ptrdiff_t>(index.offset), source.begin() + static_cast<std::ptrdiff_t>(index.offset + index.total_length)}; }
void checks() {
    auto source = database(); const Bytes device{0, 1, 2, 3, 4, 5, 6, 7}; sign_hash58(source, device);
    const auto before = source; const auto index = index_database(source);
    const auto& tracks = index.datasets[0]; const auto& lists = index.datasets[2];
    const auto unchanged = rebuild_database_lists(source, {});
    require(unchanged.draft.bytes == source && !unchanged.draft.content_changed && unchanged.lists.empty(), "Empty rebuild changed the database");
    DatabaseListEdit same{tracks.chunk.offset, {ExistingDatabaseRecord{tracks.records[0].offset}, ExistingDatabaseRecord{tracks.records[1].offset}}};
    require(!rebuild_database_lists(source, std::vector{same}).draft.content_changed, "Identity list was not byte-identical");
    std::vector<DatabaseListEdit> edits{
        {lists.chunk.offset, {ExistingDatabaseRecord{lists.records[0].offset}, playlist("Added")}},
        {tracks.chunk.offset, {ExistingDatabaseRecord{tracks.records[1].offset}, track(3, "Added track"), ExistingDatabaseRecord{tracks.records[0].offset}}}};
    const auto rebuilt = rebuild_database_lists(source, edits);
    const auto result = read_database(rebuilt.draft.bytes); const auto out = index_database(rebuilt.draft.bytes);
    require(rebuilt.draft.content_changed && rebuilt.draft.source_hashing_scheme == 1 && result.tracks.size() == 3 && result.playlists.size() == 4, "Insertion did not rebuild counts");
    require(result.tracks[0].metadata[0].text == std::string(500, 'B') && result.tracks[1].metadata[0].text == "Added track" && result.tracks[2].metadata[0].text == "One", "Explicit record order was lost");
    for (const auto i : {1U, 3U, 4U, 5U}) require(slice(source, index.datasets[i].chunk) == slice(rebuilt.draft.bytes, out.datasets[i].chunk), "Unedited/opaque dataset changed");
    require(slice(source, tracks.records[1]) == slice(rebuilt.draft.bytes, out.datasets[0].records[0]), "Retained record lost unknown bytes");
    require(std::equal(source.begin() + 244, source.begin() + 272, rebuilt.draft.bytes.begin() + 244), "Extended root header changed");
    require(rebuilt.lists.size() == 2 && rebuilt.lists[0].dataset_source_offset == tracks.chunk.offset && rebuilt.lists[0].inserted_records == 1 && rebuilt.lists[0].removed_source_offsets.empty(), "Rebuild deltas lost deterministic source order");
    require(verify_hash58(source, device) && !verify_hash58(rebuilt.draft.bytes, device), "Rebuild draft was falsely treated as signed");
    // Explicit removal does not silently repair or remove related datasets.
    DatabaseListEdit remove{tracks.chunk.offset, {ExistingDatabaseRecord{tracks.records[0].offset}}};
    const auto removed = rebuild_database_lists(source, std::vector{remove}, {source.size(), source.size()});
    require(index_database(removed.draft.bytes).datasets[0].records.size() == 1 && removed.lists[0].removed_source_offsets == std::vector{tracks.records[1].offset}, "Removal manifest or count is incorrect");
    remove.records.clear(); const auto empty = rebuild_database_lists(source, std::vector{remove});
    require(index_database(empty.draft.bytes).datasets[0].records.empty() && empty.lists[0].removed_source_offsets.size() == 2, "Empty list did not retain its header/count");
    DatabaseListEdit fill{index.datasets[4].chunk.offset, {track(9, "Previously empty")}};
    require(index_database(rebuild_database_lists(source, std::vector{fill}).draft.bytes).datasets[4].records.size() == 1, "Previously empty known list cannot be populated");
    // Only the final output budget matters: an old large source may shrink.
    const auto smaller = removed.draft.bytes.size();
    require(rebuild_database_lists(source, std::vector{DatabaseListEdit{tracks.chunk.offset, {ExistingDatabaseRecord{tracks.records[0].offset}}}}, {source.size(), smaller}).draft.bytes.size() == smaller, "Valid shrinking draft exceeded intermediate accounting");
    rejects([&] { rebuild_database_lists(source, edits, {source.size(), rebuilt.draft.bytes.size() - 1}); }, "Output byte budget ignored");
    rejects([&] { rebuild_database_lists(source, {}, {source.size() - 1, source.size()}); }, "Source byte budget ignored");
    rejects([&] { rebuild_database_lists(source, {}, {source.size(), source.size(), 1}); }, "Source record budget ignored");
    rejects([&] { rebuild_database_lists(source, {}, {source.size(), source.size(), 100, 1}); }, "Dataset budget ignored");
    rejects([&] { rebuild_database_lists(source, edits, {source.size(), rebuilt.draft.bytes.size(), 5}); }, "Output record budget ignored");
    rejects([&] { rebuild_database_lists(source, std::vector{same, same}); }, "Duplicate dataset edit accepted");
    for (const auto offset : {std::size_t{0}, tracks.chunk.offset + 1, source.size() + 1})
        rejects([&] { rebuild_database_lists(source, std::vector{DatabaseListEdit{offset, {}}}); }, "Invalid dataset offset accepted");
    rejects([&] { rebuild_database_lists(source, std::vector{DatabaseListEdit{index.datasets.back().chunk.offset, {}}}); }, "Opaque dataset removal accepted");
    for (const auto offset : {tracks.records[0].offset + 1, lists.records[0].offset, source.size()})
        rejects([&] { rebuild_database_lists(source, std::vector{DatabaseListEdit{tracks.chunk.offset, {ExistingDatabaseRecord{offset}}}}); }, "Invalid/cross-dataset record reference accepted");
    same.records.push_back(same.records[0]); rejects([&] { rebuild_database_lists(source, std::vector{same}); }, "Duplicate source record accepted");
    for (auto bytes : {Bytes{}, playlist("Wrong record type"), Bytes{'b', 'a', 'd'}})
        rejects([&] { rebuild_database_lists(source, std::vector{DatabaseListEdit{tracks.chunk.offset, {bytes}}}); }, "Malformed/wrong inserted record accepted");
    auto malformed = track(4, "Truncated"); malformed.pop_back();
    rejects([&] { rebuild_database_lists(source, std::vector{DatabaseListEdit{tracks.chunk.offset, {malformed}}}); }, "Truncated inserted record accepted");
    malformed = track(4, "Trailing"); malformed.push_back(0);
    rejects([&] { rebuild_database_lists(source, std::vector{DatabaseListEdit{tracks.chunk.offset, {malformed}}}); }, "Unaccounted inserted bytes accepted");
    std::stop_source stop; stop.request_stop();
    bool cancelled = false; try { rebuild_database_lists(source, edits, {}, stop.get_token()); } catch (const DatabaseError& error) { cancelled = error.code() == DatabaseErrorCode::cancelled; }
    require(cancelled && source == before, "Cancellation/rebuild changed the immutable source");
}
}
int main() {
    try { checks(); std::cout << "Validated list insertion/removal/order, opaque preservation, deltas, signatures, budgets and cancellation\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
