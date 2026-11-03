// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database.hpp"
#include "deintunes/ipod/metadata.hpp"
#include <functional>
#include <iostream>

using namespace deintunes::ipod;
using Bytes = std::vector<std::uint8_t>;

void put32(Bytes& data, std::size_t at, std::uint32_t value) {
    for (unsigned n = 0; n < 4; ++n) data.at(at + n) = static_cast<std::uint8_t>(value >> (8 * n));
}
void magic(Bytes& data, std::size_t at, const char* value) {
    for (unsigned n = 0; n < 4; ++n) data.at(at + n) = static_cast<std::uint8_t>(value[n]);
}
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
void rejects(const Bytes& data, const char* message) {
    try { (void)index_database(data); }
    catch (const DatabaseError&) { return; }
    throw std::runtime_error(message);
}
Bytes valid() {
    // Protocol vector: root, track dataset, one record. No device filesystem.
    Bytes data(104);
    magic(data, 0, "mhbd"); put32(data, 4, 64); put32(data, 8, 104);
    put32(data, 12, 1); put32(data, 16, 79); put32(data, 20, 1);
    put32(data, 24, 0x89abcdef); put32(data, 28, 0xfedcba98);
    data[32] = 2; data[48] = 1;
    magic(data, 64, "mhsd"); put32(data, 68, 16); put32(data, 72, 40); put32(data, 76, 1);
    magic(data, 80, "mhlt"); put32(data, 84, 12); put32(data, 88, 1);
    magic(data, 92, "mhit"); put32(data, 96, 12); put32(data, 100, 12);
    return data;
}

Bytes metadata_vector(std::uint32_t encoding, const Bytes& text, std::uint32_t type = 1) {
    const std::size_t track = 92, object = track + 156;
    Bytes data(object + 40 + text.size());
    magic(data, 0, "mhbd"); put32(data, 4, 64); put32(data, 8, static_cast<std::uint32_t>(data.size()));
    put32(data, 12, 1); put32(data, 16, 79); put32(data, 20, 1);
    magic(data, 64, "mhsd"); put32(data, 68, 16); put32(data, 72, static_cast<std::uint32_t>(data.size() - 64)); put32(data, 76, 1);
    magic(data, 80, "mhlt"); put32(data, 84, 12); put32(data, 88, 1);
    magic(data, track, "mhit"); put32(data, track + 4, 156); put32(data, track + 8, static_cast<std::uint32_t>(data.size() - track)); put32(data, track + 12, 1);
    put32(data, track + 16, 123); put32(data, track + 64, 0xffffffff);
    magic(data, object, "mhod"); put32(data, object + 4, 24); put32(data, object + 8, static_cast<std::uint32_t>(40 + text.size()));
    put32(data, object + 12, type); put32(data, object + 24, encoding); put32(data, object + 28, static_cast<std::uint32_t>(text.size()));
    for (std::size_t n = 0; n < text.size(); ++n) data[object + 40 + n] = text[n];
    return data;
}
void metadata_checks() {
    auto source = metadata_vector(1, {'A', 0, 0x3c, 0xd8, 0xb5, 0xdf, 0, 0});
    const auto db = read_database(source);
    require(db.tracks[0].metadata[0].text == std::string("A\xf0\x9f\x8e\xb5\0", 6), "UTF-16 supplementary character or NUL lost");
    require(std::get<std::int64_t>(*db.field(db.tracks[0].chunk, "volume")) == -1, "Signed header field lost");
    require(!db.field(db.tracks[0].chunk, "media_type"), "Absent extended field invented");
    source[0] = 0;
    require(db.bytes()[0] == 'm', "Database does not own its immutable snapshot");
    const auto invalid = read_database(metadata_vector(1, {0, 0xd8, 'A', 0, 1}));
    require(invalid.tracks[0].metadata[0].text == "\xef\xbf\xbd" "A\xef\xbf\xbd", "Malformed UTF-16 replacement differs");
    const auto truncated_pair = read_database(metadata_vector(1, {0, 0xd8, 1}));
    require(truncated_pair.tracks[0].metadata[0].text == "\xef\xbf\xbd", "Truncated surrogate must be one replacement");
    const auto utf8 = read_database(metadata_vector(2, {0xe0, 0x80, 0x80, 'A', 0xe2, 0x82}));
    require(utf8.tracks[0].metadata[0].text == "\xef\xbf\xbd\xef\xbf\xbd\xef\xbf\xbd" "A\xef\xbf\xbd", "Malformed UTF-8 replacement differs");
    const auto opaque = read_database(metadata_vector(1, {'A', 0}, 999));
    require(!opaque.tracks[0].metadata[0].text, "Unknown metadata pretends to be text");
    require(opaque.bytes({opaque.tracks[0].metadata[0].chunk.offset, 42}).size() == 42, "Opaque metadata lost");
    for (const auto offset : {92U + 12, 248U + 28}) {
        auto corrupt = metadata_vector(1, {'A', 0});
        put32(corrupt, offset, 0xffffffff);
        try { (void)read_database(corrupt); throw std::runtime_error("Metadata exceeded its parent"); }
        catch (const DatabaseError&) {}
    }
}

int main() {
    try {
        const auto original = valid();
        auto bytes = original;
        const auto db = index_database(bytes);
        require(db.database_id == 0xfedcba9889abcdefULL, "64-bit database ID lost precision");
        require(db.platform == 2 && db.version == 79 && db.hashing_scheme == 1, "Header mismatch");
        require(db.datasets.size() == 1 && db.datasets[0].records.size() == 1, "Record count mismatch");
        require(db.datasets[0].records[0].offset == 92, "Record offset mismatch");
        require(bytes == original, "Reader modified its input");
        for (std::size_t n = 0; n < original.size(); ++n)
            rejects(Bytes(original.begin(), original.begin() + static_cast<std::ptrdiff_t>(n)), "Truncation accepted");
        for (const auto [offset, value] : std::vector<std::pair<std::size_t, std::uint32_t>>{
                 {4, 0}, {4, 0xffffffff}, {8, 63}, {8, 0xffffffff}, {20, 0xffffffff},
                 {68, 12}, {72, 0}, {72, 0xffffffff}, {84, 0}, {88, 0xffffffff},
                 {96, 0}, {100, 0}, {100, 0xffffffff}}) {
            bytes = original; put32(bytes, offset, value);
            rejects(bytes, "Malformed length/count accepted");
        }
        bytes = original; bytes[0] = 0xff; rejects(bytes, "Non-ASCII magic accepted");
        bytes = original; magic(bytes, 92, "mhyp"); rejects(bytes, "Wrong list item accepted");
        bytes = original; put32(bytes, 12, 2);
        try { (void)index_database(bytes); throw std::runtime_error("Compressed database accepted"); }
        catch (const DatabaseError& error) {
            require(error.code() == DatabaseErrorCode::compressed_unsupported, "Wrong compressed error");
        }
        bytes = original; put32(bytes, 76, 99);
        const auto opaque = index_database(bytes);
        require(!opaque.datasets[0].list_magic && opaque.datasets[0].records.empty(), "Unknown dataset pretends to be a list");
        require(opaque.datasets[0].chunk.total_length == 40, "Opaque range lost");
        metadata_checks();
        std::cout << "Validated hierarchy, 104 truncations, malformed lengths/counts, 64-bit IDs and opaque datasets\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
