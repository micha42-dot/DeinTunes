// SPDX-License-Identifier: MIT
// Photo thumbnail geometry and tile encoding (reference: sync/photos.py).
#include "deintunes/ipod/photo_thumbs.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::ipod;
namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::error_code error;
        for (int attempt = 0; attempt < 100; ++attempt) {
            const auto candidate = std::filesystem::temp_directory_path(error) /
                                   ("deintunes-photo-thumbs-" + std::to_string(attempt));
            if (std::filesystem::create_directories(candidate, error) && !error) {
                path = candidate;
                return;
            }
            error.clear();
        }
        throw std::runtime_error("Cannot create the photo thumbnail fixture directory");
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

std::vector<std::uint8_t> canvas(std::uint32_t width, std::uint32_t height) {
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(width) * height * 3);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const auto at = (static_cast<std::size_t>(y) * width + x) * 3;
            rgb[at] = static_cast<std::uint8_t>(x * 255 / (width ? width : 1));
            rgb[at + 1] = static_cast<std::uint8_t>(y * 255 / (height ? height : 1));
            rgb[at + 2] = static_cast<std::uint8_t>((x + y) % 256);
        }
    }
    return rgb;
}

std::string geometry_json(const PhotoThumbGeometry& geometry) {
    const auto pair = [](std::uint32_t width, std::uint32_t height) {
        return "\"" + std::to_string(width) + "x" + std::to_string(height) + "\"";
    };
    return "{\"canvas\":" + pair(geometry.canvas_width, geometry.canvas_height) + ",\"fitted\":" +
           pair(geometry.fitted_width, geometry.fitted_height) + ",\"mhni\":" +
           pair(geometry.mhni_width, geometry.mhni_height) +
           ",\"hpad\":" + std::to_string(geometry.hpad) +
           ",\"vpad\":" + std::to_string(geometry.vpad) + ",\"crop\":" +
           (geometry.crop_to_fill ? "true" : "false") + "}";
}

void checks() {
    // ── Letterboxing: photos.py:1572-1607 for a 4:3 source into 220x176. ──
    {
        const auto geometry = photo_thumb_geometry(400, 300, 220, 176, false, false);
        require(geometry.canvas_width == 220 && geometry.canvas_height == 176,
                "The canvas is not the format size");
        require(geometry.fitted_width == 220 && geometry.fitted_height == 164,
                "The fitted region does not follow the aspect fit");
        require(geometry.hpad == 0 && geometry.vpad == 6, "The margins are wrong");
        require(geometry.mhni_width == 220 && geometry.mhni_height == 170,
                "The MHNI size does not add one margin per side");
        require(!geometry.crop_to_fill, "A full-screen format crops");
    }
    // ── Thumbnail roles crop to fill unless letterboxing is requested. ──
    {
        const auto cropped = photo_thumb_geometry(400, 300, 42, 30, true, false);
        require(cropped.crop_to_fill, "A thumbnail role did not crop to fill");
        require(cropped.mhni_width == 42 && cropped.mhni_height == 30 && cropped.hpad == 0 &&
                    cropped.vpad == 0,
                "A cropped thumbnail reports padding");
        const auto fitted = photo_thumb_geometry(400, 300, 42, 30, true, true);
        require(!fitted.crop_to_fill && fitted.fitted_width == 40 && fitted.fitted_height == 30,
                "The letterboxed thumbnail does not keep the aspect ratio");
        require(fitted.hpad == 1 && fitted.vpad == 0 && fitted.mhni_width == 41 &&
                    fitted.mhni_height == 30,
                "The letterboxed thumbnail margins are wrong");
    }
    // ── Exact fit and degenerate sources. ──
    {
        const auto exact = photo_thumb_geometry(64, 64, 64, 64, true, false);
        require(exact.fitted_width == 64 && exact.mhni_width == 64 && exact.hpad == 0,
                "An exact fit reports padding");
        const auto unknown = photo_thumb_geometry(0, 0, 64, 64, false, false);
        require(unknown.mhni_width == 64 && unknown.hpad == 0,
                "An unknown source size does not fall back to the target");
        std::uint32_t fitted_w = 0, fitted_h = 0;
        photo_fit_dimensions(1000, 500, 64, 64, fitted_w, fitted_h);
        require(fitted_w == 64 && fitted_h == 32, "The aspect fit rounding is wrong");
    }
    // ── Tile encoding of a prepared canvas. ──
    {
        const auto geometry = photo_thumb_geometry(64, 64, 64, 64, true, false);
        const auto rgb = canvas(64, 64);
        const auto frame = encode_photo_thumb(1066, rgb, geometry);
        const auto format = ithmb_format(1066);
        require(format.has_value(), "The photo thumbnail format is missing");
        require(frame.size() == ithmb_frame_size(ithmb_raster_layout(*format)),
                "The encoded frame does not fill the format");
        const auto decoded = decode_ithmb_pixels(frame, ithmb_raster_layout(*format));
        require(decoded.size() == rgb.size(), "The frame does not decode back");
        // RGB565 quantises, so the round trip stays close.
        int worst = 0;
        for (std::size_t i = 0; i < rgb.size(); ++i)
            worst = std::max(worst, std::abs(static_cast<int>(rgb[i]) - static_cast<int>(decoded[i])));
        require(worst <= 8, "The encoded frame drifts too far from the source");
        require(encode_photo_thumb(999999, rgb, geometry).empty(), "An unknown format was encoded");
        const std::vector<std::uint8_t> short_input{1, 2, 3};
        require(encode_photo_thumb(1066, short_input, geometry).empty(),
                "A wrong input size was encoded");
    }
    // ── Shards: append, offsets and the records the database expects. ──
    {
        Temporary temp;
        const auto thumbs = temp.path / "Photos" / "Thumbs";
        const auto canvas_for = [](std::uint32_t, const PhotoThumbGeometry& geometry) {
            return canvas(geometry.canvas_width, geometry.canvas_height);
        };
        const auto frames = plan_photo_thumbs(400, 300, {1066, 1009, 999999}, canvas_for);
        require(frames.size() == 2, "The plan kept an unknown format or dropped a known one");
        require(frames[0].format_id == 1009 && frames[1].format_id == 1066, "The plan is not sorted");
        require(frames[0].geometry.mhni_width == 42 && frames[0].geometry.mhni_height == 30,
                "The list thumbnail geometry is wrong");
        const auto first = write_photo_thumbs(thumbs, frames);
        require(first.records.size() == 2 && first.records[0].offset == 0 &&
                    first.records[0].size == static_cast<std::uint32_t>(frames[0].frame.size()) &&
                    first.records[0].filename == "F1009_1.ithmb",
                "The first shard record is wrong");
        require(first.bytes_written == frames[0].frame.size() + frames[1].frame.size(),
                "The written byte count is wrong");
        const auto read_shard = [&thumbs](const std::string& name) {
            std::ifstream input(thumbs / name, std::ios::binary);
            return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(input)),
                                             std::istreambuf_iterator<char>());
        };
        require(read_shard("F1009_1.ithmb") == frames[0].frame,
                "The shard content differs from the encoded frame");
        require(!std::filesystem::exists(thumbs / "F1009_1.ithmb.deintunes-tmp"),
                "The shard temp file was left behind");
        // A second photo continues at the current file size.
        const auto second = write_photo_thumbs(thumbs, frames);
        require(second.records[0].offset == static_cast<std::int32_t>(frames[0].frame.size()),
                "The second photo did not continue at the file size");
        const auto appended = read_shard("F1009_1.ithmb");
        require(appended.size() == frames[0].frame.size() * 2 &&
                    std::equal(frames[0].frame.begin(), frames[0].frame.end(), appended.begin() + frames[0].frame.size()),
                "The appended shard does not hold both frames");
        // The records feed the database writer and read back.
        std::vector<PhotoRecord> photos(1);
        photos[0].image_id = 7;
        photos[0].original_size = 1234;
        photos[0].thumbs = first.records;
        const auto database = build_photo_database(photos, {}, {});
        const auto device = temp.path / "device";
        std::filesystem::create_directories(device / "Photos");
        {
            std::ofstream out(device / "Photos" / "Photo Database", std::ios::binary);
            require(bool(out), "Cannot write the photo database");
            out.write(reinterpret_cast<const char*>(database.data()),
                      static_cast<std::streamsize>(database.size()));
        }
        const auto summary = read_photo_database(device);
        require(summary.valid && summary.photos.size() == 1 && summary.photos[0].image_id == 7,
                "The database written with photo shards does not read back");
    }
}
} // namespace

