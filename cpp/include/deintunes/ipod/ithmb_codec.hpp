// SPDX-License-Identifier: MIT
#pragma once
#include "database.hpp"
#include <stop_token>
#include <string_view>

namespace deintunes::ipod {
enum class IthmbPixelFormat { rgb565_le, rgb565_be, rgb565_be_90, rgb555_le, rgb555_be, rec_rgb555_le, uyvy, i420_le, jpeg };
IthmbPixelFormat ithmb_pixel_format(std::string_view name);
std::string_view ithmb_pixel_format_name(IthmbPixelFormat format);
bool ithmb_pixel_codec_supported(IthmbPixelFormat format);

struct IthmbFormat {
    std::uint32_t format_id, width, height, row_bytes;
    IthmbPixelFormat pixel_format;
    std::string_view role, description;
};
enum class IthmbFormatProfile { global, nano_7g_cover };
// No device-family guessing: the caller selects an identified device profile.
// The Nano override list contains four entries; other IDs use the global table.
std::span<const IthmbFormat> ithmb_formats(IthmbFormatProfile profile = IthmbFormatProfile::global);
std::optional<IthmbFormat> ithmb_format(std::uint32_t id, IthmbFormatProfile profile = IthmbFormatProfile::global);

struct IthmbRasterLayout {
    constexpr IthmbRasterLayout(IthmbPixelFormat format, std::uint32_t visible_width, std::uint32_t visible_height,
                               std::uint32_t stride = 0, std::uint32_t bottom_padding = 0)
        : pixel_format(format), width(visible_width), height(visible_height), stride_pixels(stride), bottom_padding_rows(bottom_padding) {}
    IthmbPixelFormat pixel_format;
    std::uint32_t width, height;
    // Stored pixels per row, after rotation. Zero means tightly packed.
    std::uint32_t stride_pixels = 0, bottom_padding_rows = 0;
};
// Uses the reference table's row_bytes, including rotated-format padding.
IthmbRasterLayout ithmb_raster_layout(const IthmbFormat& format);
std::size_t ithmb_frame_size(const IthmbRasterLayout& layout);

// Pure raster codecs. RGB input/output is tightly packed RGB888 at the exact
// visible size. Resizing and JPEG/PNG file decoding belong to the image loader.
// Odd YUV dimensions, unknown codecs, incomplete or oversized frames fail.
// Decoding consumes exactly one frame; slice a shard explicitly via frame_bytes.
std::vector<std::uint8_t> encode_ithmb_pixels(std::span<const std::uint8_t> rgb,
                                           const IthmbRasterLayout& layout, std::stop_token stop = {});
std::vector<std::uint8_t> decode_ithmb_pixels(std::span<const std::uint8_t> frame,
                                           const IthmbRasterLayout& layout, std::stop_token stop = {});
std::span<const std::uint8_t> ithmb_frame_bytes(std::span<const std::uint8_t> file,
                                             std::uint64_t offset, std::uint64_t size);
} // namespace deintunes::ipod
