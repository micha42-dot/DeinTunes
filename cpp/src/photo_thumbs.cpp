// SPDX-License-Identifier: MIT
// Photo thumbnail geometry and tile encoding (reference: sync/photos.py).
#include "deintunes/ipod/photo_thumbs.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace deintunes::ipod {

void photo_fit_dimensions(std::uint32_t source_width, std::uint32_t source_height,
                          std::uint32_t target_width, std::uint32_t target_height,
                          std::uint32_t& fitted_width, std::uint32_t& fitted_height) {
    // photos.py:1486-1501 keeps the aspect ratio and rounds up.
    const auto target_w = std::max<std::uint32_t>(1, target_width);
    const auto target_h = std::max<std::uint32_t>(1, target_height);
    if (source_width == 0 || source_height == 0) {
        fitted_width = target_w;
        fitted_height = target_h;
        return;
    }
    const auto width_scale = static_cast<double>(target_w) / static_cast<double>(source_width);
    const auto height_scale = static_cast<double>(target_h) / static_cast<double>(source_height);
    std::uint32_t fit_w = target_w, fit_h = target_h;
    if (width_scale < height_scale) {
        fit_h = static_cast<std::uint32_t>(std::ceil(static_cast<double>(source_height) * width_scale));
    } else if (width_scale > height_scale) {
        fit_w = static_cast<std::uint32_t>(std::ceil(static_cast<double>(source_width) * height_scale));
    }
    fitted_width = std::max<std::uint32_t>(1, std::min(target_w, fit_w));
    fitted_height = std::max<std::uint32_t>(1, std::min(target_h, fit_h));
}

PhotoThumbGeometry photo_thumb_geometry(std::uint32_t source_width, std::uint32_t source_height,
                                        std::uint32_t target_width, std::uint32_t target_height,
                                        bool thumbnail_role, bool fit_thumbnails) {
    PhotoThumbGeometry geometry;
    const auto target_w = std::max<std::uint32_t>(1, target_width);
    const auto target_h = std::max<std::uint32_t>(1, target_height);
    geometry.canvas_width = target_w;
    geometry.canvas_height = target_h;
    // An unknown source size is stretched to the format without padding.
    if (source_width == 0 || source_height == 0) {
        geometry.fitted_width = target_w;
        geometry.fitted_height = target_h;
        geometry.mhni_width = static_cast<std::uint16_t>(target_w);
        geometry.mhni_height = static_cast<std::uint16_t>(target_h);
        return geometry;
    }
    // photos.py:1561-1570: thumbnail roles crop to fill unless the caller asks
    // for letterboxing. The canvas is the format size, the crop offsets stay
    // with the image loader.
    if (thumbnail_role && !fit_thumbnails) {
        geometry.crop_to_fill = true;
        geometry.fitted_width = target_w;
        geometry.fitted_height = target_h;
        geometry.mhni_width = static_cast<std::uint16_t>(target_w);
        geometry.mhni_height = static_cast<std::uint16_t>(target_h);
        return geometry;
    }
    std::uint32_t fitted_w = 0, fitted_h = 0;
    photo_fit_dimensions(source_width, source_height, target_w, target_h, fitted_w, fitted_h);
    // photos.py:1576-1579: the raster overhang has to split evenly.
    if (fitted_w < target_w && ((target_w - fitted_w) % 2) != 0)
        fitted_w = std::max<std::uint32_t>(1, fitted_w - 1);
    if (fitted_h < target_h && ((target_h - fitted_h) % 2) != 0)
        fitted_h = std::max<std::uint32_t>(1, fitted_h - 1);
    geometry.fitted_width = fitted_w;
    geometry.fitted_height = fitted_h;
    if (fitted_w == target_w && fitted_h == target_h) {
        geometry.mhni_width = static_cast<std::uint16_t>(target_w);
        geometry.mhni_height = static_cast<std::uint16_t>(target_h);
        return geometry;
    }
    // photos.py:1592-1607: the raster keeps the full size, MHNI exposes the
    // visible region plus one margin on each side.
    const auto hpad = std::max<std::uint32_t>(0, (target_w - fitted_w) / 2);
    const auto vpad = std::max<std::uint32_t>(0, (target_h - fitted_h) / 2);
    geometry.hpad = static_cast<std::int16_t>(hpad);
    geometry.vpad = static_cast<std::int16_t>(vpad);
    const auto visible_w = std::max<std::uint32_t>(1, target_w - 2 * hpad);
    const auto visible_h = std::max<std::uint32_t>(1, target_h - 2 * vpad);
    geometry.mhni_width = static_cast<std::uint16_t>(visible_w + hpad);
    geometry.mhni_height = static_cast<std::uint16_t>(visible_h + vpad);
    return geometry;
}

