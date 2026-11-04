// SPDX-License-Identifier: MIT
// Cover-art authoring draft. Reference: retained iOpenPod artwork_writer.
#include "deintunes/ipod/artwork_authoring.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <fstream>
#include <map>
#include <set>

namespace deintunes::ipod {
namespace {
void check(std::stop_token stop) {
    if (stop.stop_requested())
        throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Cover art authoring cancelled");
}
std::vector<std::uint8_t> read_limited(const std::filesystem::path& file, std::uintmax_t limit) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) return {};
    const auto end = input.tellg();
    if (end <= 0 || static_cast<std::uintmax_t>(end) > limit) return {};
    input.seekg(0);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
    if (!bytes.empty() &&
        !input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        return {};
    return bytes;
}
std::uint32_t next_image_id_of(const ArtworkCatalog& catalog) {
    std::set<std::uint32_t> used;
    for (const auto& image : catalog.images) used.insert(image.image_id);
    std::uint32_t next = catalog.next_image_id == 0 ? 1 : catalog.next_image_id;
    while (used.contains(next)) ++next;
    return next;
}
// Stored names may carry an "iPod_Control:Artwork:" prefix; only a bare
// basename is ever reused.
std::string shard_basename(std::string_view stored) {
    std::string name(stored);
    if (const auto colon = name.find_last_of(':'); colon != std::string::npos) name.erase(0, colon + 1);
    if (const auto slash = name.find_last_of('/'); slash != std::string::npos) name.erase(0, slash + 1);
    if (name.empty() || name == "." || name == "..") return {};
    for (const char ch : name) {
        const auto byte = static_cast<unsigned char>(ch);
        if (byte < 0x20 || byte > 0x7e || ch == '\\' || ch == ':') return {};
    }
    return name;
}
} // namespace

std::uint32_t next_artwork_image_id(const DeviceInfo& device, std::uintmax_t max_bytes,
                                    std::stop_token stop) {
    check(stop);
    const auto bytes = read_limited(device.ipod_control / "Artwork" / "ArtworkDB", max_bytes);
    if (bytes.empty()) return 1;
    return next_image_id_of(artwork_catalog(read_artwork_database(bytes, stop), stop));
}

CoverArtDraft prepare_cover_art(const DeviceInfo& device, std::uint64_t track_persistent_id,
                                std::span<const CoverArtTarget> targets, std::uintmax_t max_bytes,
                                std::stop_token stop) {
    check(stop);
    if (targets.empty()) throw std::invalid_argument("Cover art needs at least one target format");
    if (targets.size() > 32) throw std::invalid_argument("Too many cover-art target formats");
    const auto directory = device.ipod_control / "Artwork";

    ArtworkCatalog catalog;
    std::vector<std::uint8_t> root_header;
    if (const auto existing_bytes = read_limited(directory / "ArtworkDB", max_bytes); !existing_bytes.empty()) {
        const auto parsed = read_artwork_database(existing_bytes, stop);
        root_header = parsed.root.header;
        catalog = artwork_catalog(parsed, stop);
    }
    check(stop);

    const std::uint32_t next_id = next_image_id_of(catalog);

    std::vector<ArtworkShardPayload> additions;
    additions.reserve(targets.size());
    std::set<std::uint32_t> formats;
    for (const auto& target : targets) {
        check(stop);
        const auto format = ithmb_format(target.format_id);
        if (!format)
            throw std::invalid_argument("Unknown artwork format " + std::to_string(target.format_id));
        if (!ithmb_pixel_codec_supported(format->pixel_format))
            throw std::invalid_argument("Artwork format has no native codec: " +
                                        std::to_string(target.format_id));
        if (!formats.insert(target.format_id).second)
            throw std::invalid_argument("Duplicate artwork target format: " +
                                        std::to_string(target.format_id));
        const auto layout = ithmb_raster_layout(*format);
        if (target.rgb.size() != static_cast<std::size_t>(layout.width) * layout.height * 3)
            throw std::invalid_argument("Artwork frame does not match format " +
                                        std::to_string(target.format_id));
        additions.push_back({target.format_id, encode_ithmb_pixels(target.rgb, layout, stop)});
    }

    // Existing references keep their shard and offset: they are never rewritten.
    std::vector<ArtworkExistingThumbnail> existing;
    std::map<std::uint32_t, std::set<std::string>> protected_names;
    for (const auto& image : catalog.images) {
        for (const auto& thumbnail : image.thumbnails) {
            if (!thumbnail.filename) continue;
            const auto name = shard_basename(*thumbnail.filename);
            if (name.empty()) continue;
            existing.push_back({thumbnail.format_id, name, thumbnail.size});
            protected_names[thumbnail.format_id].insert(name);
        }
    }

    const auto plan = plan_artwork_shards(existing, {}, additions);
    auto output = write_artwork_shards(plan, additions, protected_names, artwork_ithmb_max_file_bytes, stop);

    ArtworkImage image;
    image.image_id = next_id;
    image.track_persistent_id = track_persistent_id;
    image.source_size = 0;
    CoverArtDraft draft;
    draft.image_id = next_id;
    draft.frames = output.frames;
    std::set<std::uint32_t> known;
    for (const auto& entry : catalog.file_formats) known.insert(entry.format_id);
    for (std::size_t i = 0; i < additions.size(); ++i) {
        const auto format = ithmb_format(additions[i].format_id);
        const auto layout = ithmb_raster_layout(*format);
        const auto& frame = output.frames[i];
        ArtworkThumbnail thumbnail;
        thumbnail.format_id = additions[i].format_id;
        thumbnail.offset = frame.offset;
        thumbnail.size = thumbnail.size_2 = frame.size;
        thumbnail.width = static_cast<std::uint16_t>(layout.width);
        thumbnail.height = static_cast<std::uint16_t>(layout.height);
        thumbnail.filename = ":" + frame.filename;
        image.thumbnails.push_back(thumbnail);
        draft.format_ids.push_back(additions[i].format_id);
        if (known.insert(additions[i].format_id).second)
            catalog.file_formats.push_back({additions[i].format_id, frame.size});
    }
    catalog.images.push_back(std::move(image));
    catalog.next_image_id = next_id + 1;

    // Shards first, ArtworkDB last: the database may reference every shard.
    for (const auto& [name, bytes] : output.files) draft.files.push_back({name, bytes});
    draft.files.push_back(
        {"ArtworkDB", write_artwork_database(make_artwork_database(catalog, stop, root_header), stop)});
    return draft;
}

} // namespace deintunes::ipod
