// SPDX-License-Identifier: MIT
// The byte breakdown of a classic iTunesDB and the read-only field inspection
// (application/database_storage.py:382-413 and :170-244).
#include "storage_breakdown.hpp"
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop::qt;

namespace {

using Bytes = std::vector<std::uint8_t>;

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index)
        bytes.at(at + index) = static_cast<std::uint8_t>(value >> (index * 8));
}

// A chunk header plus the children laid out behind it. word3 is the total length
// for fixed-size chunks; the list chunks overwrite it with their child count.
Bytes container(const char* magic, std::uint32_t header_length, const Bytes& children) {
    const auto total = header_length + children.size();
    Bytes bytes(total, 0);
    std::copy_n(magic, 4, bytes.begin());
    put(bytes, 4, header_length);
    put(bytes, 8, static_cast<std::uint32_t>(total));
    std::copy(children.begin(), children.end(), bytes.begin() + header_length);
    return bytes;
}

Bytes joined(const std::vector<Bytes>& parts) {
    Bytes all;
    for (const auto& part : parts) all.insert(all.end(), part.begin(), part.end());
    return all;
}

// A UTF-16LE string MHOD: type at 0x0C, encoding at 0x18, declared byte count at
// 0x1C, payload from 0x28 (database_storage.py:612-625).
Bytes mhod(std::uint32_t type, const std::u16string& text) {
    const auto payload = text.size() * 2;
    const auto total = 0x28 + payload;
    Bytes bytes(total, 0);
    std::copy_n("mhod", 4, bytes.begin());
    put(bytes, 4, 0x28);
    put(bytes, 8, static_cast<std::uint32_t>(total));
    put(bytes, 0x0C, type);
    put(bytes, 0x18, 1); // 1 = UTF-16LE
    put(bytes, 0x1C, static_cast<std::uint32_t>(payload));
    for (std::size_t index = 0; index < text.size(); ++index) {
        const auto unit = static_cast<std::uint32_t>(text[index]);
        bytes[0x28 + index * 2] = static_cast<std::uint8_t>(unit & 0xFF);
        bytes[0x28 + index * 2 + 1] = static_cast<std::uint8_t>(unit >> 8);
    }
    return bytes;
}

Bytes track(const std::vector<Bytes>& objects) {
    Bytes bytes = container("mhit", 0x18, joined(objects));
    put(bytes, 0x0C, static_cast<std::uint32_t>(objects.size())); // MHOD count
    return bytes;
}

Bytes track_list(const std::vector<Bytes>& tracks) {
    Bytes bytes = container("mhlt", 0x0C, joined(tracks));
    put(bytes, 8, static_cast<std::uint32_t>(tracks.size())); // child count
    return bytes;
}

Bytes dataset(std::uint32_t type, const Bytes& list) {
    Bytes bytes = container("mhsd", 0x18, list);
    put(bytes, 0x0C, type);
    return bytes;
}