std::vector<std::uint8_t> encode_photo_thumb(std::uint32_t format_id,
                                             std::span<const std::uint8_t> rgb,
                                             const PhotoThumbGeometry& geometry) {
    const auto format = ithmb_format(format_id);
    if (!format) return {};
    const auto base = ithmb_raster_layout(*format);
    const auto width = geometry.canvas_width != 0 ? geometry.canvas_width : base.width;
    const auto height = geometry.canvas_height != 0 ? geometry.canvas_height : base.height;
    const IthmbRasterLayout layout(base.pixel_format, width, height, base.stride_pixels,
                                   base.bottom_padding_rows);
    // The codec needs exactly one tightly packed RGB888 canvas.
    if (rgb.size() != static_cast<std::size_t>(width) * height * 3) return {};
    return encode_ithmb_pixels(rgb, layout);
}

std::vector<PhotoThumbFrame> plan_photo_thumbs(
    std::uint32_t source_width, std::uint32_t source_height,
    const std::vector<std::uint32_t>& format_ids,
    const std::function<std::vector<std::uint8_t>(std::uint32_t format_id,
                                                  const PhotoThumbGeometry& geometry)>& canvas_for) {
    std::vector<PhotoThumbFrame> frames;
    if (!canvas_for) return frames;
    auto ids = format_ids;
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    for (const auto id : ids) {
        const auto format = ithmb_format(id);
        // A format the device table does not know stays out of the plan.
        if (!format) continue;
        // Thumbnail roles crop to fill unless the caller asks otherwise; the
        // plan mirrors _encode_photo_for_formats with fit_thumbnails = false.
        const auto thumbnail_role = format->role == std::string_view("photo_thumb") ||
                                    format->role == std::string_view("photo_list");
        const auto geometry = photo_thumb_geometry(source_width, source_height, format->width,
                                                   format->height, thumbnail_role, false);
        auto canvas = canvas_for(id, geometry);
        if (canvas.empty()) continue;
        auto frame = encode_photo_thumb(id, canvas, geometry);
        if (frame.empty()) continue;
        PhotoThumbFrame entry;
        entry.format_id = id;
        entry.filename = "F" + std::to_string(id) + "_1.ithmb";
        entry.geometry = geometry;
        entry.frame = std::move(frame);
        frames.push_back(std::move(entry));
    }
    return frames;
}

namespace {

std::vector<std::uint8_t> read_bytes(const std::filesystem::path& file) {
    std::vector<std::uint8_t> bytes;
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return bytes;
    const auto size = std::filesystem::file_size(file, error);
    if (error) return bytes;
    bytes.resize(static_cast<std::size_t>(size));
    std::ifstream input(file, std::ios::binary);
    if (!input) return {};
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (input.gcount() != static_cast<std::streamsize>(bytes.size())) return {};
    return bytes;
}

void write_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("Cannot create the photo thumbnail file");
    output.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    output.flush();
    if (!output) throw std::runtime_error("Cannot write the photo thumbnail file");
}

// Temp sibling + rename so a failed write leaves the shard untouched; a
// filesystem without replacing rename falls back to a direct rewrite.
void write_atomic(const std::filesystem::path& target, std::span<const std::uint8_t> bytes) {
    const auto temporary = target.parent_path() / (target.filename().string() + ".deintunes-tmp");
    write_file(temporary, bytes);
    std::error_code error;
    std::filesystem::rename(temporary, target, error);
    if (!error) return;
    std::filesystem::remove(target, error);
    error.clear();
    write_file(target, bytes);
    std::filesystem::remove(temporary, error);
}

} // namespace

PhotoThumbWrite write_photo_thumbs(const std::filesystem::path& thumbs_dir,
                                   const std::vector<PhotoThumbFrame>& frames) {
    PhotoThumbWrite result;
    if (frames.empty()) return result;
    std::error_code error;
    std::filesystem::create_directories(thumbs_dir, error);
    if (error) throw std::runtime_error("Cannot create the photo thumbnail directory");
    for (const auto& frame : frames) {
        // photos.py:2373-2416 appends at the current file size.
        const auto file = thumbs_dir / (frame.filename.empty()
                                           ? "F" + std::to_string(frame.format_id) + "_1.ithmb"
                                           : frame.filename);
        auto content = read_bytes(file);
        const auto offset = static_cast<std::uint32_t>(content.size());
        content.insert(content.end(), frame.frame.begin(), frame.frame.end());
        write_atomic(file, content);
        PhotoThumbRecord record;
        record.format_id = static_cast<std::int32_t>(frame.format_id);
        record.offset = static_cast<std::int32_t>(offset);
        record.size = static_cast<std::uint32_t>(frame.frame.size());
        record.width = frame.geometry.mhni_width;
        record.height = frame.geometry.mhni_height;
        record.hpad = frame.geometry.hpad;
        record.vpad = frame.geometry.vpad;
        record.filename = file.filename().string();
        result.bytes_written += content.size() - offset;
        result.records.push_back(std::move(record));
    }
    return result;
}

} // namespace deintunes::ipod
