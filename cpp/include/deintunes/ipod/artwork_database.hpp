// SPDX-License-Identifier: MIT
#pragma once
#include "database.hpp"
#include <stop_token>
#include <string_view>

namespace deintunes::ipod {
// Owning, editable ArtworkDB snapshot. This MHII is an image, not the
// identically named iTunesDB artist record. Header extensions and trailers
// survive round trips; photo album lists and unknown datasets stay opaque.
struct ArtworkChunk {
    std::vector<std::uint8_t> header;
    std::vector<ArtworkChunk> children;
    std::vector<std::uint8_t> payload;
};
struct ArtworkDatabase {
    ArtworkChunk root;
    std::vector<std::uint8_t> trailing_bytes;
};
ArtworkDatabase read_artwork_database(std::span<const std::uint8_t> bytes, std::stop_token stop = {});
std::vector<std::uint8_t> write_artwork_database(const ArtworkDatabase& database, std::stop_token stop = {});

// Absent for unknown encodings; malformed known strings fail, never truncate.
std::optional<std::string> artwork_string(const ArtworkChunk& chunk);
ArtworkChunk make_artwork_string(std::uint16_t type, std::string_view text);

struct ArtworkThumbnail {
    std::uint16_t container_type = 2;
    std::uint32_t format_id = 0, offset = 0, size = 0, size_2 = 0, unknown_36 = 0;
    std::int16_t vertical_padding = 0, horizontal_padding = 0;
    std::uint16_t height = 0, width = 0;
    std::optional<std::string> filename;
};
struct ArtworkImage {
    std::uint32_t image_id = 0, source_size = 0;
    std::uint64_t track_persistent_id = 0;
    std::vector<ArtworkThumbnail> thumbnails;
};
struct ArtworkFileFormat { std::uint32_t format_id = 0, image_size = 0; };
struct ArtworkCatalog {
    std::uint32_t next_image_id = 0;
    std::vector<ArtworkImage> images;
    std::vector<ArtworkFileFormat> file_formats;
};
ArtworkCatalog artwork_catalog(const ArtworkDatabase& database, std::stop_token stop = {});

// Builds metadata for already encoded thumbnail payloads. No device/file I/O,
// image decoding, format guessing, offset allocation or missing-file fallback.
// The caller supplies real .ithmb locations and validates them before commit.
// This creates a NEW database. Edit the owning snapshot to preserve existing
// photo records, unknown metadata and extensions; a catalog is not a backup.
//
// `reference_root_header` adopts the unknown root header spans [32,48) and
// [60,68) from an existing ArtworkDB, exactly like the retained writer. A
// header shorter than 48 bytes is ignored entirely; structural fields are
// always recomputed.
ArtworkDatabase make_artwork_database(const ArtworkCatalog& catalog, std::stop_token stop = {},
                                      std::span<const std::uint8_t> reference_root_header = {});
} // namespace deintunes::ipod
