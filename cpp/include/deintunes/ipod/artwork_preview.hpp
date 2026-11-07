// SPDX-License-Identifier: MIT
// Read-only cover-art preview for the desktop UI. Resolves one ArtworkDB image
// to decoded RGB pixels; nothing is written, resized or re-encoded.
#pragma once
#include "artwork_database.hpp"
#include <filesystem>
#include <optional>

namespace deintunes::ipod {

struct ArtworkPreview {
    std::uint32_t width = 0, height = 0, format_id = 0;
    std::vector<std::uint8_t> rgb; // tightly packed RGB888, width * height * 3
};

// Reads iPod_Control/Artwork/ArtworkDB and the first thumbnail of `image_id`
// whose pixel format has a native codec. Returns nullopt when the database, the
// image, the shard or the codec is unavailable; unknown formats are never
// guessed and no placeholder image is invented.
std::optional<ArtworkPreview> read_artwork_preview(const std::filesystem::path& ipod_root,
    std::uint32_t image_id, std::uintmax_t max_bytes = 64ULL * 1024 * 1024,
    std::stop_token stop = {});

// The parsed ArtworkDB of one device: one read and one parse. A list that shows a
// thumbnail per row keeps this instead of re-reading the database for every image.
std::optional<ArtworkCatalog> read_artwork_catalog(const std::filesystem::path& ipod_root,
    std::uintmax_t max_bytes = 64ULL * 1024 * 1024, std::stop_token stop = {});

// The same preview for a catalog that was already parsed. Only the .ithmb shard of
// `image_id` is read here.
std::optional<ArtworkPreview> read_artwork_preview(const std::filesystem::path& ipod_root,
    const ArtworkCatalog& catalog, std::uint32_t image_id,
    std::uintmax_t max_bytes = 64ULL * 1024 * 1024, std::stop_token stop = {});

} // namespace deintunes::ipod
