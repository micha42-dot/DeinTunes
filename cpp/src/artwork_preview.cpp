// SPDX-License-Identifier: MIT
// Read-only cover-art preview. Reference: retained iOpenPod artwork readers.
#include "deintunes/ipod/artwork_preview.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <fstream>

namespace deintunes::ipod {
namespace {
void check(std::stop_token stop) {
    if (stop.stop_requested())
        throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Artwork preview cancelled");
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
// Stored names may carry an "iPod_Control:Artwork:" prefix; only a bare
// basename is ever joined with the artwork directory.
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
std::optional<IthmbFormat> format_for(std::uint32_t format_id) {
    if (auto global = ithmb_format(format_id, IthmbFormatProfile::global)) return global;
    return ithmb_format(format_id, IthmbFormatProfile::nano_7g_cover);
}
std::filesystem::path artwork_directory(const std::filesystem::path& ipod_root) {
    return ipod_root / "iPod_Control" / "Artwork";
}
std::optional<ArtworkCatalog> catalog_of(const std::filesystem::path& directory,
    std::uintmax_t max_bytes, std::stop_token stop);
std::optional<ArtworkPreview> preview_of(const std::filesystem::path& directory,
    const ArtworkCatalog& catalog, std::uint32_t image_id, std::uintmax_t max_bytes,
    std::stop_token stop);
} // namespace

std::optional<ArtworkCatalog> read_artwork_catalog(const std::filesystem::path& ipod_root,
    std::uintmax_t max_bytes, std::stop_token stop) {
    check(stop);
    try {
        return catalog_of(artwork_directory(ipod_root), max_bytes, stop);
    } catch (const DatabaseError& error) {
        if (error.code() == DatabaseErrorCode::cancelled) throw;
        return std::nullopt;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<ArtworkPreview> read_artwork_preview(const std::filesystem::path& ipod_root,
    const ArtworkCatalog& catalog, std::uint32_t image_id, std::uintmax_t max_bytes,
    std::stop_token stop) {
    check(stop);
    try {
        return preview_of(artwork_directory(ipod_root), catalog, image_id, max_bytes, stop);
    } catch (const DatabaseError& error) {
        // Cancellation is a caller decision; a damaged shard is not.
        if (error.code() == DatabaseErrorCode::cancelled) throw;
        return std::nullopt;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<ArtworkPreview> read_artwork_preview(const std::filesystem::path& ipod_root,
    std::uint32_t image_id, std::uintmax_t max_bytes, std::stop_token stop) {
    const auto catalog = read_artwork_catalog(ipod_root, max_bytes, stop);
    if (!catalog) return std::nullopt;
    return read_artwork_preview(ipod_root, *catalog, image_id, max_bytes, stop);
}

namespace {
std::optional<ArtworkCatalog> catalog_of(const std::filesystem::path& directory,
    std::uintmax_t max_bytes, std::stop_token stop) {
    check(stop);
    const auto database_bytes = read_limited(directory / "ArtworkDB", max_bytes);
    if (database_bytes.empty()) return std::nullopt;
    return artwork_catalog(read_artwork_database(database_bytes, stop), stop);
}

std::optional<ArtworkPreview> preview_of(const std::filesystem::path& directory,
    const ArtworkCatalog& catalog, std::uint32_t image_id, std::uintmax_t max_bytes,
    std::stop_token stop) {
    check(stop);
    const ArtworkImage* image = nullptr;
    for (const auto& candidate : catalog.images) {
        if (candidate.image_id == image_id) {
            image = &candidate;
            break;
        }
    }
    if (!image) return std::nullopt;
    for (const auto& thumbnail : image->thumbnails) {
        check(stop);
        if (!thumbnail.filename) continue;
        const auto name = shard_basename(*thumbnail.filename);
        if (name.empty()) continue;
        const auto format = format_for(thumbnail.format_id);
        if (!format || !ithmb_pixel_codec_supported(format->pixel_format)) continue;
        const auto layout = ithmb_raster_layout(*format);
        if (thumbnail.size < ithmb_frame_size(layout)) continue;
        const auto shard = read_limited(directory / name, max_bytes);
        if (shard.empty()) continue;
        const auto frame = ithmb_frame_bytes(shard, thumbnail.offset, thumbnail.size);
        if (frame.empty()) continue;
        const auto rgb = decode_ithmb_pixels(frame, layout, stop);
        if (rgb.empty()) continue;
        return ArtworkPreview{layout.width, layout.height, format->format_id, rgb};
    }
    return std::nullopt;
}
} // namespace

} // namespace deintunes::ipod
