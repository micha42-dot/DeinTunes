// SPDX-License-Identifier: MIT
// Image adapter for the transfer path. Reference behaviour: the retained writer
// stretches the picture to the format size instead of letterboxing it.
#include "cover_art.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include <QImage>
#include <cctype>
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

// Reference: native/src/iopenpod/device/images.py (COLOR_MAP silver/white
// defaults, FAMILY_FALLBACK, GENERIC_IMAGE). The port maps the model string
// without shipping binary assets; the sidebar falls back to its painted
// placeholder when the asset file is missing.
std::string ipod_model_image_name(std::string_view model) {
    std::string lowered;
    lowered.reserve(model.size());
    for (char ch : model)
        lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    const auto has = [&](std::string_view needle) { return lowered.find(needle) != std::string::npos; };
    const bool nano = has("nano");
    const bool classic = has("classic");
    const bool mini = has("mini");
    const bool shuffle = has("shuffle");
    const bool fullsize = !nano && !classic && !mini && !shuffle && has("ipod");
    // Longest generation token first ("6.5th" before "6th", "5.5th" before "5th").
    const char* generation = "";
    if (has("5.5th") || has("5.5"))
        generation = "5.5th";
    else if (has("6.5th") || has("6.5"))
        generation = "6.5th";
    else if (has("1st"))
        generation = "1st";
    else if (has("2nd"))
        generation = "2nd";
    else if (has("3rd"))
        generation = "3rd";
    else if (has("4th"))
        generation = "4th";
    else if (has("5th"))
        generation = "5th";
    else if (has("6th"))
        generation = "6th";
    else if (has("7th"))
        generation = "7th";
    const std::string_view gen(generation);
    if (nano) {
        if (gen == "1st") return "iPod7-White.png";
        if (gen == "2nd") return "iPod9-Silver.png";
        if (gen == "3rd") return "iPod12-Silver.png";
        if (gen == "4th") return "iPod15-Silver.png";
        if (gen == "5th") return "iPod16-Silver.png";
        if (gen == "6th") return "iPod17-Silver.png";
        if (gen == "7th") return "iPod18A-Silver.png";
        return "iPod15-Silver.png";
    }
    if (classic) {
        if (gen == "6th") return "iPod11-Silver.png";
        if (gen == "6.5th") return "iPod11-Silver.png";
        if (gen == "7th") return "iPod11-Silver.png";
        return "iPod11-Silver.png";
    }
    if (mini) {
        if (gen == "1st") return "iPod3-Silver.png";
        if (gen == "2nd") return "iPod3-Silver.png";
        return "iPod3-Silver.png";
    }
    if (shuffle) {
        if (gen == "1st") return "iPod128.png";
        if (gen == "2nd") return "iPod130-Silver.png";
        if (gen == "3rd") return "iPod132-Silver.png";
        if (gen == "4th") return "iPod133D-Silver.png";
        return "iPod133D-Silver.png";
    }
    if (fullsize) {
        if (gen == "1st") return "iPod1.png";
        if (gen == "2nd") return "iPod1.png";
        if (gen == "3rd") return "iPod2.png";
        if (gen == "4th") return "iPod4-White.png";
        if (gen == "5th") return "iPod6-White.png";
        if (gen == "5.5th") return "iPod6-White.png";
        return "iPod4-White.png";
    }
    return "iPodGeneric.png";
}

} // namespace deintunes::desktop::qt
