// SPDX-License-Identifier: MIT
#include "deintunes/ipod/ithmb_codec.hpp"
#include "deintunes/ipod/artwork_database.hpp"
#include <iostream>
#include <limits>
#include <type_traits>

using namespace deintunes::ipod;
static_assert(!std::is_default_constructible_v<IthmbRasterLayout>);
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) {
    try { operation(); } catch (const DatabaseError&) { return; } throw std::runtime_error(message);
}
void checks() {
    const Bytes primary{255,0,0, 0,255,0, 0,0,255, 255,255,255};
    const IthmbRasterLayout le{IthmbPixelFormat::rgb565_le, 2, 2};
    const auto before = primary;
    require(encode_ithmb_pixels(primary, le) == Bytes{0,248,224,7,31,0,255,255}, "RGB565 LE golden vector wrong");
    require(encode_ithmb_pixels(primary, {IthmbPixelFormat::rgb565_be, 2, 2}) == Bytes{248,0,7,224,0,31,255,255}, "RGB565 BE golden vector wrong");
    require(encode_ithmb_pixels(primary, {IthmbPixelFormat::rgb555_le, 2, 2}) == Bytes{0,124,224,3,31,0,255,127}, "RGB555 LE golden vector wrong");
    require(encode_ithmb_pixels(primary, {IthmbPixelFormat::rgb565_be_90, 2, 2}) == Bytes{0,31,248,0,255,255,7,224}, "Clockwise RGB565 rotation wrong");
    require(decode_ithmb_pixels(encode_ithmb_pixels(primary, le), le) == primary && primary == before, "RGB input changed");
    const Bytes rectangle{255,0,0, 0,255,0, 0,0,255, 255,255,255, 0,0,0, 123,45,67};
    const IthmbRasterLayout rotated{IthmbPixelFormat::rgb565_be_90, 3, 2, 4, 1};
    const auto disk = encode_ithmb_pixels(rectangle, rotated);
    require(disk.size() == 32 && disk[0] == 255 && disk[1] == 255 && disk[2] == 248 && disk[3] == 0, "Rotated rectangle stored geometry wrong");
    const IthmbRasterLayout flat{IthmbPixelFormat::rgb565_le, 3, 2};
    require(decode_ithmb_pixels(disk, rotated) == decode_ithmb_pixels(encode_ithmb_pixels(rectangle, flat), flat), "Rotation padding shifted visible pixels");
    for (const auto format : {IthmbPixelFormat::rgb565_le, IthmbPixelFormat::rgb565_be, IthmbPixelFormat::rgb555_le,
                              IthmbPixelFormat::rgb555_be, IthmbPixelFormat::rec_rgb555_le}) {
        const IthmbRasterLayout layout{format, 256, 256}; Bytes words(65536 * 2);
        const bool be = format == IthmbPixelFormat::rgb565_be || format == IthmbPixelFormat::rgb555_be;
        const bool is555 = format == IthmbPixelFormat::rgb555_le || format == IthmbPixelFormat::rgb555_be || format == IthmbPixelFormat::rec_rgb555_le;
        for (std::size_t i = 0; i < 65536; ++i) { words[i * 2 + (be ? 1 : 0)] = static_cast<std::uint8_t>(i); words[i * 2 + (be ? 0 : 1)] = static_cast<std::uint8_t>(i >> 8); }
        const auto rgb = decode_ithmb_pixels(words, layout);
        for (std::size_t i = 0; i < 65536; ++i) {
            const auto r = (i >> (is555 ? 10 : 11)) & 31, g = (i >> 5) & (is555 ? 31 : 63), b = i & 31;
            require(rgb[i * 3] == ((r << 3) | (r >> 2)) && rgb[i * 3 + 1] == (is555 ? ((g << 3) | (g >> 2)) : ((g << 2) | (g >> 4)))
                    && rgb[i * 3 + 2] == ((b << 3) | (b >> 2)), "Packed pixel expansion wrong");
            if (is555) words[i * 2 + (be ? 0 : 1)] &= 0x7f;
        }
        require(encode_ithmb_pixels(rgb, layout) == words, "Exhaustive packed roundtrip wrong");
    }
    const Bytes black(12, 0);
    const IthmbRasterLayout uyvy{IthmbPixelFormat::uyvy, 2, 2}, i420{IthmbPixelFormat::i420_le, 2, 2};
    require(encode_ithmb_pixels(black, uyvy) == Bytes{128,16,128,16,128,16,128,16}, "UYVY limited-range black wrong");
    require(encode_ithmb_pixels(black, i420) == Bytes{16,16,16,16,128,128}, "I420 plane order wrong");
    require(decode_ithmb_pixels(encode_ithmb_pixels(black, uyvy), uyvy) == black && decode_ithmb_pixels(encode_ithmb_pixels(black, i420), i420) == black, "YUV black decoded wrong");
    for (const IthmbRasterLayout layout : {IthmbRasterLayout{IthmbPixelFormat::rgb565_le, 2, 2, 4, 2}, {IthmbPixelFormat::uyvy, 2, 2, 6, 1}}) {
        const auto padded = encode_ithmb_pixels(primary, layout);
        require(padded.size() == ithmb_frame_size(layout), "Padding size wrong");
        const IthmbRasterLayout tight{layout.pixel_format, 2, 2};
        require(decode_ithmb_pixels(padded, layout) == decode_ithmb_pixels(encode_ithmb_pixels(primary, tight), tight), "Padding changed visible pixels");
        for (std::size_t row = 0; row < 2; ++row)
            for (std::size_t x = 4; x < layout.stride_pixels * 2; ++x) require(padded[row * layout.stride_pixels * 2 + x] == 0, "Row padding not initialized");
    }
    for (const IthmbRasterLayout bad : {IthmbRasterLayout{IthmbPixelFormat::rgb565_le, 0, 2}, {IthmbPixelFormat::rgb565_le, 3, 2, 2},
            {IthmbPixelFormat::uyvy, 3, 2}, {IthmbPixelFormat::uyvy, 2, 2, 3}, {IthmbPixelFormat::i420_le, 2, 3},
            {IthmbPixelFormat::i420_le, 2, 2, 4}, {IthmbPixelFormat::i420_le, 2, 2, 2, 1}, {IthmbPixelFormat::jpeg, 2, 2},
            {IthmbPixelFormat::rgb565_be_90, 2, 3, 2}, {IthmbPixelFormat::rgb565_le, 65535, 65535},
            {IthmbPixelFormat::rgb565_le, 1, 1, 0xffffffffU, 0xffffffffU}, {static_cast<IthmbPixelFormat>(99), 2, 2}})
        rejects([&] { ithmb_frame_size(bad); }, "Invalid ITHMB layout accepted");
    rejects([&] { encode_ithmb_pixels({}, le); }, "Truncated RGB accepted");
    rejects([&] { decode_ithmb_pixels(Bytes(9), le); }, "Trailing frame bytes silently dropped");
    rejects([&] { decode_ithmb_pixels(Bytes(7), le); }, "Truncated frame accepted");
    require(ithmb_frame_bytes(disk, 2, 3).data() == disk.data() + 2 && ithmb_frame_bytes(disk, disk.size(), 0).empty(), "Frame view copied or wrong");
    rejects([&] { ithmb_frame_bytes(disk, std::numeric_limits<std::uint64_t>::max(), 2); }, "Frame offset overflow accepted");
    rejects([&] { ithmb_frame_bytes(disk, 2, std::numeric_limits<std::uint64_t>::max()); }, "Frame size overflow accepted");
    const auto global = ithmb_format(1013), nano = ithmb_format(1013, IthmbFormatProfile::nano_7g_cover);
    require(global && nano && global->pixel_format == IthmbPixelFormat::rgb565_be_90 && nano->pixel_format == IthmbPixelFormat::rgb565_le, "Device format override lost");
    require(ithmb_format(1061, IthmbFormatProfile::nano_7g_cover)->format_id == 1061 && !ithmb_format(0xffffffffU), "Global fallback or unknown format wrong");
    for (const auto& format : ithmb_formats()) require(ithmb_pixel_format(ithmb_pixel_format_name(format.pixel_format)) == format.pixel_format, "Pixel format name roundtrip wrong");
    rejects([&] { ithmb_pixel_format("UNKNOWN"); }, "Unknown pixel format guessed");
    rejects([&] { ithmb_formats(static_cast<IthmbFormatProfile>(99)); }, "Unknown profile accepted");
    // Use an actual aligned Nano format through the full metadata/raster path.
    // Two genuine frames share one shard; the second is addressed by MHNI offset.
    const auto nano_aligned = *ithmb_format(1016, IthmbFormatProfile::nano_7g_cover);
    const auto aligned_layout = ithmb_raster_layout(nano_aligned);
    Bytes source(nano_aligned.width * nano_aligned.height * 3);
    for (std::size_t i = 0; i < source.size(); ++i) source[i] = static_cast<std::uint8_t>((i * 17 + i / 31) & 255);
    auto shard = encode_ithmb_pixels(Bytes(source.size()), aligned_layout);
    const auto second_frame = encode_ithmb_pixels(source, aligned_layout);
    const auto second_offset = shard.size(); shard.insert(shard.end(), second_frame.begin(), second_frame.end());
    ArtworkThumbnail reference; reference.format_id = nano_aligned.format_id;
    reference.width = static_cast<std::uint16_t>(nano_aligned.width); reference.height = static_cast<std::uint16_t>(nano_aligned.height);
    reference.horizontal_padding = 1; reference.filename = ":F1016_1.ithmb";
    reference.offset = static_cast<std::uint32_t>(second_offset); reference.size = reference.size_2 = static_cast<std::uint32_t>(second_frame.size());
    ArtworkCatalog metadata; metadata.next_image_id = 65;
    metadata.images.push_back({64, static_cast<std::uint32_t>(source.size()), 0xabcdef0123456789ULL, {reference}});
    metadata.file_formats.push_back({nano_aligned.format_id, reference.size});
    const auto serialized = write_artwork_database(make_artwork_database(metadata));
    const auto recovered = artwork_catalog(read_artwork_database(serialized));
    const auto& thumb = recovered.images[0].thumbnails[0];
    require(thumb.offset == second_offset && thumb.horizontal_padding == 1 && thumb.size == second_frame.size(), "Raster/ArtworkDB geometry changed");
    const auto view = ithmb_frame_bytes(shard, thumb.offset, thumb.size);
    require(decode_ithmb_pixels(view, aligned_layout) == decode_ithmb_pixels(second_frame, aligned_layout), "Wrong frame resolved through ArtworkDB");
    std::stop_source stop; stop.request_stop();
    for (const auto encode : {false, true}) {
        try {
            if (encode) encode_ithmb_pixels(primary, le, stop.get_token()); else decode_ithmb_pixels(Bytes(8), le, stop.get_token());
            throw std::runtime_error("ITHMB cancellation ignored");
        } catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong ITHMB cancellation status"); }
    }
}
}
int main() {
    try { checks(); std::cout << "Validated ITHMB golden vectors, exhaustive packed pixels, rotation, padding, YUV, profiles, bounds and cancellation\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
