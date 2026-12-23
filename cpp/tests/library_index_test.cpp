// SPDX-License-Identifier: MIT
#include "deintunes/ipod/library_index.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Error, class Operation> void rejects(Operation operation, const char* message) {
    try { operation(); }
    catch (const Error&) { return; }
    throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
LibraryIndexTrack track(std::string title) { LibraryIndexTrack result; result.title = std::move(title); return result; }
RecordDocument master_for(const std::vector<LibraryIndexTrack>& tracks, bool tables = true) {
    RecordDocument result;
    result.header.resize(184); std::copy_n("mhyp", 4, result.header.begin()); result.header[20] = 1;
    result.metadata.push_back(write_mhod_text(1, "Master"));
    if (tables) {
        auto indices = write_library_indices(tracks);
        result.metadata.insert(result.metadata.end(), indices.begin(), indices.end());
    }
    for (std::size_t i = 0; i < tracks.size(); ++i)
        result.entries.push_back(read_record(write_playlist_entry({static_cast<std::uint32_t>(100 + i)})));
    return read_record(write_record(result));
}
Bytes database_for(const std::vector<LibraryIndexTrack>& tracks, const RecordDocument& master, bool duplicate = false) {
    std::vector<Bytes> records;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        RecordDocument row; row.header.resize(624); std::copy_n("mhit", 4, row.header.begin());
        set_record_unsigned(row, "track_id", 100 + i);
        set_record_unsigned(row, "track_number", tracks[i].track_number);
        set_record_unsigned(row, "disc_number", tracks[i].disc_number);
        set_record_unsigned(row, "season_number", tracks[i].season_number);
        set_record_unsigned(row, "episode_number", tracks[i].episode_number);
        row.metadata.push_back(write_mhod_text(1, tracks[i].title));
        if (!tracks[i].artist.empty()) row.metadata.push_back(write_mhod_text(4, tracks[i].artist));
        if (!tracks[i].sort_name.empty()) row.metadata.push_back(write_mhod_text(27, tracks[i].sort_name));
        records.push_back(write_record(row));
    }
    const auto dataset = [&](std::uint32_t type, const std::vector<Bytes>& rows) {
        Bytes bytes(28); std::copy_n("mhsd", 4, bytes.begin()); put(bytes, 4, 16); put(bytes, 12, type);
        std::copy_n(type == 1 ? "mhlt" : "mhlp", 4, bytes.begin() + 16); put(bytes, 20, 12); put(bytes, 24, static_cast<std::uint32_t>(rows.size()));
        for (const auto& row : rows) bytes.insert(bytes.end(), row.begin(), row.end());
        put(bytes, 8, static_cast<std::uint32_t>(bytes.size())); return bytes;
    };
    const auto playlist = write_record(master);
    Bytes result(244); std::copy_n("mhbd", 4, result.begin()); put(result, 4, 244); put(result, 12, 1); put(result, 16, 79); put(result, 20, 3);
    result[32] = 2;
    const auto tracks_data = dataset(1, records), primary = dataset(2, duplicate ? std::vector<Bytes>{playlist, playlist} : std::vector<Bytes>{playlist}),
               podcasts = dataset(3, {playlist});
    for (const auto& data : {tracks_data, primary, podcasts}) result.insert(result.end(), data.begin(), data.end());
    put(result, 8, static_cast<std::uint32_t>(result.size())); return result;
}
void unicode_checks() {
    const auto key = make_library_text_key("The Stra\xc3\x9f" "e");
    require(key.sort_key == U"strasse" && key.jump_letter == 'T', "Article or casefold behavior differs");
    require(make_library_text_key("\xc3\xa9\xcc\xa7").sort_key == U"e\u0327\u0301", "Cross-character canonical reordering differs");
    require(make_library_text_key("\xea\xb0\x81").sort_key == U"\u1100\u1161\u11a8", "Hangul decomposition differs");
    require(make_library_text_key("\xc2\xb2").jump_letter == '0', "Unicode digit group differs");
    require(make_library_text_key("\xc2\xbd").jump_letter == 0xbd, "Numeric non-digit group differs");
    require(make_library_text_key("\xf0\x90\x90\x80Z").jump_letter == 'Z', "Non-BMP letter was truncated to u16");
    rejects<DatabaseError>([] { make_library_text_key(std::string(65537, 'a')); }, "Sort input limit ignored");
    std::string expanding;
    for (unsigned i = 0; i < 21845; ++i) expanding += "\xef\xb7\xba";
    rejects<DatabaseError>([&] { make_library_text_key(expanding); }, "Normalization expansion limit ignored");
}
void index_checks() {
    const std::vector<LibraryIndexTrack> tracks{track("Stra\xc3\x9f" "e"), track("STRASSE"), track("Alpha"), track("The Alpha")};
    const auto index = build_library_index(tracks, LibrarySort::title);
    require(index.positions == std::vector<std::uint32_t>({2, 3, 0, 1}), "Stable normalized-key sorting differs");
    require(index.jumps.size() == 3 && index.jumps[0].letter == 'A' && index.jumps[1].letter == 'T' &&
            index.jumps[2].letter == 'S' && index.jumps[2].count == 2, "Jump group partition differs");
    const auto table52 = write_library_index52(index), table53 = write_library_index53(index);
    require(table52.size() == 88 && table52[12] == 52 && table52[24] == 3 && table52[28] == 4 && table52[72] == 2, "MHOD 52 layout differs");
    require(table53.size() == 76 && table53[12] == 53 && table53[28] == 3 && table53[40] == 'A' && table53[48] == 1, "MHOD 53 layout differs");
    require(write_library_indices(tracks).size() == 10 && write_library_indices(tracks, {false, true}).size() == 12 &&
            write_library_indices(tracks, {true, true}).size() == 18 && write_library_indices({}).empty(), "Device category selection differs");
    const auto empty = build_library_index({}, LibrarySort::title);
    require(write_library_index52(empty).size() == 72 && write_library_index53(empty).size() == 40, "Empty index layout differs");
    auto invalid = index; invalid.positions[1] = invalid.positions[0];
    rejects<std::invalid_argument>([&] { write_library_index52(invalid); }, "Duplicate index position accepted");
    invalid = index; invalid.jumps[0].start = 1;
    rejects<std::invalid_argument>([&] { write_library_index53(invalid); }, "Jump group gap accepted");
    rejects<std::invalid_argument>([] { build_library_index({}, static_cast<LibrarySort>(999)); }, "Unknown sort category accepted");
    std::vector<LibraryIndexTrack> too_many(100001);
    rejects<DatabaseError>([&] { build_library_index(too_many, LibrarySort::title); }, "Track limit ignored");
}
void master_checks() {
    const std::vector<LibraryIndexTrack> before{track("Beta"), track("Alpha")}, after{track("Alpha"), track("Beta")};
    auto master = master_for(before);
    const auto original = write_record(master);
    require(write_record(rebuild_master_library_indices(master, before)) == original, "Unchanged master rebuild changed bytes");
    const auto rebuilt = rebuild_master_library_indices(master, after, {true, true});
    require(rebuilt.metadata.size() == master.metadata.size(), "Existing category selection changed implicitly");
    require(rebuilt.metadata[1][72] == 0 && master.metadata[1][72] == 1, "Index positions did not follow changed track order");
    require(write_record(master) == original && write_record(rebuilt.entries[0]) == write_record(master.entries[0]), "Rebuild modified source or playlist entries");
    auto& table = master.metadata[1];
    table.insert(table.begin() + 24, {1, 2, 3, 4, 5, 6, 7, 8});
    put(table, 4, 32); table[16] = 0xa5; table[40] = 0xff;
    table.insert(table.end(), {9, 8, 7}); put(table, 8, static_cast<std::uint32_t>(table.size()));
    const auto extended = rebuild_master_library_indices(master, after);
    require(extended.metadata[1][4] == 32 && extended.metadata[1][16] == 0xa5 && extended.metadata[1][24] == 1 &&
            extended.metadata[1][40] == 0xff && extended.metadata[1].back() == 7, "Index template discarded unknown bytes");
    auto broken = master_for(before); broken.metadata[2][42] = 1;
    const auto broken_bytes = write_record(broken);
    rejects<std::invalid_argument>([&] { rebuild_master_library_indices(broken, after); }, "Unknown jump padding discarded");
    require(write_record(broken) == broken_bytes, "Rejected rebuild changed source");
    broken = master_for(before); broken.metadata.erase(broken.metadata.begin() + 2);
    const auto mixed = rebuild_master_library_indices(broken, after);
    auto expected = master_for(after);
    expected.metadata.erase(expected.metadata.begin() + 2);
    require(write_record(mixed) == write_record(expected), "Mixed master gained an unwanted jump table");
    const std::vector<LibraryIndexTrack> grown{track("Beta"), track("Alpha"), track("Episode")};
    auto expanded = master_for(grown);
    broken.entries = expanded.entries;
    expanded.metadata.erase(expanded.metadata.begin() + 2);
    require(write_record(rebuild_master_library_indices(broken, grown, {}, {}, before.size())) ==
                write_record(expanded), "Adding an episode left stale mixed indices");
    broken = master_for(before); broken.metadata.erase(broken.metadata.begin() + 1);
    require(write_record(rebuild_master_library_indices(broken, after)) == write_record(master_for(after)),
            "A jump table without its permutation was not rebuilt consistently");
    broken.metadata[1][42] = 1;
    rejects<std::invalid_argument>([&] { rebuild_master_library_indices(broken, after); },
                                   "Malformed orphan jump table accepted");
    // An older device carries the permutations with no letter-jump table at all
    // (an iPod mini has no MHOD 53 anywhere); that whole shape is accepted and
    // nothing is invented on top of it.
    broken = master_for(before);
    broken.metadata.erase(std::remove_if(broken.metadata.begin(), broken.metadata.end(),
        [](const auto& object) { return object.size() > 12 && object[12] == 53; }), broken.metadata.end());
    require(!broken.metadata.empty(), "The fixture lost every index");
    const auto permutations_only = rebuild_master_library_indices(broken, after);
    require(permutations_only.metadata.size() == broken.metadata.size(),
        "A permutation-only master was changed");
    broken = master_for(before); broken.metadata.push_back(broken.metadata[1]);
    rejects<std::invalid_argument>([&] { rebuild_master_library_indices(broken, after); }, "Duplicate category accepted");
    // A category the retained writer never emits (an iPod mini carries 36) cannot
    // be re-permuted; both of its entries are dropped, which is what the
    // reference rewrite yields. Exactly one pair is rewritten here.
    broken = master_for(before);
    const auto category_of = [](const Bytes& object) {
        return static_cast<std::uint32_t>(object[24]) | (static_cast<std::uint32_t>(object[25]) << 8) |
               (static_cast<std::uint32_t>(object[26]) << 16) | (static_cast<std::uint32_t>(object[27]) << 24);
    };
    const auto stranger = category_of(broken.metadata[1]);
    std::size_t patched = 0;
    for (auto& object : broken.metadata)
        if (object.size() > 28 && (object[12] == 52 || object[12] == 53) && category_of(object) == stranger) {
            put(object, 24, 999);
            ++patched;
        }
    require(patched == 2, "The fixture did not expose one index pair");
    broken = read_record(write_record(broken));
    const auto with_unknown = rebuild_master_library_indices(broken, after);
    require(with_unknown.metadata.size() == broken.metadata.size() - 2,
        "An unknown category was not dropped");
    broken = master_for(before); broken.header[20] = 0;
    rejects<std::invalid_argument>([&] { rebuild_master_library_indices(broken, after); }, "Ordinary playlist accepted master indices");
    rejects<std::invalid_argument>([&] { rebuild_master_library_indices(master, {}); }, "Track/master count mismatch accepted");
    const auto fresh = rebuild_master_library_indices(master_for(before, false), after, {true, true});
    require(fresh.metadata.size() == 19, "Missing tables not generated for explicit device options");
}
void database_checks() {
    const std::vector<LibraryIndexTrack> old{track("Beta"), track("Alpha")}, current{track("Aardvark"), track("Alpha")};
    const auto master = master_for(old);
    const auto original_master = write_record(master);
    const auto source = database_for(current, master);
    const auto parsed = read_database(source);
    const auto tracks = library_tracks_from_database(parsed);
    require(tracks.size() == 2 && tracks[0].title == "Aardvark", "Parsed track metadata adapter differs");
    const auto rewritten = rebuild_primary_library_indices(parsed);
    require(rewritten.content_changed && parsed.bytes().size() == source.size(), "Primary master rebuild did not produce a draft");
    const auto output = read_database(rewritten.bytes);
    for (const auto& playlist : output.playlists) {
        const auto& chunk = playlist.record.chunk;
        const auto bytes = output.bytes({chunk.offset, chunk.total_length});
        if (playlist.dataset_type == 3) require(Bytes(bytes.begin(), bytes.end()) == original_master, "Primary rebuild touched podcast dataset");
        if (playlist.dataset_type == 2) require(read_record(bytes).metadata[1][72] == 0, "Primary rebuild ignored source titles");
    }
    require(std::equal(source.begin(), source.end(), parsed.bytes().begin()), "Primary rebuild changed source snapshot");
    for (const auto id : {0U, 101U}) {
        auto invalid = source; put(invalid, parsed.tracks[0].chunk.offset + 16, id);
        rejects<std::invalid_argument>([&] { rebuild_primary_library_indices(read_database(invalid)); }, "Missing or duplicate track ID accepted");
    }
    rejects<std::invalid_argument>([&] { rebuild_primary_library_indices(read_database(database_for(current, master, true))); }, "Ambiguous primary master accepted");
    auto broken = source;
    const auto first_track = parsed.tracks[0].chunk;
    put(broken, first_track.offset + first_track.header_length + 24, 99);
    rejects<std::invalid_argument>([&] { rebuild_primary_library_indices(read_database(broken)); }, "Opaque sort text treated as empty");
    for (const auto& playlist : parsed.playlists) if (playlist.dataset_type == 2) {
        broken = source; put(broken, playlist.entries[0].record.chunk.offset + 24, 999);
        rejects<std::invalid_argument>([&] { rebuild_primary_library_indices(read_database(broken)); }, "Foreign master track ID accepted");
    }
    std::stop_source stop; stop.request_stop();
    const auto cancelled = [&](auto operation) {
        try { operation(); }
        catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong cancellation error"); return; }
        throw std::runtime_error("Cancelled library operation completed");
    };
    cancelled([&] { build_library_index(current, LibrarySort::title, stop.get_token()); });
    cancelled([&] { write_library_indices(current, {}, stop.get_token()); });
    cancelled([&] { rebuild_master_library_indices(master, current, {}, stop.get_token()); });
    cancelled([&] { library_tracks_from_database(parsed, stop.get_token()); });
    cancelled([&] { rebuild_primary_library_indices(parsed, {}, stop.get_token()); });
    require(write_record(master) == original_master, "Cancelled rebuild changed source master");
}
}
int main() {
    try {
        unicode_checks(); index_checks(); master_checks(); database_checks();
        std::cout << "Validated Unicode sort keys, stable library permutations, jump partitions and master preservation\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
