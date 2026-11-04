// SPDX-License-Identifier: MIT
// Format reference: iOpenPod artworkdb_shared/artworkdb_writer, native/LICENSE-iOpenPod.
#include "deintunes/ipod/artwork_database.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "binary.hpp"
#include "text.hpp"
#include <algorithm>
#include <bit>
#include <set>

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr std::size_t max_bytes = 512ULL * 1024 * 1024, max_nodes = 100000, max_depth = 16, max_text = 65536;
using Vector = std::vector<std::uint8_t>;
void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Artwork operation cancelled");
}
[[noreturn]] void invalid(std::string_view message) {
    throw DatabaseError(DatabaseErrorCode::invalid_header, 0, std::string(message));
}
void put(Vector& bytes, std::size_t at, std::uint64_t value, std::size_t length = 4) {
    require_range(bytes, at, length, bytes.size());
    for (std::size_t i = 0; i < length; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
void append(Vector& result, Bytes bytes) {
    if (bytes.size() > max_bytes - result.size())
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork byte budget exceeded");
    result.insert(result.end(), bytes.begin(), bytes.end());
}
struct Shape { std::size_t minimum = 12; std::optional<std::size_t> count; bool list = false; std::string child; };
Shape shape(Bytes header) {
    const auto tag = magic_at(header, 0);
    if (tag == "mhfd") return {32, 20, false, "mhsd"};
    if (tag == "mhsd") {
        require_range(header, 0, 14, header.size());
        const auto type = read_le<std::uint16_t>(header, 12);
        return {14, {}, false, type == 1 ? "mhli" : type == 2 ? "mhla" : type == 3 ? "mhlf" : ""};
    }
    if (tag == "mhli") return {12, 8, true, "mhii"};
    if (tag == "mhlf") return {12, 8, true, "mhif"};
    if (tag == "mhla") return {12, {}, true, ""}; // photo MHBA records remain opaque
    if (tag == "mhii") return {52, 12, false, "mhod"};
    if (tag == "mhni") return {44, 12, false, "mhod"};
    if (tag == "mhif") return {24, {}, false, ""};
    if (tag == "mhod") {
        require_range(header, 0, 14, header.size());
        const auto type = read_le<std::uint16_t>(header, 12);
        return {24, {}, false, (type == 2 || type == 5 || type == 6) ? "mhni" : ""};
    }
    return {};
}
bool list_tag(std::string_view tag) { return tag == "mhli" || tag == "mhlf" || tag == "mhla"; }
struct Budget {
    std::size_t nodes = 0, bytes = 0;
    std::stop_token stop;
    void visit(std::size_t depth) {
        check(stop);
        if (depth > max_depth || ++nodes > max_nodes)
            throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork node budget exceeded");
    }
    void own(std::size_t size) {
        if (size > max_bytes - bytes) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork byte budget exceeded");
        bytes += size;
    }
};
ArtworkChunk parse(Bytes bytes, std::size_t at, std::size_t end, std::size_t depth, Budget& budget, std::size_t& consumed) {
    budget.visit(depth);
    require_range(bytes, at, 12, end);
    const auto tag = magic_at(bytes, at);
    const auto record = chunk_at(bytes, at, end, list_tag(tag));
    const auto record_end = list_tag(tag) ? end : at + record.total_length;
    ArtworkChunk result;
    result.header.assign(bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.begin() + static_cast<std::ptrdiff_t>(at + record.header_length));
    const auto layout = shape(result.header);
    if (record.header_length < layout.minimum) invalid("Artwork header shorter than its fields");
    auto cursor = at + record.header_length;
    const auto count = layout.count ? read_le<std::uint32_t>(result.header, *layout.count) : layout.child.empty() ? 0U : 1U;
    if (count > max_nodes - budget.nodes || count > (record_end - cursor) / 12)
        throw DatabaseError(DatabaseErrorCode::invalid_count, at, "Impossible artwork child count");
    result.children.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        require_range(bytes, cursor, 12, record_end);
        if (magic_at(bytes, cursor) != layout.child) invalid("Unexpected artwork child record");
        std::size_t size = 0;
        result.children.push_back(parse(bytes, cursor, record_end, depth + 1, budget, size));
        cursor += size;
    }
    result.payload.assign(bytes.begin() + static_cast<std::ptrdiff_t>(cursor), bytes.begin() + static_cast<std::ptrdiff_t>(record_end));
    if (tag == "mhod") (void)artwork_string(result);
    consumed = record_end - at;
    return result;
}
Vector encode(const ArtworkChunk& chunk, std::size_t depth, Budget& budget) {
    budget.visit(depth);
    require_range(chunk.header, 0, 12, chunk.header.size());
    const auto layout = shape(chunk.header);
    if (chunk.header.size() < layout.minimum || chunk.header.size() > max_bytes) invalid("Invalid artwork header");
    if (layout.child.empty() && !chunk.children.empty()) invalid("Opaque artwork chunk cannot contain editable children");
    if (!layout.count && !layout.child.empty() && chunk.children.size() != 1) invalid("Artwork wrapper needs exactly one child");
    if (chunk.children.size() > max_nodes - budget.nodes)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork child budget exceeded");
    budget.own(chunk.header.size()); budget.own(chunk.payload.size());
    auto result = chunk.header;
    put(result, 4, result.size());
    if (layout.count) put(result, *layout.count, chunk.children.size());
    for (const auto& child : chunk.children) {
        if (magic_at(child.header, 0) != layout.child) invalid("Unexpected artwork child record");
        append(result, encode(child, depth + 1, budget));
    }
    append(result, chunk.payload);
    if (!layout.list) put(result, 8, result.size());
    if (magic_at(chunk.header, 0) == "mhod") (void)artwork_string(chunk);
    return result;
}
void validate(const ArtworkChunk& chunk, std::size_t depth, Budget& budget) {
    budget.visit(depth);
    require_range(chunk.header, 0, 12, chunk.header.size());
    const auto layout = shape(chunk.header);
    if (chunk.header.size() < layout.minimum) invalid("Artwork header shorter than its fields");
    budget.own(chunk.header.size()); budget.own(chunk.payload.size());
    if (layout.child.empty() && !chunk.children.empty()) invalid("Opaque artwork chunk cannot contain editable children");
    if (!layout.count && !layout.child.empty() && chunk.children.size() != 1) invalid("Artwork wrapper needs exactly one child");
    if (chunk.children.size() > max_nodes - budget.nodes)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork child budget exceeded");
    if (magic_at(chunk.header, 0) == "mhod") (void)artwork_string(chunk);
    for (const auto& child : chunk.children) {
        if (magic_at(child.header, 0) != layout.child) invalid("Unexpected artwork child record");
        validate(child, depth + 1, budget);
    }
}
ArtworkChunk fresh(std::string_view tag, std::size_t length) {
    ArtworkChunk result; result.header.resize(length);
    std::copy(tag.begin(), tag.end(), result.header.begin());
    put(result.header, 4, length); if (!list_tag(tag)) put(result.header, 8, length);
    return result;
}
std::string normalized_filename(std::string_view value) {
    auto name = trim_unicode_whitespace(value);
    std::replace(name.begin(), name.end(), '\\', '/');
    if (const auto pos = name.find_last_of(':'); pos != std::string::npos) name.erase(0, pos + 1);
    if (const auto pos = name.find_last_of('/'); pos != std::string::npos) name.erase(0, pos + 1);
    if (name.empty()) invalid("New artwork reference needs a nonempty filename");
    // A basename is metadata, never an authorization to access a filesystem path.
    return name;
}
} // namespace

