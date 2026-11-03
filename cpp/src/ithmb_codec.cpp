// SPDX-License-Identifier: MIT
// Format reference: retained iOpenPod artworkdb_writer/ithmb_codecs.py,
// device/artwork_presets.py and native/LICENSE-iOpenPod.
#include "deintunes/ipod/ithmb_codec.hpp"
#include "generated_ithmb_formats.hpp"
#include <algorithm>
#include <array>

namespace deintunes::ipod {
namespace {
constexpr std::size_t max_pixels = 16 * 1024 * 1024;
constexpr std::array<std::string_view, 9> names{
    "RGB565_LE", "RGB565_BE", "RGB565_BE_90", "RGB555_LE", "RGB555_BE", "REC_RGB555_LE", "UYVY", "I420_LE", "JPEG"};
void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "ITHMB conversion cancelled");
}
[[noreturn]] void invalid(std::string_view message) {
    throw DatabaseError(DatabaseErrorCode::invalid_header, 0, std::string(message));
}
struct Geometry { std::size_t width, height, stride, rows, rgb_size, frame_size; bool rotated, planar; };
Geometry geometry(const IthmbRasterLayout& layout) {
    if (!ithmb_pixel_codec_supported(layout.pixel_format)) invalid("ITHMB pixel codec is not implemented for this format");
    if (!layout.width || !layout.height) invalid("ITHMB dimensions must be positive");
    const auto w = static_cast<std::uint64_t>(layout.width), h = static_cast<std::uint64_t>(layout.height);
    const bool rotated = layout.pixel_format == IthmbPixelFormat::rgb565_be_90;
    const auto row_width = rotated ? h : w;
    const auto stride = layout.stride_pixels ? layout.stride_pixels : row_width;
    const auto rows = (rotated ? w : h) + layout.bottom_padding_rows;
    if (w > 65535 || h > 65535 || stride > 65535 || rows > 65535 || w * h > max_pixels || stride * rows > max_pixels)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "ITHMB raster budget exceeded");
    if (stride < row_width) invalid("ITHMB stride is smaller than the stored image width");
    const bool planar = layout.pixel_format == IthmbPixelFormat::i420_le;
    if (layout.pixel_format == IthmbPixelFormat::uyvy && ((w & 1) || (stride & 1))) invalid("UYVY requires even visible width and stride");
    if (planar && ((w & 1) || (h & 1) || stride != w || layout.bottom_padding_rows)) invalid("I420 requires even tightly packed dimensions");
    return {static_cast<std::size_t>(w), static_cast<std::size_t>(h), static_cast<std::size_t>(stride), static_cast<std::size_t>(rows),
            static_cast<std::size_t>(w * h * 3), static_cast<std::size_t>(planar ? w * h * 3 / 2 : stride * rows * 2), rotated, planar};
}
bool rgb555(IthmbPixelFormat format) {
    return format == IthmbPixelFormat::rgb555_le || format == IthmbPixelFormat::rgb555_be || format == IthmbPixelFormat::rec_rgb555_le;
}
bool big_endian(IthmbPixelFormat format) {
    return format == IthmbPixelFormat::rgb565_be || format == IthmbPixelFormat::rgb565_be_90 || format == IthmbPixelFormat::rgb555_be;
}
std::size_t packed_offset(const Geometry& g, std::size_t x, std::size_t y) {
    return (g.rotated ? x * g.stride + (g.height - 1 - y) : y * g.stride + x) * 2;
}
std::uint8_t clipped(float value) { return static_cast<std::uint8_t>(std::clamp(value, 0.0F, 255.0F)); }
struct Yuv { float u, v; std::uint8_t y; };
Yuv to_yuv(std::span<const std::uint8_t> rgb, std::size_t at) {
    const float r = rgb[at], g = rgb[at + 1], b = rgb[at + 2];
    // Keep NumPy float32 operation order. CMake disables FMA contraction for
    // this translation unit; combining operations changes truncation at edges.
    const float u = ((-0.148F * r - 0.291F * g) + 0.439F * b) + 128.0F;
    const float v = ((0.439F * r - 0.368F * g) - 0.071F * b) + 128.0F;
    const float y = ((0.257F * r + 0.504F * g) + 0.098F * b) + 16.0F;
    return {std::clamp(u, 0.0F, 255.0F), std::clamp(v, 0.0F, 255.0F), clipped(y)};
}
void from_yuv(std::vector<std::uint8_t>& rgb, std::size_t at, std::uint8_t y, std::uint8_t u, std::uint8_t v) {
    const float c = static_cast<float>(y) - 16.0F, d = static_cast<float>(u) - 128.0F, e = static_cast<float>(v) - 128.0F;
    rgb[at] = clipped((298.082F * c + 408.583F * e) / 256.0F);
    rgb[at + 1] = clipped(((298.082F * c - 100.291F * d) - 208.120F * e) / 256.0F);
    rgb[at + 2] = clipped((298.082F * c + 516.412F * d) / 256.0F);
}
} // namespace