Bytes database(const Bytes& child) {
    Bytes bytes = container("mhbd", 0x18, child);
    put(bytes, 0x14, 1); // dataset count
    return bytes;
}

} // namespace
namespace {

void checks() {
    // ── Labels and the truncatable set (itunesdb_shared/constants.py:121-212,
    //    database_storage.py:124-141). ──
    require(storage_chunk_label("mhit") == "Track Item", "a track label is wrong");
    require(storage_chunk_label("mhlp") == "Playlist or Podcast List", "a list label is wrong");
    require(storage_chunk_label("zzzz") == "zzzz", "an unknown chunk must keep its letters");
    require(storage_mhod_label(8) == "Comment", "MHOD 8 is not labelled");
    require(storage_mhod_label(300) == "Artist (Used by Artist Item)", "MHOD 300 is not labelled");
    require(storage_mhod_label(999) == "MHOD 999", "an unknown MHOD type is not labelled");
    require(storage_mhod_label(std::nullopt) == "Unknown MHOD", "a missing MHOD type is not labelled");
    require(is_truncatable_mhod_type(8), "a comment must be truncatable");
    require(is_truncatable_mhod_type(25), "a show locale must be truncatable");
    require(!is_truncatable_mhod_type(1), "a title must not be truncatable");
    require(!is_truncatable_mhod_type(2), "a location must not be truncatable");

    // ── One database, one dataset, one list, two tracks with a title and a
    //    comment each. ──
    const Bytes first = track({mhod(1, u"A"), mhod(8, u"Erste")});
    const Bytes second = track({mhod(1, u"A"), mhod(8, u"Zweite")});
    const Bytes fixture = database(dataset(1, track_list({first, second})));

    const auto tree = build_classic_storage_tree(fixture, fixture.size());
    require(tree.label == "iTunesDB", "the root is not the database");
    require(tree.kind == "classic_database", "the root kind is wrong");
    require(tree.bytes == fixture.size(), "the root must cover the whole file");
    require(tree.detail == QString::number(static_cast<qulonglong>(fixture.size())) +
                                " logical bytes",
            "the logical byte detail is wrong");

    const auto* set = tree.find("Dataset");
    require(set != nullptr, "the dataset node is missing");
    const auto* list = set->find("Track List");
    require(list != nullptr, "the track list node is missing");
    require(list->detail == "1 chunk", "a list must report one chunk");

    const auto* items = list->find("Track Item");
    require(items != nullptr, "the track items are missing");
    require(items->bytes == first.size() + second.size(), "the track bytes are wrong");
    require(items->detail == "2 chunks", "the track count is wrong, got " + items->detail.toStdString());
    // Header and grouped data objects account for everything in this fixture.
    require(items->find("Header") != nullptr, "the chunk header node is missing");
    require(items->find("Unattributed bytes") == nullptr, "a complete node must not report slack");

    const auto* objects = items->find("Data objects");
    require(objects != nullptr, "the data object group is missing");
    require(objects->detail == "4 MHODs", "the MHOD count is wrong");
    require(objects->bytes == items->bytes - 2 * 0x18, "the data object bytes are wrong");

    const auto* title = objects->find("Title");
    require(title != nullptr && title->mhod_type == 1, "the title leaf is missing");
    require(title->bytes == 2 * (0x28 + 2), "the title bytes are wrong");
    require(title->detail == "2 MHODs; 4 string bytes", "the title detail is wrong");

    const auto* comment = objects->find("Comment");
    require(comment != nullptr && comment->mhod_type == 8, "the comment leaf is missing");
    require(comment->bytes == (0x28 + 10) + (0x28 + 12), "the comment bytes are wrong");
    require(comment->detail == "2 MHODs; 22 string bytes", "the comment detail is wrong");
    require(comment->children.empty(), "a leaf must not have children");

    // ── The stored values, read-only (database_storage.py:170-244). ──
    const auto values = read_storage_field_values(fixture, 8);
    require(values.size() == 2, "both comments must be listed");
    require(values[0].value == "Erste" && values[0].bytes == 10, "the first comment is wrong");
    require(values[1].value == "Zweite" && values[1].bytes == 12, "the second comment is wrong");
    require(read_storage_field_values(fixture, 1).empty(),
            "an untruncatable type must not be inspected");

    // ── A file too small or too broken to walk yields an error node. ──
    const auto tiny = build_classic_storage_tree(Bytes(5, 0), 5);
    require(tiny.kind == "error" && tiny.detail == "File is too small to inspect.",
            "a short file was not reported");
    const auto broken = build_classic_storage_tree(Bytes(20, 0), 20);
    require(broken.kind == "error" && broken.detail == "Could not read chunk headers.",
            "a broken header was not reported");
    require(read_storage_field_values(Bytes(20, 0), 8).empty(), "a broken file must yield nothing");

    // ── The physical size is named when it differs from the logical one. ──
    const auto compressed = build_classic_storage_tree(fixture, fixture.size() + 100);
    require(compressed.detail.contains("physical bytes"),
            "a compressed database must name its physical size");
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated the storage breakdown: chunk labels, MHOD labels, the "
                     "truncatable set, the container tree, unattributed bytes and the "
                     "read-only field inspection\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