ArtworkDatabase read_artwork_database(std::span<const std::uint8_t> bytes, std::stop_token stop) {
    check(stop);
    if (bytes.size() > max_bytes) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork database byte budget exceeded");
    if (magic_at(bytes, 0) != "mhfd") invalid("Artwork database needs an MHFD root");
    Budget budget{0, 0, stop}; std::size_t consumed = 0;
    ArtworkDatabase result{parse(bytes, 0, bytes.size(), 0, budget, consumed), {}};
    result.trailing_bytes.assign(bytes.begin() + static_cast<std::ptrdiff_t>(consumed), bytes.end());
    return result;
}
Vector write_artwork_database(const ArtworkDatabase& database, std::stop_token stop) {
    if (magic_at(database.root.header, 0) != "mhfd") invalid("Artwork database needs an MHFD root");
    Budget budget{0, 0, stop};
    auto result = encode(database.root, 0, budget);
    append(result, database.trailing_bytes);
    return result;
}
std::optional<std::string> artwork_string(const ArtworkChunk& chunk) {
    if (magic_at(chunk.header, 0) != "mhod") return {};
    require_range(chunk.header, 0, 24, chunk.header.size());
    const auto type = read_le<std::uint16_t>(chunk.header, 12);
    if (type != 1 && type != 3) return {};
    require_range(chunk.payload, 0, 12, chunk.payload.size());
    const auto size = read_le<std::uint32_t>(chunk.payload, 0);
    require_range(chunk.payload, 12, size, chunk.payload.size());
    const auto encoding = chunk.payload[4];
    if (encoding != 1 && encoding != 2) return {};
    if (size > max_text * 2) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork string budget exceeded");
    auto result = decode_text(Bytes(chunk.payload).subspan(12, size), encoding == 1);
    while (!result.empty() && result.back() == '\0') result.pop_back();
    return result;
}
ArtworkChunk make_artwork_string(std::uint16_t type, std::string_view text) {
    if (type != 1 && type != 3) invalid("Only artwork string types 1 and 3 can be created");
    if (text.size() > max_text) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork string budget exceeded");
    Vector raw;
    if (type == 3) {
        raw = encode_utf16be(text);
        for (std::size_t i = 0; i < raw.size(); i += 2) std::swap(raw[i], raw[i + 1]);
    } else {
        const auto normalized = decode_text(Bytes{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}, true);
        raw.assign(normalized.begin(), normalized.end());
    }
    if (raw.size() > max_text * 2) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Encoded artwork string budget exceeded");
    auto result = fresh("mhod", 24); put(result.header, 12, type, 2);
    result.payload.resize(12); put(result.payload, 0, raw.size()); result.payload[4] = type == 3 ? 2 : 1;
    append(result.payload, raw); result.payload.resize(12 + (raw.size() + 3) / 4 * 4);
    put(result.header, 8, result.header.size() + result.payload.size());
    return result;
}
ArtworkCatalog artwork_catalog(const ArtworkDatabase& database, std::stop_token stop) {
    // Validate caller edits too, before exposing any partial catalog.
    if (magic_at(database.root.header, 0) != "mhfd") invalid("Artwork database needs an MHFD root");
    Budget budget{0, 0, stop}; validate(database.root, 0, budget); budget.own(database.trailing_bytes.size());
    ArtworkCatalog result; result.next_image_id = read_le<std::uint32_t>(database.root.header, 28);
    std::set<std::uint32_t> ids;
    bool images_seen = false, files_seen = false;
    for (const auto& dataset : database.root.children) {
        check(stop);
        const auto type = read_le<std::uint16_t>(dataset.header, 12);
        if (type == 1) {
            if (images_seen) invalid("Ambiguous duplicate artwork image dataset");
            images_seen = true;
            for (const auto& item : dataset.children.at(0).children) {
                check(stop);
                ArtworkImage image;
                image.image_id = read_le<std::uint32_t>(item.header, 16);
                image.track_persistent_id = read_le<std::uint64_t>(item.header, 20);
                image.source_size = read_le<std::uint32_t>(item.header, 48);
                if (!ids.insert(image.image_id).second) invalid("Duplicate artwork image ID");
                for (const auto& object : item.children) {
                    check(stop);
                    const auto kind = read_le<std::uint16_t>(object.header, 12);
                    if (kind != 2 && kind != 5 && kind != 6) continue;
                    const auto& name = object.children.at(0);
                    ArtworkThumbnail thumbnail;
                    thumbnail.container_type = kind;
                    thumbnail.format_id = read_le<std::uint32_t>(name.header, 16);
                    thumbnail.offset = read_le<std::uint32_t>(name.header, 20);
                    thumbnail.size = read_le<std::uint32_t>(name.header, 24);
                    thumbnail.vertical_padding = std::bit_cast<std::int16_t>(read_le<std::uint16_t>(name.header, 28));
                    thumbnail.horizontal_padding = std::bit_cast<std::int16_t>(read_le<std::uint16_t>(name.header, 30));
                    thumbnail.height = read_le<std::uint16_t>(name.header, 32);
                    thumbnail.width = read_le<std::uint16_t>(name.header, 34);
                    thumbnail.unknown_36 = read_le<std::uint32_t>(name.header, 36);
                    thumbnail.size_2 = read_le<std::uint32_t>(name.header, 40);
                    bool filename_seen = false;
                    for (const auto& filename : name.children) {
                        check(stop);
                        if (read_le<std::uint16_t>(filename.header, 12) != 3) continue;
                        if (filename_seen) invalid("Ambiguous duplicate artwork filename");
                        filename_seen = true; thumbnail.filename = artwork_string(filename);
                    }
                    image.thumbnails.push_back(std::move(thumbnail));
                }
                result.images.push_back(std::move(image));
            }
        } else if (type == 3) {
            if (files_seen) invalid("Ambiguous duplicate artwork format dataset");
            files_seen = true;
            for (const auto& item : dataset.children.at(0).children)
                result.file_formats.push_back({read_le<std::uint32_t>(item.header, 16), read_le<std::uint32_t>(item.header, 20)});
        }
    }
    return result;
}
ArtworkDatabase make_artwork_database(const ArtworkCatalog& catalog, std::stop_token stop,
                                      std::span<const std::uint8_t> reference_root_header) {
    if (catalog.images.size() > max_nodes || catalog.file_formats.size() > max_nodes)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork catalog budget exceeded");
    ArtworkDatabase result{fresh("mhfd", 132), {}};
    put(result.root.header, 16, 2); put(result.root.header, 28, catalog.next_image_id); put(result.root.header, 48, 2);
    // Unknown root spans survive a replacement; 48..52 is always rewritten.
    if (reference_root_header.size() >= 48)
        std::copy_n(reference_root_header.begin() + 32, 16, result.root.header.begin() + 32);
    if (reference_root_header.size() >= 68)
        std::copy_n(reference_root_header.begin() + 60, 8, result.root.header.begin() + 60);
    ArtworkChunk images = fresh("mhli", 92), albums = fresh("mhla", 92), files = fresh("mhlf", 92);
    std::set<std::uint32_t> ids;
    Budget budget{7, 132 + 3 * 96 + 3 * 92, stop};
    for (const auto& image : catalog.images) {
        budget.visit(0); budget.own(152);
        if (!ids.insert(image.image_id).second) invalid("Duplicate artwork image ID");
        auto item = fresh("mhii", 152);
        put(item.header, 16, image.image_id); put(item.header, 20, image.track_persistent_id, 8); put(item.header, 48, image.source_size);
        for (const auto& thumbnail : image.thumbnails) {
            budget.visit(1); budget.visit(2); budget.visit(3);
            if (thumbnail.container_type != 2 && thumbnail.container_type != 5 && thumbnail.container_type != 6)
                invalid("Unsupported artwork image container type");
            if (!thumbnail.filename) invalid("New artwork reference needs an explicit filename");
            if (thumbnail.filename->size() > max_text) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork filename budget exceeded");
            auto object = fresh("mhod", 24); put(object.header, 12, thumbnail.container_type, 2);
            auto name = fresh("mhni", 76); put(name.header, 16, thumbnail.format_id); put(name.header, 20, thumbnail.offset);
            put(name.header, 24, thumbnail.size); put(name.header, 28, static_cast<std::uint16_t>(thumbnail.vertical_padding), 2);
            put(name.header, 30, static_cast<std::uint16_t>(thumbnail.horizontal_padding), 2);
            put(name.header, 32, thumbnail.height, 2); put(name.header, 34, thumbnail.width, 2);
            put(name.header, 36, thumbnail.unknown_36); put(name.header, 40, thumbnail.size_2);
            auto filename = make_artwork_string(3, ":" + normalized_filename(*thumbnail.filename));
            budget.own(24 + 76 + filename.header.size() + filename.payload.size());
            name.children.push_back(std::move(filename)); object.children.push_back(std::move(name)); item.children.push_back(std::move(object));
        }
        images.children.push_back(std::move(item));
    }
    for (const auto& format : catalog.file_formats) {
        budget.visit(0); budget.own(124);
        auto item = fresh("mhif", 124); put(item.header, 16, format.format_id); put(item.header, 20, format.image_size);
        files.children.push_back(std::move(item));
    }
    for (auto* list : {&images, &albums, &files}) {
        auto dataset = fresh("mhsd", 96); put(dataset.header, 12, result.root.children.size() + 1, 2);
        dataset.children.push_back(std::move(*list)); result.root.children.push_back(std::move(dataset));
    }
    // Canonical sizes/counts are filled by serialization, then read back so this
    // document is immediately usable without stale structural header fields.
    return read_artwork_database(write_artwork_database(result, stop), stop);
}
} // namespace deintunes::ipod
