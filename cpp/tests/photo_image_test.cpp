// SPDX-License-Identifier: MIT
// Qt photo adapter: decoding, padding of the canvases and the whole tile path
// from an image to the database records (reference: sync/photos.py).
#include "photo_image.hpp"
#include "deintunes/ipod/photo_database.hpp"
#include "deintunes/ipod/photo_thumbs.hpp"
#include <QApplication>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QImage>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop::qt;
namespace ipod = deintunes::ipod;
namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

QImage gradient(int width, int height) {
    QImage image(width, height, QImage::Format_RGB888);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            image.setPixelColor(x, y, QColor(x * 255 / width, y * 255 / height, 128));
    return image;
}

std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}

void checks() {
    const auto root = QDir::tempPath() + "/deintunes-photo-image";
    QDir(root).removeRecursively();
    QDir().mkpath(root);
    // ── Decoding keeps readable pictures and rejects the rest. ──
    {
        const auto png = root + "/source.png";
        require(gradient(400, 300).save(png), "Cannot write the picture");
        const auto loaded = load_photo_image(png);
        require(!loaded.isNull() && loaded.width() == 400 && loaded.height() == 300,
                "The picture was not decoded");
        require(loaded.format() == QImage::Format_RGB888, "The decoded picture is not RGB888");
        const auto text = root + "/not-an-image.jpg";
        {
            QFile file(text);
            require(file.open(QIODevice::WriteOnly), "Cannot write the text file");
            file.write("no picture here", 15);
        }
        require(load_photo_image(text).isNull(), "A text file was decoded as a picture");
        require(load_photo_image(QString{}).isNull(), "An empty path was decoded");
    }
    // ── The letterboxed canvas pads with black, the cropped one fills. ──
    {
        const auto source = gradient(400, 300);
        const auto preview = ipod::photo_thumb_geometry(400, 300, 130, 88, false, false);
        require(preview.hpad == 6 && preview.vpad == 0 && preview.mhni_width == 124,
                "The preview geometry differs from the reference");
        const auto canvas = photo_canvas(source, preview);
        require(canvas.size() == 130u * 88u * 3u, "The canvas has the wrong size");
        const auto pixel = [&canvas](int x, int y) {
            const auto at = (static_cast<std::size_t>(y) * 130 + static_cast<std::size_t>(x)) * 3;
            return std::vector<std::uint8_t>{canvas[at], canvas[at + 1], canvas[at + 2]};
        };
        require(pixel(0, 0) == std::vector<std::uint8_t>({0, 0, 0}),
                "The letterboxed canvas does not pad with black");
        require(pixel(65, 44) != std::vector<std::uint8_t>({0, 0, 0}),
                "The letterboxed canvas is empty");
        const auto thumb = ipod::photo_thumb_geometry(400, 300, 42, 30, true, false);
        require(thumb.crop_to_fill, "The list thumbnail does not crop to fill");
        const auto filled = photo_canvas(source, thumb);
        require(filled.size() == 42u * 30u * 3u, "The cropped canvas has the wrong size");
        require(filled[0] + filled[1] + filled[2] > 0, "The cropped canvas is black");
    }
    // ── Image → tiles → database, read back from the device tree. ──
    {
        const auto source = gradient(640, 480);
        const auto canvas_for = [&source](std::uint32_t, const ipod::PhotoThumbGeometry& geometry) {
            return photo_canvas(source, geometry);
        };
        const auto frames = ipod::plan_photo_thumbs(640, 480, {1009, 1015, 1066}, canvas_for);
        require(frames.size() == 3, "The plan lost a photo format");
        const auto device = root + "/device";
        QDir().mkpath(device + "/Photos");
        const auto written = ipod::write_photo_thumbs(fs_path(device + "/Photos/Thumbs"), frames);
        require(written.records.size() == 3, "The shards did not produce three records");
        for (const auto& record : written.records)
            require(record.size != 0 && record.width != 0 && record.filename.starts_with("F"),
                    "A shard record is incomplete");
        std::vector<ipod::PhotoRecord> photos(1);
        photos[0].image_id = 100;
        photos[0].original_size = 4096;
        photos[0].display_name = "Testfoto.jpg";
        photos[0].thumbs = written.records;
        const auto database = ipod::build_photo_database(photos, {}, {});
        {
            QFile out(device + "/Photos/Photo Database");
            require(out.open(QIODevice::WriteOnly), "Cannot write the photo database");
            require(out.write(reinterpret_cast<const char*>(database.data()),
                              static_cast<qint64>(database.size())) == static_cast<qint64>(database.size()),
                    "The photo database was not written completely");
        }
        const auto summary = ipod::read_photo_database(fs_path(device));
        require(summary.valid && summary.photos.size() == 1 && summary.photos[0].image_id == 100,
                "The photo database with real tiles does not read back");
        const auto shards = QDir(device + "/Photos/Thumbs").entryList(QDir::Files);
        require(shards.size() == 3, "The thumbnail shards are missing");
        QDir(device).removeRecursively();
    }
    // ── A shard must stay inside the 32-bit record range. ──
    {
        const auto limit = static_cast<std::uintmax_t>(std::numeric_limits<std::uint32_t>::max());
        require(photo_shard_fits(0, limit), "an empty shard with a full frame is refused");
        require(!photo_shard_fits(0, limit + 1), "a frame above the record range is accepted");
        require(photo_shard_fits(limit - 10, 10), "the last fitting frame is refused");
        require(!photo_shard_fits(limit - 9, 10), "a shard beyond the record range is accepted");
        require(!photo_shard_fits(limit + 1, 0), "an oversized shard is accepted");
    }
    // ── Import: the picture lands as full-resolution JPEG plus shard frames. ──
    {
        const auto device = root + "/import";
        QDir().mkpath(device + "/Photos");
        ipod::PhotoDatabaseModel model;
        model.format_sizes = {{1009, 0}, {1015, 0}};
        ipod::PhotoAlbumRecord master;
        master.album_id = 100;
        master.name = "Photo Library";
        master.album_type = 1;
        model.albums.push_back(master);
        const auto source = root + "/import-source.png";
        require(gradient(800, 600).save(source), "Cannot write the import source");
        const auto outcome = import_photo_to_device(fs_path(device), source, model, 100, "Urlaub");
        require(outcome.ok && outcome.error.empty(), "The import failed: " + outcome.error);
        require(outcome.tiles == 2, "The import did not write one frame per format");
        require(outcome.record.image_id == 100 && outcome.record.full_res_size == outcome.full_res_bytes,
                "The imported record has no full-resolution size");
        require(outcome.record.full_res_path == "Full Resolution/iOpenPod/Urlaub_00100.jpg",
                "The full-resolution path differs from the reference");
        require(outcome.record.thumbs.size() == 2 && outcome.record.thumbs[0].offset == 0,
                "The first frame does not start at offset 0");
        const auto full_res = fs_path(device) / "Photos" / std::filesystem::path(outcome.record.full_res_path);
        require(std::filesystem::is_regular_file(full_res), "The full-resolution copy is missing");
        require(load_photo_image(QString::fromStdString(full_res.string())).width() == 800,
                "The full-resolution copy is not the source picture");
        // A later import appends to the shard the database already uses.
        auto second = model;
        require(ipod::add_photo(second, outcome.record), "The record was not added to the model");
        const auto again = import_photo_to_device(fs_path(device), source, second, 101, "Urlaub");
        require(again.ok, "The second import failed: " + again.error);
        require(again.record.thumbs[0].offset == outcome.record.thumbs[0].size,
                "The second import did not append to the existing shard");
        // A device without formats and an unreadable picture are both refused.
        const auto refused = import_photo_to_device(fs_path(device), source, ipod::PhotoDatabaseModel{}, 102, "Urlaub");
        require(!refused.ok && !refused.error.empty(), "An import without formats was accepted");
        const auto text_file = root + "/import-text.jpg";
        {
            QFile file(text_file);
            require(file.open(QIODevice::WriteOnly), "Cannot write the text file");
            file.write("x", 1);
        }
        const auto bad = import_photo_to_device(fs_path(device), text_file, second, 103, "Urlaub");
        require(!bad.ok, "An unreadable picture was imported");
        QDir(device).removeRecursively();
    }

    QDir(root).removeRecursively();
}
} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        checks();
        std::cout << "Validated the photo image adapter, canvas padding and the tile-to-database path\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
