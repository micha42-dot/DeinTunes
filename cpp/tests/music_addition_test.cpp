// SPDX-License-Identifier: MIT
#include "deintunes/ipod/music_addition.hpp"
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <limits>
#include <set>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) { try { operation(); } catch (const std::exception&) { return; } throw std::runtime_error(message); }
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) { for (unsigned i = 0; i < width; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i)); }
Bytes header(const char* magic, std::size_t size) { Bytes bytes(size); std::copy_n(magic, 4, bytes.begin()); put(bytes, 4, size); return bytes; }
RecordDocument playlist(std::uint64_t id, bool master) {
    RecordDocument row; row.header = header("mhyp", 184); set_record_unsigned(row, "playlist_id", id); set_record_unsigned(row, "playlist_id_2", master ? 0 : id); set_record_unsigned(row, "master_flag", master);
    row.metadata = {write_mhod_text(1, "Library")}; row.trailing_bytes = {0xab, 0xcd}; return row;
}
Bytes dataset(std::uint32_t type, const char* magic, const std::vector<Bytes>& records) {
    auto out = header("mhsd", 16); put(out, 12, type); auto list = header(magic, 12); put(list, 8, records.size()); out.insert(out.end(), list.begin(), list.end());
    for (const auto& record : records) out.insert(out.end(), record.begin(), record.end()); put(out, 8, out.size()); return out;
}
Bytes database(std::uint32_t version = 79) {
    auto root = header("mhbd", 244); put(root, 12, 1); put(root, 16, version); put(root, 20, 7); put(root, 24, 2000, 8); put(root, 32, 2, 2); put(root, 36, 3000, 8);
    auto category = playlist(500, true); set_record_unsigned(category, "mhsd5_type", 4);
    for (const auto& child : {dataset(1, "mhlt", {}), dataset(2, "mhlp", {write_record(playlist(100, true))}), dataset(3, "mhlp", {write_record(playlist(101, true))}),
        dataset(4, "mhla", {}), dataset(8, "mhli", {}), dataset(5, "mhlp", {write_record(category)})}) root.insert(root.end(), child.begin(), child.end());
    auto opaque = header("mhsd", 16); put(opaque, 12, 9); opaque.insert(opaque.end(), {1, 2, 3}); put(opaque, 8, opaque.size()); root.insert(root.end(), opaque.begin(), opaque.end()); put(root, 8, root.size()); return root;
}
std::uint64_t number(const DatabaseContent& db, const RecordIndex& record, std::string_view key) { const auto field = db.field(record, key); return field ? std::get<std::uint64_t>(*field) : 0; }
NewMp3Track input() {
    NewMp3Track track; track.title = "New song"; track.artist = "Artist"; track.album = "Album"; track.genre = "Rock";
    track.device_location = ":iPod_Control:Music:F00:NEW.mp3"; track.size_bytes = 123456; track.duration_ms = 120000; track.bitrate_kbps = 192; return track;
}
MusicAdditionOptions options() {
    MusicAdditionOptions result(1700000000); result.new_playlist_title = "New playlist";
    result.identity_source = [next = std::uint64_t{10000}]() mutable { return next++; }; return result;
}
void checks() {
    auto raw = database(); const Bytes device{0, 1, 2, 3, 4, 5, 6, 7}; sign_hash58(raw, device); const auto source = read_database(raw);
    auto request = input(); auto settings = options(); const auto result = prepare_music_addition(source, request, settings);
    require(result.database->tracks.size() == 1 && result.database->albums.size() == 1 && result.database->artists.size() == 1 && result.references.references_consistent(), "New track/album/artist references are incomplete");
    require(result.track_id == 3 && result.album_id == 1 && result.artist_id == 2 && result.track_persistent_id == 10000 && result.playlist_id == 10003, "ID allocation or authoring order changed");
    require(result.category_playlists_to_finalize == std::vector<std::uint64_t>{500}, "Unfinalized firmware category was hidden");
    const auto& created = result.database->tracks[0].chunk;
    require(number(*result.database, created, "filetype") == 0x4d503320 && number(*result.database, created, "mp3_flag") == 1 && number(*result.database, created, "has_artwork") == 2 && number(*result.database, created, "not_played_flag") == 2, "Fresh format/playback defaults were erased");
    for (const auto& row : result.database->playlists) if (row.dataset_type == 2 || row.dataset_type == 3) {
        require(row.entries.size() == 1 && number(*result.database, row.entries[0].record.chunk, "track_id") == result.track_id, "New master/playlist membership is missing");
        if (number(*result.database, row.record.chunk, "master_flag")) require(std::any_of(row.record.metadata.begin(), row.record.metadata.end(), [](const auto& item) { return item.type == 52; }), "Master sort indices were not created");
    }
    const auto& original_opaque = source.index.datasets.back().chunk; const auto& copied_opaque = result.database->index.datasets.back().chunk;
    require(std::equal(source.bytes({original_opaque.offset, original_opaque.total_length}).begin(), source.bytes({original_opaque.offset, original_opaque.total_length}).end(), result.database->bytes({copied_opaque.offset, copied_opaque.total_length}).begin()), "Opaque source dataset changed");
    require(verify_hash58(source.bytes(), device) && !verify_hash58(result.database->bytes(), device), "New draft was misrepresented as signed");
    // The second insertion must validate old-sized index templates, retain old
    // records, reuse exact album/artist identities, and append a new track ID.
    request.device_location = ":iPod_Control:Music:F01:NEXT.mp3"; request.title = "Another song";
    const auto second = prepare_music_addition(*result.database, request, settings);
    require(second.track_id == 4 && second.album_id == result.album_id && second.artist_id == result.artist_id && second.database->albums.size() == 1 && second.database->artists.size() == 1 && second.references.references_consistent(), "Existing identities or growing sort indices were not preserved");
    const auto& first = result.database->tracks.front().chunk; const auto& kept = second.database->tracks.front().chunk;
    require(std::equal(result.database->bytes({first.offset, first.total_length}).begin(), result.database->bytes({first.offset, first.total_length}).end(), second.database->bytes({kept.offset, kept.total_length}).begin()), "Existing track bytes were rewritten");
    require(number(*second.database, second.database->tracks.back().chunk, "db_track_id") != result.track_persistent_id, "Persistent ID collision was not retried");
    // Unused album-artist metadata is preserved, not interpreted merely because
    // all requested album keys are now indexed together.
    auto untouched_album = read_record(result.database->bytes({result.database->albums[0].chunk.offset, result.database->albums[0].chunk.total_length}));
    untouched_album.metadata.push_back(write_mhod_text(201, "Duplicate unused identity"));
    const std::vector<RecordReplacement> unused_edit{{result.database->albums[0].chunk.offset, write_record(untouched_album)}};
    const auto unused_source = read_database(rewrite_database_records(result.database->bytes(), unused_edit).bytes);
    auto unrelated = request; unrelated.album = "Unrelated album";
    const auto unrelated_result = prepare_music_addition(unused_source, unrelated, settings);
    require(unrelated_result.database->albums.size() == 2, "Unrelated source album metadata blocked authoring");
    rejects([&] { prepare_music_addition(unused_source, request, settings); }, "Needed ambiguous album-artist identity was guessed");
    // Live smart selections include the new track; frozen selections stay frozen.
    auto live = playlist(600, false), frozen = playlist(601, false);
    SmartPreferences prefs; prefs.check_rules = 0; prefs.check_limits = 0;
    live.metadata.push_back(write_smart_preferences(prefs)); live.metadata.push_back(write_smart_rules({}));
    prefs.live_update = 0; frozen.metadata.push_back(write_smart_preferences(prefs)); frozen.metadata.push_back(write_smart_rules({}));
    const auto& source_lists = source.index.datasets[1];
    const auto smart_source = rebuild_database_lists(source.bytes(), std::vector<DatabaseListEdit>{{source_lists.chunk.offset,
        {ExistingDatabaseRecord{source_lists.records[0].offset}, write_record(live), write_record(frozen)}}});
    const auto with_smart = prepare_music_addition(read_database(smart_source.draft.bytes), input(), options());
    const auto live_change = std::find_if(with_smart.smart_playlists.begin(), with_smart.smart_playlists.end(), [](const auto& change) { return change.playlist_id == 600; });
    const auto frozen_change = std::find_if(with_smart.smart_playlists.begin(), with_smart.smart_playlists.end(), [](const auto& change) { return change.playlist_id == 601; });
    require(live_change != with_smart.smart_playlists.end() && live_change->evaluated && live_change->added_track_ids == std::vector<std::uint32_t>{with_smart.track_id} && frozen_change != with_smart.smart_playlists.end() && !frozen_change->evaluated, "Authoring skipped live/frozen smart-playlist policy");
    auto duplicate_album = read_record(result.database->bytes({result.database->albums[0].chunk.offset, result.database->albums[0].chunk.total_length}));
    set_record_unsigned(duplicate_album, "album_id", 99); set_record_unsigned(duplicate_album, "sql_id", 20000);
    const auto& album_list = result.database->index.datasets[3];
    const auto ambiguous = rebuild_database_lists(result.database->bytes(), std::vector<DatabaseListEdit>{{album_list.chunk.offset,
        {ExistingDatabaseRecord{album_list.records[0].offset}, write_record(duplicate_album)}}});
    rejects([&] { prepare_music_addition(read_database(ambiguous.draft.bytes), request, options()); }, "Ambiguous album identity was guessed");
    std::vector<RecordReplacement> maximum_ids;
    auto maximum_track = read_record(result.database->bytes({first.offset, first.total_length})); set_record_unsigned(maximum_track, "track_id", std::numeric_limits<std::uint32_t>::max());
    maximum_ids.push_back({first.offset, write_record(maximum_track)});
    for (const auto& row : result.database->playlists) if (!row.entries.empty()) {
        auto playlist_record = read_record(result.database->bytes({row.record.chunk.offset, row.record.chunk.total_length}));
        for (auto& entry : playlist_record.entries) set_record_unsigned(entry, "track_id", std::numeric_limits<std::uint32_t>::max());
        maximum_ids.push_back({row.record.chunk.offset, write_record(playlist_record)});
    }
    const auto full = read_database(rewrite_database_records(result.database->bytes(), maximum_ids).bytes);
    DeviceIdentityAllocator exhausted(full); rejects([&] { exhausted.next_record_id(); }, "32-bit ID exhaustion wrapped around");
    auto allocator = DeviceIdentityAllocator(*result.database, [n = 0U]() mutable -> std::uint64_t { return n++ < 2 ? 10000 : 20000; });
    require(allocator.next_persistent_id() == 20000, "Colliding persistent candidates were accepted");
    DeviceIdentityAllocator zero(source, [] { return 0; }); rejects([&] { zero.next_persistent_id(); }, "Zero ID source did not exhaust retries");
    DeviceIdentityAllocator secure(source); std::set<std::uint64_t> secure_ids;
    for (unsigned i = 0; i < 16; ++i) require(secure_ids.insert(secure.next_persistent_id()).second, "OS RNG allocation returned duplicate IDs");
    for (const auto version : {25U, 45U, 79U}) {
        const auto profile = prepare_music_addition(read_database(database(version)), input(), options());
        require(profile.database->tracks[0].chunk.header_length == (version == 25 ? 328U : version == 45 ? 504U : 624U), "Wrong new-track profile header size");
    }
    auto invalid = request; invalid.device_location = input().device_location;
    rejects([&] { prepare_music_addition(*result.database, invalid, settings); }, "Duplicate device media path accepted");
    for (const auto* path : {":iPod_Control:Music:F00:..mp3", ":iPod_Control:Music:F00:CON.mp3", ":iPod_Control:Music:F00:../bad.mp3", "C:\\Music\\song.mp3", ":iPod_Control:Music:F00:track.wav"}) {
        invalid = input(); invalid.device_location = path; rejects([&] { prepare_music_addition(source, invalid, settings); }, "Unsafe/unsupported device path accepted");
    }
    invalid = input(); invalid.sample_rate_hz = 12345; rejects([&] { prepare_music_addition(source, invalid, settings); }, "Invalid sample rate accepted");
    invalid = input(); invalid.title = std::string(10000, 'x'); rejects([&] { prepare_music_addition(source, invalid, settings); }, "Silent title truncation accepted");
    invalid = input(); invalid.artist = std::string("a\0b", 3); rejects([&] { prepare_music_addition(source, invalid, settings); }, "NUL metadata accepted");
    // The retained writer derives the MHIT profile from the version class, so 80
    // (0x50) is authored exactly like 0x4f; only versions without a profile are
    // refused. Measured against write_mhit for 0x50.
    rejects([&] { prepare_music_addition(read_database(database(18)), input(), settings); },
        "Version without an MHIT profile was accepted");
    const auto unknown_but_modern = prepare_music_addition(read_database(database(80)), input(), settings);
    require(unknown_but_modern.database->tracks.size() == 1, "Version 0x50 was rejected");
    settings.identity_source = [] { return 100; }; rejects([&] { prepare_music_addition(source, input(), settings); }, "Stuck colliding ID provider succeeded");
    settings = options(); settings.stop = std::stop_token{}; std::stop_source stop; stop.request_stop(); settings.stop = stop.get_token();
    bool cancelled = false; try { prepare_music_addition(source, input(), settings); } catch (const DatabaseError& error) { cancelled = error.code() == DatabaseErrorCode::cancelled; }
    require(cancelled && std::equal(source.bytes().begin(), source.bytes().end(), raw.begin(), raw.end()), "Cancelled authoring modified its source");
    std::stop_source during; settings = options(); settings.stop = during.get_token(); settings.identity_source = [&during] { during.request_stop(); return 4444; };
    cancelled = false; try { prepare_music_addition(source, input(), settings); } catch (const DatabaseError& error) { cancelled = error.code() == DatabaseErrorCode::cancelled; }
    require(cancelled, "Authoring ignored cancellation during identity generation");
}
void batch_checks() {
    const auto raw = database(); const auto source = read_database(raw);
    std::vector<NewMp3Track> inputs;
    for (unsigned i = 0; i < 128; ++i) {
        auto track = input(); track.title = "Track " + std::to_string(i);
        track.device_location = ":iPod_Control:Music:F00:BATCH" + std::to_string(i) + ".mp3";
        track.artist = i % 3 == 0 ? "Other artist" : "Artist";
        track.album = i % 5 == 0 ? "Other album" : "Album";
        track.album_artist = "Shared album artist";
        inputs.push_back(std::move(track));
    }
    const auto batch = prepare_music_batch_addition(source, inputs, options());
    require(batch.database->tracks.size() == inputs.size() && batch.tracks.size() == inputs.size() && batch.database->albums.size() == 2 && batch.database->artists.size() == 2 && batch.references.references_consistent(), "Batch did not share new album/artist identities");
    std::set<std::uint32_t> ids; std::set<std::uint64_t> persistent;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        require(ids.insert(batch.tracks[i].track_id).second && persistent.insert(batch.tracks[i].track_persistent_id).second, "Batch allocated duplicate identities");
        require(number(*batch.database, batch.database->tracks[i].chunk, "track_id") == batch.tracks[i].track_id, "Batch identity manifest lost input order");
        if (i >= 5) require(batch.tracks[i].album_id == batch.tracks[i % 5 ? 1 : 0].album_id, "New album was allocated once per song");
    }
    for (const auto& list : batch.database->playlists) if (list.dataset_type == 2 || list.dataset_type == 3) {
        require(list.entries.size() == inputs.size(), "Batch master or new playlist lost members");
        for (std::size_t i = 0; i < inputs.size(); ++i) require(number(*batch.database, list.entries[i].record.chunk, "track_id") == batch.tracks[i].track_id && number(*batch.database, list.entries[i].record.chunk, "track_persistent_id") == batch.tracks[i].track_persistent_id, "Batch playlist order or persistent reference changed");
    }
    require(batch.category_playlists_to_finalize == std::vector<std::uint64_t>{500}, "Batch claimed firmware categories were finalized");
    // One composition must match repeated real authoring with a shared allocator
    // stream, while avoiding all intermediate full database rebuilds.
    auto settings = options(); settings.new_playlist_title.reset();
    std::uint64_t seed = 10000; settings.identity_source = [&] { return seed++; };
    const auto start = std::chrono::steady_clock::now();
    const auto once = prepare_music_batch_addition(source, inputs, settings);
    const auto batch_end = std::chrono::steady_clock::now();
    seed = 10000; auto sequential = std::make_shared<const DatabaseContent>(read_database(raw));
    for (const auto& track : inputs) sequential = prepare_music_addition(*sequential, track, settings).database;
    const auto sequential_end = std::chrono::steady_clock::now();
    require(std::equal(once.database->bytes().begin(), once.database->bytes().end(), sequential->bytes().begin(), sequential->bytes().end()), "Batch differs from equivalent sequential authoring");
    // Diagnostic only: wall-clock ratios are not stable assertions on shared CI.
    std::cout << "128 tracks: batch " << std::chrono::duration_cast<std::chrono::microseconds>(batch_end - start).count()
        << " us, repeated single additions " << std::chrono::duration_cast<std::chrono::microseconds>(sequential_end - batch_end).count() << " us\n";
    std::size_t random_calls = 0; settings.identity_source = [&] { ++random_calls; return 20000; };
    auto invalid = inputs; invalid.back().size_bytes = 0;
    rejects([&] { prepare_music_batch_addition(source, invalid, settings); }, "Invalid late batch item accepted");
    invalid = inputs; invalid.back().device_location = ":iPod_Control:Music:F00:batch0.MP3";
    rejects([&] { prepare_music_batch_addition(source, invalid, settings); }, "Case-variant duplicate within batch accepted");
    invalid = inputs; invalid.back().device_location = inputs.front().device_location;
    rejects([&] { prepare_music_batch_addition(*batch.database, invalid, settings); }, "Duplicate source path accepted by batch");
    rejects([&] { prepare_music_batch_addition(source, {}, settings); }, "Empty music batch accepted");
    const std::vector<NewMp3Track> oversized(10001);
    rejects([&] { prepare_music_batch_addition(source, oversized, settings); }, "Oversized batch accepted");
    require(random_calls == 0, "Invalid input consumed identities before batch validation finished");
    // Cancellation after preparing several items still exposes no partial draft.
    std::stop_source stop; settings = options(); settings.stop = stop.get_token(); seed = 10000;
    settings.identity_source = [&] { if (seed == 10010) stop.request_stop(); return seed++; };
    bool cancelled = false;
    try { prepare_music_batch_addition(source, inputs, settings); } catch (const DatabaseError& error) { cancelled = error.code() == DatabaseErrorCode::cancelled; }
    require(cancelled && std::equal(source.bytes().begin(), source.bytes().end(), raw.begin(), raw.end()), "Cancelled batch modified its source or ignored cancellation");
}
}
int main() {
    try { checks(); batch_checks(); std::cout << "Validated single/batch MP3 authoring, shared identities, masters, indices, profiles, RNG, rejection and cancellation\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
