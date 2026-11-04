// SPDX-License-Identifier: MIT
// Image adapter for the transfer path. Reference behaviour: the retained writer
// stretches the picture to the format size instead of letterboxing it.
#include "cover_art.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <QImage>
#include <cstring>

namespace deintunes::desktop::qt {
namespace {
// QImage pads every row; the core wants tightly packed RGB888.
std::vector<std::uint8_t> pack_rgb(const QImage& image) {
    const auto row_bytes = static_cast<std::size_t>(image.width()) * 3;
    std::vector<std::uint8_t> pixels(row_bytes * static_cast<std::size_t>(image.height()));
    for (int row = 0; row < image.height(); ++row)
        std::memcpy(pixels.data() + static_cast<std::size_t>(row) * row_bytes,
                    image.constScanLine(row), row_bytes);
    return pixels;
}
} // namespace

CoverTargets make_cover_targets(std::span<const std::uint8_t> image,
                                std::span<const std::uint32_t> format_ids) {
    CoverTargets result;
    if (image.empty()) {
        result.error = "Die Datei enthält kein Cover.";
        return result;
    }
    if (format_ids.empty()) {
        result.error = "Für dieses Gerät sind keine Cover-Formate bekannt.";
        return result;
    }
    const QImage decoded = QImage::fromData(image.data(), static_cast<int>(image.size()));
    if (decoded.isNull()) {
        result.error = "Das eingebettete Cover konnte nicht dekodiert werden.";
        return result;
    }
    const QImage source = decoded.convertToFormat(QImage::Format_RGB888);
    for (const auto id : format_ids) {
        const auto format = ipod::ithmb_format(id);
        // JPEG and other non-raster formats have no native encoder here.
        if (!format || !ipod::ithmb_pixel_codec_supported(format->pixel_format)) continue;
        const auto layout = ipod::ithmb_raster_layout(*format);
        if (!layout.width || !layout.height) continue;
        const QImage scaled = source
                                  .scaled(static_cast<int>(layout.width), static_cast<int>(layout.height),
                                          Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                  .convertToFormat(QImage::Format_RGB888);
        ipod::CoverArtTarget target;
        target.format_id = id;
        target.rgb = pack_rgb(scaled);
        result.targets.push_back(std::move(target));
    }
    if (result.targets.empty()) result.error = "Kein Cover-Format dieses Geräts wird unterstützt.";
    return result;
}

} // namespace deintunes::desktop::qt
