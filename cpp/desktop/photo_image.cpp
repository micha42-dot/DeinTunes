// SPDX-License-Identifier: MIT
// Photo image adapter (reference: sync/photos.py _load_photo and
// _fit_photo_to_format).
#include "photo_image.hpp"
#include "path_text.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <QFileInfo>
#include <QPainter>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <string_view>

namespace deintunes::desktop::qt {

QImage load_photo_image(const QString& file) {
    QImage image;
    if (file.isEmpty() || !image.load(file)) return {};
    return image.convertToFormat(QImage::Format_RGB888);
}

std::vector<std::uint8_t> photo_canvas(const QImage& source,
                                       const ipod::PhotoThumbGeometry& geometry) {
    if (source.isNull() || geometry.canvas_width == 0 || geometry.canvas_height == 0) return {};
    const auto width = static_cast<int>(geometry.canvas_width);
    const auto height = static_cast<int>(geometry.canvas_height);
    const auto picture = source.format() == QImage::Format_RGB888
                             ? source
                             : source.convertToFormat(QImage::Format_RGB888);
    QImage canvas(width, height, QImage::Format_RGB888);
    // The reference pastes onto a black canvas of the format size.
    canvas.fill(Qt::black);
    {
        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        if (geometry.crop_to_fill) {
            // photos.py:1561-1570: zoom to fill, then centre the crop.
            const auto scale = std::max(static_cast<double>(width) / picture.width(),
                                       static_cast<double>(height) / picture.height());
            const QSize scaled(std::max(1, static_cast<int>(std::ceil(picture.width() * scale))),
                               std::max(1, static_cast<int>(std::ceil(picture.height() * scale))));
            const auto filled = picture.scaled(scaled, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            const auto left = std::max(0, (scaled.width() - width) / 2);
            const auto top = std::max(0, (scaled.height() - height) / 2);
            painter.drawImage(QRect(0, 0, width, height), filled, QRect(left, top, width, height));
        } else {
            const auto fitted = picture.scaled(static_cast<int>(geometry.fitted_width),
                                               static_cast<int>(geometry.fitted_height),
                                               Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            painter.drawImage(QPoint(geometry.hpad, geometry.vpad), fitted);
        }
    }
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(width) * height * 3);
    for (int row = 0; row < height; ++row)
        std::memcpy(rgb.data() + static_cast<std::size_t>(row) * width * 3, canvas.constScanLine(row),
                    static_cast<std::size_t>(width) * 3);
    return rgb;
}

std::uint32_t photo_tile_format(const ipod::PhotoEntry& photo) {
    // Prefer a real thumbnail role, then any format (photos.py:815-836).
    for (const auto& thumb : photo.thumbs) {
        const auto format = ipod::ithmb_format(static_cast<std::uint32_t>(thumb.format_id));
        if (format && (format->role == std::string_view("photo_thumb") ||
                       format->role == std::string_view("photo_list")))
            return static_cast<std::uint32_t>(thumb.format_id);
    }
    return photo.thumbs.empty() ? 0 : static_cast<std::uint32_t>(photo.thumbs.front().format_id);
}

QPixmap photo_tile(const std::filesystem::path& device_root, const ipod::PhotoEntry& photo,
                   std::uint32_t format_id) {
    const ipod::PhotoThumbRecord* thumb = nullptr;
    for (const auto& candidate : photo.thumbs)
        if (static_cast<std::uint32_t>(candidate.format_id) == format_id) thumb = &candidate;
    if (!thumb || thumb->size == 0) return {};
    const auto format = ipod::ithmb_format(format_id);
    if (!format) return {};
    const auto shard = device_root / "Photos" / "Thumbs" / thumb->filename;
    std::ifstream input(shard, std::ios::binary);
    if (!input) return {};
    std::vector<std::uint8_t> frame(thumb->size);
    input.seekg(thumb->offset);
    input.read(reinterpret_cast<char*>(frame.data()), static_cast<std::streamsize>(frame.size()));
    if (input.gcount() != static_cast<std::streamsize>(frame.size())) return {};
    const auto layout = ipod::ithmb_raster_layout(*format);
    const auto rgb = ipod::decode_ithmb_pixels(frame, layout);
    if (rgb.size() != static_cast<std::size_t>(layout.width) * layout.height * 3) return {};
    QImage image(rgb.data(), static_cast<int>(layout.width), static_cast<int>(layout.height),
                 static_cast<int>(layout.width) * 3, QImage::Format_RGB888);
    // The MHNI margins are padding around the visible picture.
    const auto left = std::min<int>(thumb->hpad, image.width() - 1);
    const auto top = std::min<int>(thumb->vpad, image.height() - 1);
    const auto width = std::max(1, image.width() - 2 * left);
    const auto height = std::max(1, image.height() - 2 * top);
    return QPixmap::fromImage(image.copy(left, top, width, height));
}

QImage photo_export_image(const std::filesystem::path& device_root, const ipod::PhotoEntry& photo) {
    // photoBrowser.py:1834-1838 prefers the full-resolution file.
    if (!photo.full_res_path.empty()) {
        const auto file = device_root / "Photos" / std::filesystem::path(photo.full_res_path);
        if (const auto image = load_photo_image(qt_path(file)); !image.isNull())
            return image;
    }
    return largest_photo_tile(device_root, photo).toImage();
}

QPixmap largest_photo_tile(const std::filesystem::path& device_root, const ipod::PhotoEntry& photo) {
    std::uint32_t best = 0;
    std::uint32_t best_area = 0;
    for (const auto& thumb : photo.thumbs) {
        const auto area = static_cast<std::uint32_t>(thumb.width) * thumb.height;
        if (area > best_area) {
            best_area = area;
            best = static_cast<std::uint32_t>(thumb.format_id);
        }
    }
    if (best == 0) return {};
    return photo_tile(device_root, photo, best);
}

bool photo_shard_fits(std::uintmax_t existing_bytes, std::uintmax_t frame_bytes) {
    // 43 bits would be enough for FAT32, but the record itself is the limit: a
    // 32-bit offset plus a 32-bit size must describe the frame.
    constexpr auto limit = static_cast<std::uintmax_t>(std::numeric_limits<std::uint32_t>::max());
    if (frame_bytes > limit || existing_bytes > limit) return false;
    return existing_bytes + frame_bytes <= limit;
}

PhotoImportOutcome import_photo_to_device(const std::filesystem::path& device_root,
                                          const QString& source_file,
                                          const ipod::PhotoDatabaseModel& model,
                                          std::uint32_t image_id,
                                          const QString& display_name) {
    PhotoImportOutcome outcome;
    const auto fail = [&outcome](const char* reason) {
        outcome.error = reason;
        return outcome;
    };
    if (image_id == 0) return fail("invalid image id");
    if (model.format_sizes.empty()) return fail("the device lists no photo formats");
    const auto image = load_photo_image(source_file);
    if (image.isNull()) return fail("the picture could not be read");

    ipod::PhotoRecord record;
    record.image_id = image_id;
    record.display_name = display_name.toStdString();
    // photos.py:536-553: the file's modification time in seconds, clamped to the
    // 32-bit range the database stores.
    const auto seconds = QFileInfo(source_file).lastModified().toSecsSinceEpoch();
    const auto stamp = seconds <= 0 ? 0u
                                    : static_cast<std::uint32_t>(
                                          std::min<qint64>(seconds, std::numeric_limits<std::uint32_t>::max()));
    record.created_at = stamp;
    record.digitized_at = stamp;
    record.full_res_path = ipod::photo_full_res_path(record);

    try {
        // _write_full_res_for_touched_photo: the full-resolution copy is a JPEG
        // written next to a sibling temp file and installed by rename.
        const auto photos = device_root / "Photos";
        const auto target = photos / std::filesystem::path(record.full_res_path);
        std::filesystem::create_directories(target.parent_path());
        const auto temporary = target.parent_path() / (target.filename().string() + ".deintunes-tmp");
        if (!image.save(qt_path(temporary), "JPG", 92))
            return fail("the full-resolution picture could not be written");
        std::error_code error;
        std::filesystem::rename(temporary, target, error);
        if (error) {
            std::filesystem::remove(target, error);
            error.clear();
            std::filesystem::rename(temporary, target, error);
            if (error) {
                std::filesystem::remove(temporary, error);
                return fail("the full-resolution picture could not be installed");
            }
        }
        outcome.full_res_bytes = std::filesystem::file_size(target, error);
        if (error) return fail("the full-resolution picture is unreadable");
        record.full_res_size = static_cast<std::uint32_t>(
            std::min<std::uintmax_t>(outcome.full_res_bytes, std::numeric_limits<std::uint32_t>::max()));
        record.original_size = record.full_res_size;

        // photos.py:2373-2416: one frame per device format, appended to the shard
        // the database already uses for that format.
        std::vector<std::uint32_t> format_ids;
        std::map<std::uint32_t, std::string> shards;
        for (const auto& entry : model.format_sizes)
            format_ids.push_back(static_cast<std::uint32_t>(entry.first));
        for (const auto& photo : model.photos)
            for (const auto& thumb : photo.thumbs) {
                const auto id = static_cast<std::uint32_t>(thumb.format_id);
                if (!thumb.filename.empty()) shards.emplace(id, thumb.filename);
            }
        auto frames = ipod::plan_photo_thumbs(static_cast<std::uint32_t>(image.width()),
                                              static_cast<std::uint32_t>(image.height()), format_ids,
                                              [&image](std::uint32_t, const ipod::PhotoThumbGeometry& geometry) {
                                                  return photo_canvas(image, geometry);
                                              });
        for (auto& frame : frames) {
            const auto known = shards.find(frame.format_id);
            if (known != shards.end()) frame.filename = known->second;
        }
        // Nothing is written before every shard stays addressable
        // (photos.py:2118-2177 checks the sizes first as well).
        for (const auto& frame : frames) {
            const auto name = frame.filename.empty()
                                  ? "F" + std::to_string(frame.format_id) + "_1.ithmb"
                                  : frame.filename;
            std::error_code size_error;
            std::uintmax_t existing = 0;
            const auto file = photos / "Thumbs" / name;
            if (std::filesystem::exists(file, size_error) && !size_error)
                existing = std::filesystem::file_size(file, size_error);
            if (size_error) return fail("a thumbnail shard cannot be measured");
            if (!photo_shard_fits(existing, frame.frame.size()))
                return fail("a thumbnail shard would exceed the 32-bit record range");
        }
        const auto written = ipod::write_photo_thumbs(photos / "Thumbs", frames);
        record.thumbs = written.records;
        outcome.tiles = written.records.size();
        if (record.thumbs.empty()) return fail("no thumbnail format could be encoded");
    } catch (const std::exception& error) {
        outcome.error = error.what();
        return outcome;
    }
    outcome.record = std::move(record);
    outcome.ok = true;
    return outcome;
}

} // namespace deintunes::desktop::qt
