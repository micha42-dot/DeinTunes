// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database_references.hpp"
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/podcast_grouping.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <algorithm>
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) { try { operation(); } catch (const std::exception&) { return; } throw std::runtime_error(message); }
void put(Bytes& bytes, std::size_t at, std::uint32_t value) { for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i)); }
Bytes header(const char* magic, std::size_t size) { Bytes bytes(size); std::copy_n(magic, 4, bytes.begin()); put(bytes, 4, static_cast<std::uint32_t>(size)); return bytes; }
RecordDocument track(std::uint32_t id) {
    RecordDocument value; value.header = header("mhit", 624); set_record_unsigned(value, "track_id", id);
    set_record_unsigned(value, "db_track_id", 1000 + id); set_record_unsigned(value, "db_track_id_2", 1000 + id);
    set_record_unsigned(value, "album_id", 10); set_record_unsigned(value, "artist_id_ref", 20);
    value.metadata = {write_mhod_text(1, "Track " + std::to_string(id))}; return value;
}
RecordDocument playlist(std::uint64_t id, bool master, std::initializer_list<std::uint32_t> members) {
    RecordDocument value; value.header = header("mhyp", 184); set_record_unsigned(value, "playlist_id", id);
    set_record_unsigned(value, "playlist_id_2", master ? 0 : id); set_record_unsigned(value, "master_flag", master);
    for (auto member : members) { PlaylistEntryValues entry; entry.track_id = member; entry.track_persistent_id = 1000 + member; value.entries.push_back(read_record(write_playlist_entry(entry))); }
    value.metadata = {write_mhod_text(1, "Playlist")}; return value;
}
Bytes dataset(std::uint32_t type, const char* magic, const std::vector<Bytes>& records) {
    auto bytes = header("mhsd", 16); put(bytes, 12, type); auto list = header(magic, 12); put(list, 8, static_cast<std::uint32_t>(records.size()));
    bytes.insert(bytes.end(), list.begin(), list.end()); for (const auto& record : records) bytes.insert(bytes.end(), record.begin(), record.end());
    put(bytes, 8, static_cast<std::uint32_t>(bytes.size())); return bytes;
}
Bytes database() {
    auto root = header("mhbd", 244); put(root, 12, 1); put(root, 16, 79); put(root, 20, 7);
    RecordDocument album, artist; album.header = header("mhia", 92); artist.header = header("mhii", 48);
    set_record_unsigned(album, "album_id", 10); set_record_unsigned(album, "album_track_db_id", 1001); set_record_unsigned(artist, "artist_id", 20);
    auto grouped = playlist(200, false, {}); set_record_unsigned(grouped, "playlist_kind_flags", 1);
    const std::vector<PodcastTrack> episodes{{1, "Show", 1001}, {2, "Show", 1002}};
    grouped.entries = write_podcast_group_entries(episodes, 1).entries;
    for (const auto& child : {dataset(1, "mhlt", {write_record(track(1)), write_record(track(2))}),
            dataset(2, "mhlp", {write_record(playlist(100, true, {1, 2})), write_record(playlist(200, false, {1, 1, 2}))}),
            dataset(3, "mhlp", {write_record(grouped)}), dataset(5, "mhlp", {write_record(playlist(200, false, {2}))}),
            dataset(4, "mhla", {write_record(album)}), dataset(8, "mhli", {write_record(artist)})}) root.insert(root.end(), child.begin(), child.end());
    auto opaque = header("mhsd", 16); put(opaque, 12, 9); opaque.push_back(0xab); put(opaque, 8, static_cast<std::uint32_t>(opaque.size())); root.insert(root.end(), opaque.begin(), opaque.end());
    put(root, 8, static_cast<std::uint32_t>(root.size())); return root;
}
template<class F> Bytes change(const Bytes& source, const RecordIndex& index, F operation) {
    auto record = read_record(std::span<const std::uint8_t>(source).subspan(index.offset, index.total_length)); operation(record);
    return rewrite_database_records(source, std::vector<RecordReplacement>{{index.offset, write_record(record)}}).bytes;
}
void has(const Bytes& bytes, ReferenceIssueCode code, std::uint64_t id) {
    const auto db = read_database(bytes); const auto report = inspect_database_references(db);
    require(!report.references_consistent() && report.complete, "Corrupt references reported consistent");
    require(std::any_of(report.issues.begin(), report.issues.end(), [&](const auto& issue) { return issue.code == code && issue.identity == id; }), "Expected reference issue not reported");
    require(report.issues == inspect_database_references(db).issues, "Reference diagnostics are nondeterministic");
}
void checks() {
    auto source = database(); const Bytes device{0, 1, 2, 3, 4, 5, 6, 7}; sign_hash58(source, device); const auto before = source;
    const auto db = read_database(source); const auto clean = inspect_database_references(db);
    require(clean.references_consistent() && clean.uninspected_dataset_types == std::vector<std::uint32_t>{9}, "Valid repeated tracks, independent mirrors or podcast groups were rejected");
    require(verify_hash58(db.bytes(), device) && std::equal(db.bytes().begin(), db.bytes().end(), source.begin(), source.end()), "Inspection mutated source/signature");
    has(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "track_id", 1); }), ReferenceIssueCode::duplicate_track_id, 1);
    has(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "db_track_id", 1001); }), ReferenceIssueCode::duplicate_track_persistent_id, 1001);
    has(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "track_id", 0); }), ReferenceIssueCode::missing_track_id, 0);
    has(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "db_track_id", 0); }), ReferenceIssueCode::missing_track_persistent_id, 0);
    has(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "db_track_id_2", 9999); }), ReferenceIssueCode::conflicting_track_alias, 9999);
    has(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "album_id", 99); }), ReferenceIssueCode::dangling_album, 99);
    has(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "artist_id_ref", 99); }), ReferenceIssueCode::dangling_artist, 99);
    has(change(source, db.albums[0].chunk, [](auto& row) { set_record_unsigned(row, "album_track_db_id", 9999); }), ReferenceIssueCode::dangling_album_track, 9999);
    has(change(source, db.albums[0].chunk, [](auto& row) { set_record_unsigned(row, "album_id", 0); }), ReferenceIssueCode::missing_album_id, 0);
    has(change(source, db.artists[0].chunk, [](auto& row) { set_record_unsigned(row, "artist_id", 0); }), ReferenceIssueCode::missing_artist_id, 0);
    const auto& master = db.playlists[0].record.chunk; const auto& user = db.playlists[1].record.chunk; const auto& podcast = db.playlists[2].record.chunk;
    has(change(source, user, [](auto& row) { set_record_unsigned(row, "playlist_id", 100); }), ReferenceIssueCode::duplicate_playlist_id, 100);
    has(change(source, user, [](auto& row) { set_record_unsigned(row, "playlist_id_2", 9999); }), ReferenceIssueCode::conflicting_playlist_alias, 9999);
    has(change(source, master, [](auto& row) { set_record_unsigned(row, "master_flag", 0); }), ReferenceIssueCode::missing_master, 0);
    has(change(source, user, [](auto& row) { set_record_unsigned(row, "master_flag", 1); }), ReferenceIssueCode::duplicate_master, 200);
    has(change(source, master, [](auto& row) { row.entries.pop_back(); }), ReferenceIssueCode::master_missing_track, 2);
    has(change(source, master, [](auto& row) { row.entries.push_back(row.entries.front()); }), ReferenceIssueCode::master_duplicate_track, 1);
    has(change(source, user, [](auto& row) { set_record_unsigned(row.entries[0], "track_id", 99); }), ReferenceIssueCode::dangling_track, 99);
    has(change(source, user, [](auto& row) { set_record_unsigned(row.entries[0], "track_persistent_id", 9999); }), ReferenceIssueCode::conflicting_entry_persistent_id, 9999);
    has(change(source, user, [](auto& row) { set_record_unsigned(row.entries[0], "track_id", 0); }), ReferenceIssueCode::missing_entry_track, 0);
    has(change(source, podcast, [](auto& row) { set_record_unsigned(row.entries[1], "group_id_ref", 99); }), ReferenceIssueCode::dangling_group, 99);
    has(change(source, podcast, [](auto& row) { set_record_unsigned(row.entries[1], "group_id_ref", 0); }), ReferenceIssueCode::dangling_group, 0);
    has(change(source, podcast, [](auto& row) { set_record_unsigned(row.entries[1], "group_id", 1); }), ReferenceIssueCode::duplicate_entry_id, 1);
    has(change(source, podcast, [](auto& row) { set_record_unsigned(row.entries[0], "podcast_group_flag", 2); }), ReferenceIssueCode::unsupported_group_flag, 2);
    has(change(source, podcast, [](auto& row) { set_record_unsigned(row.entries[0], "track_id", 1); }), ReferenceIssueCode::invalid_group_header, 1);
    has(change(source, podcast, [](auto& row) { set_record_unsigned(row, "playlist_kind_flags", 0); }), ReferenceIssueCode::unexpected_group_header, 1);
    has(change(source, user, [](auto& row) { set_record_unsigned(row, "parent_folder_playlist_id", 9999); }), ReferenceIssueCode::dangling_parent, 9999);
    has(change(source, user, [](auto& row) { set_record_unsigned(row, "parent_folder_playlist_id", 100); }), ReferenceIssueCode::parent_not_folder, 100);
    has(change(source, user, [](auto& row) { set_record_unsigned(row, "playlist_kind_flags", 0x100); set_record_unsigned(row, "parent_folder_playlist_id", 200); }), ReferenceIssueCode::folder_cycle, 200);
    const auto missing_artist = read_database(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "artist_id_ref", 99); }));
    const auto exact = inspect_database_references(missing_artist, {300000, 1000000, 1}); require(exact.complete && exact.issues.size() == 1, "Exact issue budget incorrectly truncated report");
    const auto broken = read_database(change(source, db.tracks[1].chunk, [](auto& row) { set_record_unsigned(row, "track_id", 0); set_record_unsigned(row, "db_track_id", 0); }));
    const auto limited = inspect_database_references(broken, {300000, 1000000, 1}); require(!limited.complete && !limited.references_consistent() && limited.issues.size() == 1, "Issue overflow masqueraded as a complete report");
    rejects([&] { inspect_database_references(db, {1, 1000000, 100}); }, "Record budget ignored");
    rejects([&] { inspect_database_references(db, {300000, 1, 100}); }, "Entry budget ignored");
    rejects([&] { inspect_database_references(db, {300000, 1000000, 0}); }, "Zero report budget accepted");
    rejects([&] { inspect_database_references(db, {300000, 1000000, 100, 1}); }, "Dataset budget ignored");
    const auto removed_track = rebuild_database_lists(source, std::vector<DatabaseListEdit>{{db.index.datasets[0].chunk.offset, {ExistingDatabaseRecord{db.tracks[1].chunk.offset}}}});
    has(removed_track.draft.bytes, ReferenceIssueCode::dangling_track, 1);
    std::stop_source stop; stop.request_stop(); bool cancelled = false;
    try { inspect_database_references(db, {}, stop.get_token()); } catch (const DatabaseError& error) { cancelled = error.code() == DatabaseErrorCode::cancelled; }
    require(cancelled && before == source, "Cancellation mutated or silently accepted references");
    // Long reversed parent chains must not recurse or rescan their full ancestry.
    std::vector<DatabaseListRecord> folders{ExistingDatabaseRecord{master.offset}};
    for (std::uint64_t id = 19999; id >= 10000; --id) {
        auto folder = playlist(id, false, {}); set_record_unsigned(folder, "playlist_kind_flags", 0x100);
        set_record_unsigned(folder, "parent_folder_playlist_id", id == 10000 ? 0 : id - 1); folders.push_back(write_record(folder));
    }
    const auto draft = rebuild_database_lists(source, std::vector<DatabaseListEdit>{{db.index.datasets[1].chunk.offset, std::move(folders)}});
    require(inspect_database_references(read_database(draft.draft.bytes)).references_consistent(), "Deep valid folder chain was rejected");
}
}
int main() {
    try { checks(); std::cout << "Validated IDs, cross-record links, playlist namespaces, groups, master coverage, folders and bounded diagnostics\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
