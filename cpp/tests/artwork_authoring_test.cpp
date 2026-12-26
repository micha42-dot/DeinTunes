// SPDX-License-Identifier: MIT
#include "deintunes/ipod/artwork_authoring.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <array>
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
               ("deintunes-cover-" + std::to_string(device()) + std::to_string(device()));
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
DeviceInfo device_at(const std::filesystem::path& root) {
    DeviceInfo info;
    info.root = root;
    info.ipod_control = root / "iPod_Control";
    info.device_dir = info.ipod_control / "Device";
    info.itunes_dir = info.ipod_control / "iTunes";
    std::filesystem::create_directories(info.ipod_control / "Artwork");
    return info;
}
CoverArtTarget target_for(const IthmbFormat& format, std::uint8_t red) {
    const auto layout = ithmb_raster_layout(format);
    CoverArtTarget target;
    target.format_id = format.format_id;
    target.rgb.assign(static_cast<std::size_t>(layout.width) * layout.height * 3, 0);
    for (std::size_t at = 0; at + 2 < target.rgb.size(); at += 3) {
        target.rgb[at] = red;
        target.rgb[at + 1] = 0x30;
        target.rgb[at + 2] = 0x60;
    }
    return target;
}

void checks() {
    Temporary temp;
    auto device = device_at(temp.path);
    const IthmbFormat* chosen = nullptr;
    for (const auto& format : ithmb_formats()) {
        if (ithmb_pixel_codec_supported(format.pixel_format)) { chosen = &format; break; }
    }
    require(chosen != nullptr, "No native artwork codec is available");
    const auto layout = ithmb_raster_layout(*chosen);
    const std::vector<CoverArtTarget> targets{target_for(*chosen, 0xE0)};

    const auto draft = prepare_cover_art(device, 0x1122334455667788ULL, targets);
    require(draft.image_id == 1, "First cover did not get image ID 1");
    require(draft.files.size() == 2, "Draft must contain one shard and the ArtworkDB");
    require(draft.files.back().filename == "ArtworkDB", "ArtworkDB must be written last");
    require(draft.frames.size() == 1, "Frame list length changed");
    const auto shard = "F" + std::to_string(chosen->format_id) + "_1.ithmb";
    require(draft.frames[0].filename == shard, "New cover did not open shard 1");
    require(draft.frames[0].offset == 0, "First frame did not start at zero");
    require(draft.files.front().filename == shard, "Shard file order changed");

    // The shard decodes back to the encoded frame and the database links it.
    const auto preview = decode_ithmb_pixels(draft.files.front().bytes, layout);
    require(preview.size() == targets[0].rgb.size(), "Shard frame size changed");
    const auto catalog = artwork_catalog(read_artwork_database(draft.files.back().bytes));
    require(catalog.images.size() == 1, "ArtworkDB does not contain the new image");
    require(catalog.images[0].image_id == 1, "ArtworkDB image ID differs");
    require(catalog.images[0].track_persistent_id == 0x1122334455667788ULL, "Track link differs");
    require(catalog.images[0].thumbnails.size() == 1, "Thumbnail count differs");
    const auto& thumbnail = catalog.images[0].thumbnails[0];
    require(thumbnail.format_id == chosen->format_id && thumbnail.offset == draft.frames[0].offset &&
                thumbnail.size == draft.frames[0].size && thumbnail.width == layout.width &&
                thumbnail.height == layout.height,
        "Thumbnail metadata differs");
    require(thumbnail.filename.has_value() && *thumbnail.filename == ":" + shard,
        "Thumbnail filename differs");
    require(catalog.file_formats.size() == 1 && catalog.file_formats[0].format_id == chosen->format_id,
        "File format table differs");

    // A second cover must not touch the existing shard and gets the next ID.
    write_bytes(device.ipod_control / "Artwork" / draft.files.front().filename, draft.files.front().bytes);
    write_bytes(device.ipod_control / "Artwork" / "ArtworkDB", draft.files.back().bytes);
    const auto second = prepare_cover_art(device, 2, std::vector<CoverArtTarget>{target_for(*chosen, 0x10)});
    require(second.image_id == 2, "Second cover reused the image ID");
    require(second.frames[0].filename != draft.frames[0].filename,
        "Second cover wrote into the protected shard");
    const auto merged = artwork_catalog(read_artwork_database(second.files.back().bytes));
    require(merged.images.size() == 2, "Existing artwork image was dropped");
    require(merged.images[0].image_id == 1 && merged.images[1].image_id == 2, "Image order changed");

    // Rejecting wrong input is part of the contract.
    const auto rejected = [&](std::vector<CoverArtTarget> bad, const char* message) {
        try { (void)prepare_cover_art(device, 3, bad); }
        catch (const std::exception&) { return; }
        throw std::runtime_error(message);
    };
    rejected({}, "Empty target list was accepted");
    {
        auto unknown = targets[0];
        unknown.format_id = 999999;
        rejected({unknown}, "Unknown format was accepted");
    }
    {
        auto wrong = targets[0];
        wrong.rgb.pop_back();
        rejected({wrong}, "Wrong frame size was accepted");
    }
    rejected({targets[0], targets[0]}, "Duplicate target format was accepted");

    // Keep an opaque trailer and a private field, and allocate across an ID
    // that is in use even though it lies ahead of the stored counter.
    auto old = read_artwork_database(draft.files.back().bytes);
    old.root.children.at(0).children.at(0).children.at(0).header.at(16) = 3;
    old.root.header.at(73) = 0xa5;
    old.trailing_bytes = {12, 34, 56};
    const auto original = write_artwork_database(old);
    const auto db_file = device.ipod_control / "Artwork" / "ArtworkDB";
    write_bytes(db_file, original);
    write_bytes(db_file.parent_path() / artwork_ithmb_filename(chosen->format_id, 2), Bytes{42});
    CoverArtBatch batch(device);
    require(batch.add(targets, 123) == 2 && batch.repeat(0) == 4,
            "A cover batch failed to skip an existing image ID");
    const std::array<std::uint64_t, 2> owners{42, 43};
    const auto multiple = std::move(batch).finish(owners);
    const auto joined = read_artwork_database(multiple.files.back().bytes);
    const auto images = artwork_catalog(joined);
    require(multiple.expected_source == original && joined.root.header.at(73) == 0xa5 &&
            joined.trailing_bytes == old.trailing_bytes, "The batch dropped private ArtworkDB data");
    require(multiple.frames.at(0).filename == artwork_ithmb_filename(chosen->format_id, 3),
            "The batch attempted to overwrite an unreferenced shard");
    require(images.images.size() == 3 && images.next_image_id == 5 && multiple.frames.size() == 1 &&
            images.images.at(1).track_persistent_id == 42 && images.images.at(2).track_persistent_id == 43 &&
            images.images.at(2).source_size == 123, "Shared payload lost its track records");
    std::stop_source stop;
    CoverArtBatch cancelled(device, original.size(), stop.get_token());
    cancelled.add(targets);
    stop.request_stop();
    try {
        (void)std::move(cancelled).finish(std::span(owners).first(1));
        throw std::runtime_error("A cancelled cover batch was finalized");
    } catch (const DatabaseError& error) {
        require(error.code() == DatabaseErrorCode::cancelled, "Wrong cover cancellation error");
    }
    bool refused = false;
    try { (void)next_artwork_image_id(device, original.size() - 1); }
    catch (const std::exception&) { refused = true; }
    require(refused, "Oversized existing ArtworkDB was treated as absent");
}
} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated cover-art encoding, shard protection, ArtworkDB merge and rejection paths\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