int main(int argc, char** argv) {
    try {
        // Parity harnesses: --thumb-geometry <src_w> <src_h> <fmt> <thumb> <fit>,
        // --thumb-encode <fmt> <w> <h> <rgb-file> <out-file>.
        if (argc >= 7 && std::string(argv[1]) == "--thumb-geometry") {
            const auto format = ithmb_format(static_cast<std::uint32_t>(std::stoul(argv[4])));
            require(format.has_value(), "Unknown photo format");
            const auto geometry = photo_thumb_geometry(
                static_cast<std::uint32_t>(std::stoul(argv[2])),
                static_cast<std::uint32_t>(std::stoul(argv[3])), format->width, format->height,
                std::string(argv[5]) == "1", std::string(argv[6]) == "1");
            std::cout << geometry_json(geometry) << '\n';
            return 0;
        }
        if (argc >= 7 && std::string(argv[1]) == "--thumb-encode") {
            PhotoThumbGeometry geometry;
            geometry.canvas_width = static_cast<std::uint32_t>(std::stoul(argv[3]));
            geometry.canvas_height = static_cast<std::uint32_t>(std::stoul(argv[4]));
            std::ifstream input(argv[5], std::ios::binary);
            require(bool(input), "Cannot read the canvas");
            const std::vector<std::uint8_t> rgb((std::istreambuf_iterator<char>(input)),
                                                std::istreambuf_iterator<char>());
            const auto frame =
                encode_photo_thumb(static_cast<std::uint32_t>(std::stoul(argv[2])), rgb, geometry);
            std::ofstream out(argv[6], std::ios::binary | std::ios::trunc);
            require(bool(out), "Cannot write the frame");
            out.write(reinterpret_cast<const char*>(frame.data()),
                      static_cast<std::streamsize>(frame.size()));
            out.close();
            std::cout << "{\"bytes\":" << frame.size() << "}\n";
            return 0;
        }
        checks();
        std::cout << "Validated photo thumbnail geometry and tiles: padding, crop-to-fill and frames\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