IthmbPixelFormat ithmb_pixel_format(std::string_view name) {
    for (std::size_t i = 0; i < names.size(); ++i) if (names[i] == name) return static_cast<IthmbPixelFormat>(i);
    invalid("Unknown ITHMB pixel format");
}
std::string_view ithmb_pixel_format_name(IthmbPixelFormat format) {
    const auto index = static_cast<std::size_t>(format);
    if (index >= names.size()) invalid("Unknown ITHMB pixel format");
    return names[index];
}
bool ithmb_pixel_codec_supported(IthmbPixelFormat format) {
    (void)ithmb_pixel_format_name(format);
    return format != IthmbPixelFormat::jpeg;
}
std::span<const IthmbFormat> ithmb_formats(IthmbFormatProfile profile) {
    switch (profile) {
    case IthmbFormatProfile::global: return detail::ithmb_global_formats;
    case IthmbFormatProfile::nano_7g_cover: return detail::ithmb_nano_7g_overrides;
    }
    invalid("Unknown ITHMB format profile");
}
std::optional<IthmbFormat> ithmb_format(std::uint32_t id, IthmbFormatProfile profile) {
    for (const auto& format : ithmb_formats(profile)) if (format.format_id == id) return format;
    if (profile != IthmbFormatProfile::global)
        for (const auto& format : ithmb_formats()) if (format.format_id == id) return format;
    return {};
}
IthmbRasterLayout ithmb_raster_layout(const IthmbFormat& format) {
    (void)ithmb_pixel_format_name(format.pixel_format);
    const auto stride = (format.pixel_format == IthmbPixelFormat::jpeg || format.pixel_format == IthmbPixelFormat::i420_le)
        ? format.width : std::max(format.width, format.row_bytes / 2);
    // The reference encoder pads the already rotated image to this stride.
    const auto stored_width = format.pixel_format == IthmbPixelFormat::rgb565_be_90 ? format.height : format.width;
    return {format.pixel_format, format.width, format.height, std::max(stride, stored_width), 0};
}
std::size_t ithmb_frame_size(const IthmbRasterLayout& layout) { return geometry(layout).frame_size; }
std::vector<std::uint8_t> encode_ithmb_pixels(std::span<const std::uint8_t> rgb, const IthmbRasterLayout& layout, std::stop_token stop) {
    check(stop); const auto g = geometry(layout);
    if (rgb.size() != g.rgb_size) invalid("RGB input size does not match the ITHMB visible dimensions");
    std::vector<std::uint8_t> output(g.frame_size, 0);
    const auto format = layout.pixel_format;
    if (format == IthmbPixelFormat::uyvy) {
        for (std::size_t y = 0; y < g.height; ++y) {
            check(stop);
            for (std::size_t x = 0; x < g.width; x += 2) {
                const auto a = to_yuv(rgb, (y * g.width + x) * 3), b = to_yuv(rgb, (y * g.width + x + 1) * 3);
                const auto at = (y * g.stride + x) * 2;
                output[at] = clipped((a.u + b.u) * 0.5F); output[at + 1] = a.y;
                output[at + 2] = clipped((a.v + b.v) * 0.5F); output[at + 3] = b.y;
            }
        }
    } else if (g.planar) {
        const auto y_size = g.width * g.height, uv_size = y_size / 4;
        for (std::size_t y = 0; y < g.height; y += 2) {
            check(stop);
            for (std::size_t x = 0; x < g.width; x += 2) {
                const auto a = to_yuv(rgb, (y * g.width + x) * 3), b = to_yuv(rgb, (y * g.width + x + 1) * 3);
                const auto c = to_yuv(rgb, ((y + 1) * g.width + x) * 3), d = to_yuv(rgb, ((y + 1) * g.width + x + 1) * 3);
                output[y * g.width + x] = a.y; output[y * g.width + x + 1] = b.y;
                output[(y + 1) * g.width + x] = c.y; output[(y + 1) * g.width + x + 1] = d.y;
                const auto uv = y / 2 * (g.width / 2) + x / 2;
                output[y_size + uv] = clipped(((a.u + b.u) + c.u + d.u) * 0.25F);
                output[y_size + uv_size + uv] = clipped(((a.v + b.v) + c.v + d.v) * 0.25F);
            }
        }
    } else {
        const bool is555 = rgb555(format), be = big_endian(format);
        for (std::size_t y = 0; y < g.height; ++y) {
            check(stop);
            for (std::size_t x = 0; x < g.width; ++x) {
                const auto source = (y * g.width + x) * 3, at = packed_offset(g, x, y);
                const auto word = static_cast<std::uint16_t>((rgb[source] >> 3) << (is555 ? 10 : 11))
                    | static_cast<std::uint16_t>((rgb[source + 1] >> (is555 ? 3 : 2)) << 5) | (rgb[source + 2] >> 3);
                output[at + (be ? 1 : 0)] = static_cast<std::uint8_t>(word);
                output[at + (be ? 0 : 1)] = static_cast<std::uint8_t>(word >> 8);
            }
        }
    }
    check(stop); return output;
}
std::vector<std::uint8_t> decode_ithmb_pixels(std::span<const std::uint8_t> frame, const IthmbRasterLayout& layout, std::stop_token stop) {
    check(stop); const auto g = geometry(layout);
    if (frame.size() != g.frame_size) invalid("ITHMB frame size does not match its explicit layout");
    std::vector<std::uint8_t> rgb(g.rgb_size);
    const auto format = layout.pixel_format;
    const bool is555 = rgb555(format), be = big_endian(format);
    for (std::size_t y = 0; y < g.height; ++y) {
        check(stop);
        for (std::size_t x = 0; x < g.width; ++x) {
            const auto target = (y * g.width + x) * 3;
            if (format == IthmbPixelFormat::uyvy) {
                const auto at = (y * g.stride + (x & ~std::size_t{1})) * 2;
                from_yuv(rgb, target, frame[at + ((x & 1) ? 3 : 1)], frame[at], frame[at + 2]);
            } else if (g.planar) {
                const auto plane = g.width * g.height, uv = (y / 2) * (g.width / 2) + x / 2;
                from_yuv(rgb, target, frame[y * g.width + x], frame[plane + uv], frame[plane + plane / 4 + uv]);
            } else {
                const auto at = packed_offset(g, x, y);
                const auto word = static_cast<std::uint16_t>(frame[at + (be ? 1 : 0)]) | (static_cast<std::uint16_t>(frame[at + (be ? 0 : 1)]) << 8);
                const auto r = static_cast<std::uint8_t>((word >> (is555 ? 10 : 11)) & 31);
                const auto green = static_cast<std::uint8_t>((word >> 5) & (is555 ? 31 : 63));
                const auto b = static_cast<std::uint8_t>(word & 31);
                rgb[target] = static_cast<std::uint8_t>((r << 3) | (r >> 2));
                rgb[target + 1] = static_cast<std::uint8_t>(is555 ? (green << 3) | (green >> 2) : (green << 2) | (green >> 4));
                rgb[target + 2] = static_cast<std::uint8_t>((b << 3) | (b >> 2));
            }
        }
    }
    check(stop); return rgb;
}
std::span<const std::uint8_t> ithmb_frame_bytes(std::span<const std::uint8_t> file, std::uint64_t offset, std::uint64_t size) {
    if (offset > file.size() || size > file.size() - offset)
        throw DatabaseError(DatabaseErrorCode::truncated, static_cast<std::size_t>(std::min<std::uint64_t>(offset, file.size())), "ITHMB frame exceeds its file");
    return file.subspan(static_cast<std::size_t>(offset), static_cast<std::size_t>(size));
}
} // namespace deintunes::ipod
