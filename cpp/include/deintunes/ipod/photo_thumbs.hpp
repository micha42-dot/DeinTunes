// SPDX-License-Identifier: MIT
// Geometry and tile encoding for photo thumbnails: the padding rules of
// sync/photos.py (_fit_dimensions, _fit_photo_to_format, _encode_photo_for_formats)
// on top of the generated ithmb format table. Resizing the source picture and
// decoding JPEG/PNG belong to the image loader; this module works on an RGB888
// canvas that is already at the format's size.
#pragma once
#include "deintunes/ipod/photo_database.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace deintunes::ipod {

// What one photo format needs for a source of a given size.
struct PhotoThumbGeometry {
    // Raster the codec encodes (always the format's full size).
    std::uint32_t canvas_width = 0, canvas_height = 0;
    // Active region inside that raster.
    std::uint32_t fitted_width = 0, fitted_height = 0;
    // What the MHNI stores: visible region plus one pad on each side.
    std::uint16_t mhni_width = 0, mhni_height = 0;
    // Per-side margins of the fitted picture.
    std::int16_t hpad = 0, vpad = 0;
    // True for the thumbnail roles when the caller asked for crop-to-fill
    // (iTunes style) instead of letterboxing.
    bool crop_to_fill = false;
};

// Aspect fit of photos.py:1486-1501 including its rounding.
void photo_fit_dimensions(std::uint32_t source_width, std::uint32_t source_height,
                          std::uint32_t target_width, std::uint32_t target_height,
                          std::uint32_t& fitted_width, std::uint32_t& fitted_height);

// Photos.py:1547-1607. `thumbnail_role` marks the photo_thumb/photo_list roles,
// which crop to fill unless `fit_thumbnails` asks for letterboxing.
PhotoThumbGeometry photo_thumb_geometry(std::uint32_t source_width, std::uint32_t source_height,
                                        std::uint32_t target_width, std::uint32_t target_height,
                                        bool thumbnail_role, bool fit_thumbnails);

// Encodes a prepared RGB888 canvas into the format's ithmb frame. An unknown
// format, an unsupported codec or an input that is not exactly
// canvas_width * canvas_height * 3 bytes yields an empty vector.
std::vector<std::uint8_t> encode_photo_thumb(std::uint32_t format_id,
                                             std::span<const std::uint8_t> rgb,
                                             const PhotoThumbGeometry& geometry);

// ── writing (photos.py:2373-2416) ─────────────────────────────────────────
// One planned tile: the format, its geometry and the encoded frame.
struct PhotoThumbFrame {
    std::uint32_t format_id = 0;
    std::string filename; // "F<id>_1.ithmb" when empty
    PhotoThumbGeometry geometry;
    std::vector<std::uint8_t> frame;
};

// Plans the tiles of one photo of the given source size. The callback returns
// the prepared RGB888 canvas for a format (scaling and decoding belong to the
// image loader); an empty canvas means "skip this format".
std::vector<PhotoThumbFrame> plan_photo_thumbs(
    std::uint32_t source_width, std::uint32_t source_height,
    const std::vector<std::uint32_t>& format_ids,
    const std::function<std::vector<std::uint8_t>(std::uint32_t format_id,
                                                  const PhotoThumbGeometry& geometry)>& canvas_for);

// Appends the planned tiles to <thumbs_dir>/<filename> and returns the records
// build_photo_database expects. The offset continues the file, so a shard keeps
// the tiles of earlier photos; the file is replaced atomically.
struct PhotoThumbWrite {
    std::vector<PhotoThumbRecord> records;
    std::uintmax_t bytes_written = 0;
};
PhotoThumbWrite write_photo_thumbs(const std::filesystem::path& thumbs_dir,
                                   const std::vector<PhotoThumbFrame>& frames);

} // namespace deintunes::ipod
