// SPDX-License-Identifier: MIT
#include "deintunes/ipod/artwork_database.hpp"
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) {
    try { operation(); } catch (const DatabaseError&) { return; } throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
ArtworkCatalog catalog() {
    ArtworkThumbnail thumb; thumb.format_id = 1061; thumb.offset = 128; thumb.size = thumb.size_2 = 200;
    thumb.width = 10; thumb.height = 10; thumb.filename = ":F1061_2.ithmb";
    ArtworkImage image; image.image_id = 64; image.track_persistent_id = 0xfedcba9876543210ULL;
    image.source_size = 800; image.thumbnails.push_back(thumb);
    ArtworkCatalog result; result.next_image_id = 65; result.images.push_back(image); result.file_formats.push_back({1061, 200});
    return result;
}
void checks() {
    auto document = make_artwork_database(catalog());
    const auto raw = write_artwork_database(document), before = raw;
    auto parsed = read_artwork_database(raw);
    require(write_artwork_database(parsed) == raw, "Artwork roundtrip changed bytes");
    auto result = artwork_catalog(parsed);
    require(result.images.at(0).track_persistent_id == 0xfedcba9876543210ULL, "64-bit artwork track link truncated");
    require(result.images[0].thumbnails[0].filename == ":F1061_2.ithmb", "Artwork filename changed");
    // Opaque photo records, headers, trailers and unknown dataset payloads
    // must survive actual edits to unrelated image records.
    parsed.root.header[70] = 0x89; parsed.root.payload = {0x88, 0x90}; parsed.trailing_bytes = {0x65};
    auto& photo = parsed.root.children[1].children[0]; put(photo.header, 8, 1); photo.payload = {'m', 'h', 'b', 'a', 0x98};
    auto unknown = parsed.root.children[1]; put(unknown.header, 12, 99); unknown.children.clear(); unknown.payload = {1, 2, 3, 4};
    parsed.root.children.push_back(unknown);
    auto& item = parsed.root.children[0].children[0].children[0];
    item.header.resize(164, 0xab); item.payload = {9, 6}; put(item.header, 16, 67);
    const auto changed = write_artwork_database(parsed);
    auto again = read_artwork_database(changed);
    require(write_artwork_database(again) == changed, "Opaque artwork data lost");
    require(again.root.children[1].children[0].payload == photo.payload && again.root.header[70] == 0x89, "Photo or unknown header changed");
    require(artwork_catalog(again).images[0].image_id == 67 && raw == before, "Edit mutated input snapshot");
    auto& filename = again.root.children[0].children[0].children[0].children[0].children[0].children[0];
    filename.payload[4] = 99;
    require(!artwork_catalog(again).images[0].thumbnails[0].filename, "Unknown encoding guessed");
    const auto opaque_string = write_artwork_database(again);
    require(write_artwork_database(read_artwork_database(opaque_string)) == opaque_string, "Unknown string encoding lost");
    put(filename.payload, 0, 0xfffffff0U);
    rejects([&] { write_artwork_database(again); }, "Truncated declared string accepted");
    for (const std::size_t length : {0, 4, 31, 131})
        rejects([&] { read_artwork_database(std::span(raw).first(length)); }, "Truncated artwork root accepted");
    // Every recursive read is bounded by its direct parent, not the whole file.
    auto bad = raw; put(bad, 132 + 8, 96 + 92 + 52);
    rejects([&] { read_artwork_database(bad); }, "Child escaped dataset bounds");
    bad = raw; put(bad, 132 + 96 + 8, 0xffffffffU);
    rejects([&] { read_artwork_database(bad); }, "Impossible image count accepted");
    auto duplicate = document; duplicate.root.children[0].children[0].children.push_back(document.root.children[0].children[0].children[0]);
    rejects([&] { artwork_catalog(duplicate); }, "Duplicate artwork ID accepted");
    document.root.children[0].children.clear();
    rejects([&] { write_artwork_database(document); }, "Missing artwork list accepted");
    const auto text = "Cover \xf0\x9f\x8e\xa7 \xc3\xa4";
    for (const auto type : {1, 3}) require(artwork_string(make_artwork_string(type, text)) == text, "Artwork Unicode string changed");
    rejects([&] { make_artwork_string(2, "bad"); }, "Image container accepted as string");
    rejects([&] { make_artwork_string(3, std::string(65537, 'a')); }, "Artwork text budget ignored");
    rejects([&] { make_artwork_string(1, std::string(65536, '\xff')); }, "Expanded replacement text budget ignored");
    auto missing = catalog(); missing.images[0].thumbnails[0].filename.reset();
    rejects([&] { make_artwork_database(missing); }, "Missing filename silently replaced");
    for (const auto text : {"", " \t", ":Artwork:", "Artwork/"}) {
        missing.images[0].thumbnails[0].filename = text;
        rejects([&] { make_artwork_database(missing); }, "Empty basename silently replaced");
    }
    auto huge = make_artwork_database({}); huge.root.children[0].children[0].children.resize(100001);
    rejects([&] { write_artwork_database(huge); }, "Artwork node budget ignored");
    // Replacing an ArtworkDB keeps the unknown root header spans [32,48) and
    // [60,68); a shorter reference header is ignored instead of half-copied.
    {
        const auto base = write_artwork_database(make_artwork_database(catalog()));
        auto reference = base;
        for (std::size_t at = 32; at < 48; ++at) reference[at] = static_cast<std::uint8_t>(0xA0 + at);
        for (std::size_t at = 60; at < 68; ++at) reference[at] = static_cast<std::uint8_t>(0xB0 + at);
        const auto adopted = write_artwork_database(make_artwork_database(catalog(), {}, reference));
        for (std::size_t at = 32; at < 48; ++at)
            require(adopted[at] == reference[at], "Root header span 32..48 not adopted");
        for (std::size_t at = 60; at < 68; ++at)
            require(adopted[at] == reference[at], "Root header span 60..68 not adopted");
        for (const std::size_t at : {std::size_t{16}, std::size_t{20}, std::size_t{28}, std::size_t{48}})
            require(adopted[at] == base[at], "Structural root field was overwritten");
        const std::vector<std::uint8_t> too_short(reference.begin(), reference.begin() + 40);
        require(write_artwork_database(make_artwork_database(catalog(), {}, too_short)) == base,
                "Short reference header changed the root");
    }
    std::stop_source stop; stop.request_stop();
    for (const int operation : {0, 1, 2, 3}) {
        try {
            if (operation == 0) read_artwork_database(raw, stop.get_token());
            else if (operation == 1) write_artwork_database(parsed, stop.get_token());
            else if (operation == 2) artwork_catalog(parsed, stop.get_token());
            else make_artwork_database(catalog(), stop.get_token());
            throw std::runtime_error("Artwork cancellation ignored");
        } catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong artwork cancellation error"); }
    }
}
}
int main() {
    try { checks(); std::cout << "Validated ArtworkDB containers, metadata, Unicode, opaque preservation, parent bounds, budgets and cancellation\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
