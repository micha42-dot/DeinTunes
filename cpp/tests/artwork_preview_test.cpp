// SPDX-License-Identifier: MIT
#include "deintunes/ipod/artwork_preview.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-artwork-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
void write_bytes(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot write test file");
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void checks() {
    Temporary temp;
    const auto artwork = temp.path / "iPod_Control" / "Artwork";
    std::filesystem::create_directories(artwork);

    // First global format with a native codec; no device family is guessed.
    std::optional<IthmbFormat> chosen;
    for (const auto& format : ithmb_formats()) {
        if (ithmb_pixel_codec_supported(format.pixel_format)) {
            chosen = format;
            break;
        }
    }
    require(chosen.has_value(), "No native artwork codec is available");
    const auto layout = ithmb_raster_layout(*chosen);
    Bytes rgb(static_cast<std::size_t>(layout.width) * layout.height * 3);
    for (std::size_t at = 0; at + 2 < rgb.size(); at += 3) {
        rgb[at] = 0xF0;
        rgb[at + 1] = 0x40;
        rgb[at + 2] = 0x20;
    }
    const auto frame = encode_ithmb_pixels(rgb, layout);
    require(!frame.empty(), "Artwork frame encoding failed");

    const std::string shard = "F" + std::to_string(chosen->format_id) + "_1.ithmb";
    write_bytes(artwork / shard, frame);

    ArtworkThumbnail thumbnail;
    thumbnail.format_id = chosen->format_id;
    thumbnail.offset = 0;
    thumbnail.size = thumbnail.size_2 = static_cast<std::uint32_t>(frame.size());
    thumbnail.width = static_cast<std::uint16_t>(layout.width);
    thumbnail.height = static_cast<std::uint16_t>(layout.height);
    thumbnail.filename = ":" + shard;
    ArtworkImage image;
    image.image_id = 64;
    image.track_persistent_id = 1;
    image.source_size = 100;
    image.thumbnails.push_back(thumbnail);
    ArtworkCatalog catalog;
    catalog.next_image_id = 65;
    catalog.images.push_back(image);
    catalog.file_formats.push_back({chosen->format_id, static_cast<std::uint32_t>(frame.size())});
    write_bytes(artwork / "ArtworkDB", write_artwork_database(make_artwork_database(catalog)));

    const auto preview = read_artwork_preview(temp.path, 64);
    require(preview.has_value(), "Artwork preview was not produced");
    require(preview->width == layout.width && preview->height == layout.height, "Preview dimensions differ");
    require(preview->format_id == chosen->format_id, "Preview format differs");
    require(preview->rgb.size() == rgb.size(), "Preview pixel buffer differs");
    // RGB565 is lossy: each channel may move by one quantization step.
    const auto close = [](std::uint8_t left, std::uint8_t right) {
        return (left > right ? left - right : right - left) <= 8;
    };
    for (std::size_t at = 0; at + 2 < preview->rgb.size(); at += 3)
        require(close(preview->rgb[at], 0xF0) && close(preview->rgb[at + 1], 0x40) &&
                    close(preview->rgb[at + 2], 0x20),
            "Preview pixel differs beyond the RGB565 step");

    // Unknown IDs and a missing ArtworkDB stay empty instead of guessing.
    require(!read_artwork_preview(temp.path, 9999).has_value(), "Missing image produced a preview");
    require(!read_artwork_preview(temp.path / "nowhere", 64).has_value(),
        "Missing ArtworkDB produced a preview");

    Bytes broken = {'x', 'y', 'z'};
    write_bytes(artwork / "ArtworkDB", broken);
    require(!read_artwork_preview(temp.path, 64).has_value(), "Broken ArtworkDB produced a preview");
}
} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated artwork preview decoding, quantization tolerance and missing-data paths\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
