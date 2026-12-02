// SPDX-License-Identifier: MIT
// Image adapter for the photo path: decodes one still picture with Qt and
// prepares the RGB888 canvas each device photo format needs. Reference:
// sync/photos.py (_load_photo, _fit_dimensions, _fit_photo_to_format).
// The resampling itself uses Qt's smooth scaler, because the reference's PIL
// LANCZOS output is not reproducible byte for byte — the same stance as
// cover_art.cpp. Geometry, records and tiles stay exactly the reference's.
#pragma once
#include "deintunes/ipod/photo_thumbs.hpp"
#include <QImage>
#include <QPixmap>
#include <QString>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace deintunes::desktop::qt {

// Decodes `file` into RGB888; an unreadable or unsupported picture is null.
QImage load_photo_image(const QString& file);

// Fits the picture into the format's canvas: crop-to-fill for the thumbnail
// roles, otherwise centred letterboxing at the geometry's fitted size, padded
// with black like the reference's canvas.
std::vector<std::uint8_t> photo_canvas(const QImage& source,
                                       const ipod::PhotoThumbGeometry& geometry);

// Tile the photo browser shows first: a photo_thumb/photo_list tile when the
// record has one, otherwise its first format (photos.py:815-836).
std::uint32_t photo_tile_format(const ipod::PhotoEntry& photo);

// Decodes the stored tile of one photo and crops the MHNI padding; a missing
// shard, an unknown format or a short frame stays an empty pixmap.
QPixmap photo_tile(const std::filesystem::path& device_root, const ipod::PhotoEntry& photo,
                   std::uint32_t format_id);
QPixmap largest_photo_tile(const std::filesystem::path& device_root, const ipod::PhotoEntry& photo);

// Picture the export writes: the full-resolution file when the record names one,
// otherwise the largest stored tile (photoBrowser.py:_device_full_res_path).
QImage photo_export_image(const std::filesystem::path& device_root, const ipod::PhotoEntry& photo);

// ── import (photos.py:1529-1546, :2341-2372, :2373-2416) ───────────────────
struct PhotoImportOutcome {
    bool ok = false;
    ipod::PhotoRecord record;
    std::uintmax_t full_res_bytes = 0;
    std::size_t tiles = 0;
    // Reason of a failure; empty on success.
    std::string error;
};

// The MHNI record stores a thumbnail's offset and size as 32-bit values, so a
// shard file must stay addressable. The reference refuses a mutation whose final
// shard size the target filesystem cannot represent
// (photos.py:2118-2177 _preflight_photo_ithmb_sizes); the port refuses the one
// limit its own record format has, before anything is written.
bool photo_shard_fits(std::uintmax_t existing_bytes, std::uintmax_t frame_bytes);

// Writes one picture into <device_root>/Photos: the full-resolution JPEG
// (quality 92, atomic replace) and one thumbnail frame per photo format the
// database lists (dataset 3). Shards keep the tiles of earlier photos; the
// frame goes into the shard the database already names for that format, and
// only a format without any shard gets "F<id>_1.ithmb". The returned record is
// not yet part of the database — the caller adds and commits it, so a failed
// import leaves the Photo Database untouched. An image the device has no format
// for is refused instead of guessing a format.
PhotoImportOutcome import_photo_to_device(const std::filesystem::path& device_root,
                                          const QString& source_file,
                                          const ipod::PhotoDatabaseModel& model,
                                          std::uint32_t image_id,
                                          const QString& display_name);

} // namespace deintunes::desktop::qt
