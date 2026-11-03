// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database_rewrite.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/metadata.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <algorithm>
#include <bit>
#include <iostream>
#include <limits>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
template<class Error, class Operation> void rejects(Operation operation, const char* message) {
    try { operation(); }
    catch (const Error&) { return; }
    throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
void magic(Bytes& bytes, std::size_t at, const char* text) { std::copy_n(text, 4, bytes.begin() + static_cast<std::ptrdiff_t>(at)); }
RecordDocument track(std::string title) {
    RecordDocument value;
    value.header.resize(156); magic(value.header, 0, "mhit");
    set_record_unsigned(value, "track_id", 42);
    value.metadata.push_back(write_mhod_text(1, title));
    return value;
}
Bytes database() {
    const auto first = write_record(track("A")), second = write_record(track(std::string(100, 'B')));
    Bytes bytes(244 + 28);
    magic(bytes, 0, "mhbd"); put(bytes, 4, 244); put(bytes, 12, 1); put(bytes, 16, 79); put(bytes, 20, 2);
    bytes[32] = 2; bytes[48] = 1;
    magic(bytes, 244, "mhsd"); put(bytes, 248, 16); put(bytes, 252, static_cast<std::uint32_t>(28 + first.size() + second.size())); put(bytes, 256, 1);
    magic(bytes, 260, "mhlt"); put(bytes, 264, 12); put(bytes, 268, 2);
    bytes.insert(bytes.end(), first.begin(), first.end()); bytes.insert(bytes.end(), second.begin(), second.end());
    const auto at = bytes.size(); bytes.resize(at + 20);
    magic(bytes, at, "mhsd"); put(bytes, at + 4, 16); put(bytes, at + 8, 20); put(bytes, at + 12, 9);
    magic(bytes, at + 16, "raw!"); put(bytes, 8, static_cast<std::uint32_t>(bytes.size()));
    return bytes;
}
void record_checks() {
    auto value = track("A");
    value.header.resize(624, 0xa5);
    value.trailing_bytes = {1, 2, 3};
    auto opaque = write_mhod_text(1, "Opaque"); put(opaque, 12, 999); value.metadata.push_back(opaque);
    const auto original = write_record(value);
    require(write_record(read_record(original)) == original, "Record roundtrip lost unknown data");
    auto copy = read_record(original);
    set_record_unsigned(copy, "db_track_id", 0xfedcba9889abcdefULL);
    set_record_signed(copy, "volume", -255);
    set_record_float(copy, "sample_rate_2", 44100.25F);
    for (std::size_t i = 0; i < 21; ++i) copy.header[0x103 + i] = static_cast<std::uint8_t>(i);
    const auto raw = std::span<const std::uint8_t>{copy.header}.subspan(0x103, 20);
    const Bytes expected(raw.begin(), raw.end());
    set_record_bytes(copy, "hash_0x104", raw);
    require(std::equal(expected.begin(), expected.end(), copy.header.begin() + 0x104), "Aliased raw field edit changed bytes");
    require(copy.trailing_bytes == value.trailing_bytes && copy.metadata == value.metadata, "Field edit changed unrelated data");
    const auto header = copy.header;
    rejects<std::out_of_range>([&] { set_record_unsigned(copy, "vbr_flag", 256); }, "u8 overflow accepted");
    rejects<std::out_of_range>([&] { set_record_signed(copy, "volume", std::numeric_limits<std::int64_t>::min()); }, "i32 overflow accepted");
    rejects<std::invalid_argument>([&] { set_record_unsigned(copy, "child_count", 0); }, "Structural count edit accepted");
    rejects<std::invalid_argument>([&] { set_record_unsigned(copy, "volume", 1); }, "Wrong integer kind accepted");
    rejects<std::invalid_argument>([&] { set_record_bytes(copy, "hash_0x104", Bytes(19)); }, "Wrong opaque field size accepted");
    require(copy.header == header, "Rejected field edit changed input");
    auto legacy = track("Legacy");
    rejects<std::invalid_argument>([&] { set_record_unsigned(legacy, "media_type", 1); }, "Legacy field synthesized");
    RecordDocument playlist;
    playlist.header.resize(184); magic(playlist.header, 0, "mhyp");
    playlist.metadata.push_back(write_mhod_text(1, "Playlist"));
    playlist.entries.push_back(read_record(write_playlist_entry({42, 0, 1})));
    playlist.entries[0].trailing_bytes = {9, 8, 7};
    playlist.playlist_string_count_bias = 16;
    const auto playlist_bytes = write_record(playlist);
    require(write_record(read_record(playlist_bytes)) == playlist_bytes, "Playlist roundtrip changed entries or string count");
    auto parsed = read_record(playlist_bytes);
    parsed.metadata.push_back(write_mhod_text(8, "Comment"));
    const auto edited = write_record(parsed);
    require(edited[40] == 18 && read_record(edited).entries[0].trailing_bytes == Bytes({9, 8, 7}), "Playlist count or entry trailer lost");
    parsed.entries.push_back(track("Wrong"));
    rejects<DatabaseError>([&] { write_record(parsed); }, "Playlist accepted nested track record");
    auto excessive = track("Too many"); excessive.metadata.resize(100000);
    rejects<DatabaseError>([&] { write_record(excessive); }, "Record node budget ignored");
    excessive = track("Too large"); excessive.trailing_bytes.resize(16 * 1024 * 1024);
    rejects<DatabaseError>([&] { write_record(excessive); }, "Record byte budget ignored");
}
void rewrite_checks() {
    auto source = database();
    const Bytes id{0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    sign_hash58(source, id);
    const auto before = source;
    const auto index = index_database(source);
    const auto& first = index.datasets[0].records[0]; const auto& second = index.datasets[0].records[1];
    const auto unchanged = rewrite_database_records(source, {});
    require(unchanged.bytes == source && !unchanged.content_changed && unchanged.source_hashing_scheme == 1, "Empty rewrite changed source");
    const std::vector<RecordReplacement> same{{first.offset, Bytes(source.begin() + static_cast<std::ptrdiff_t>(first.offset), source.begin() + static_cast<std::ptrdiff_t>(first.offset + first.total_length))}};
    require(!rewrite_database_records(source, same).content_changed, "Identical replacement reported a change");
    // A growing earlier record plus a shrinking later one must respect the
    // final size limit, independent of replacement order or intermediate sums.
    std::vector<RecordReplacement> edits{{second.offset, write_record(track("A"))}, {first.offset, write_record(track(std::string(100, 'C')))}};
    const auto draft = rewrite_database_records(source, edits, source.size());
    require(draft.bytes.size() == source.size() && draft.content_changed, "Balanced rewrite size/order differs");
    const auto parsed = read_database(draft.bytes);
    require(parsed.tracks[0].metadata[0].text == std::string(100, 'C') && parsed.tracks[1].metadata[0].text == "A", "Replacement record order differs");
    require(std::equal(source.end() - 20, source.end(), draft.bytes.end() - 20), "Opaque dataset changed");
    require(verify_hash58(source, id) && !verify_hash58(draft.bytes, id), "Draft incorrectly treated as signed");
    require(source == before, "Rewrite modified source");
    auto invalid = edits; invalid[1].source_offset = first.offset + 1;
    rejects<std::invalid_argument>([&] { rewrite_database_records(source, invalid); }, "Interior byte offset accepted");
    invalid = edits; invalid[1].source_offset = second.offset;
    rejects<std::invalid_argument>([&] { rewrite_database_records(source, invalid); }, "Duplicate replacement accepted");
    invalid = edits; invalid[1].source_offset = index.datasets[1].chunk.offset;
    rejects<std::invalid_argument>([&] { rewrite_database_records(source, invalid); }, "Opaque dataset overwrite accepted");
    invalid = edits; invalid[1].bytes = write_playlist_entry({42});
    rejects<std::invalid_argument>([&] { rewrite_database_records(source, invalid); }, "Replacement changed record type");
    invalid = edits; invalid[1].bytes.clear();
    rejects<DatabaseError>([&] { rewrite_database_records(source, invalid); }, "Empty record deletion accepted");
    rejects<DatabaseError>([&] { rewrite_database_records(source, {}, source.size() - 1); }, "Source size limit ignored");
    edits.resize(1); edits[0] = {first.offset, write_record(track(std::string(100, 'C')))};
    rejects<DatabaseError>([&] { rewrite_database_records(source, edits, source.size()); }, "Output size limit ignored");
    const auto grown = rewrite_database_records(source, edits);
    require(grown.bytes.size() > source.size() && index_database(grown.bytes).datasets[0].chunk.total_length > index.datasets[0].chunk.total_length,
            "Parent lengths did not grow");
}
}
int main() {
    try {
        record_checks(); rewrite_checks();
        std::cout << "Validated record preservation, raw field edits, playlist entries and immutable database rewrites\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
