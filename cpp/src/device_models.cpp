// SPDX-License-Identifier: MIT
// Device model tables and lookup. Generated rows live in
// generated_device_models.hpp; this file holds the reference lookup rules.
#include "deintunes/ipod/device_models.hpp"
#include "generated_device_models.hpp"
#include <algorithm>
#include <cctype>

namespace deintunes::ipod {
namespace {
void upper_in_place(std::string& text) {
    for (auto& ch : text) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
}
// Matches ^M[A-Z]?\d{3,4} at the start of already upper-cased text.
bool model_pattern(std::string_view text, std::string& out) {
    if (text.size() < 4 || text[0] != 'M') return false;
    std::size_t at = 1;
    if (at < text.size() && text[at] >= 'A' && text[at] <= 'Z') ++at;
    std::size_t digits = 0;
    while (at + digits < text.size() && text[at + digits] >= '0' && text[at + digits] <= '9') ++digits;
    if (digits < 3 || digits > 4) return false;
    out.assign(text.substr(0, at + digits));
    return true;
}
DeviceModel convert(const detail::DeviceModelRow& row) {
    return {std::string(row.model), std::string(row.family), std::string(row.generation),
            std::string(row.capacity), std::string(row.color)};
}
} // namespace

std::string canonical_model_number(std::string_view model_string) {
    if (model_string.empty()) return {};
    std::string value(model_string);
    if (value.front() == 'x') value[0] = 'M';
    std::string upper = value;
    upper_in_place(upper);
    std::string matched;
    if (model_pattern(upper, matched)) return matched;
    if (value.size() > 1) {
        std::string alternative = "M" + value.substr(1);
        upper_in_place(alternative);
        if (model_pattern(alternative, matched)) return matched;
    }
    return upper.size() >= 5 ? upper.substr(0, 5) : upper;
}

std::optional<DeviceModel> device_model(std::string_view model_number) {
    if (model_number.empty()) return std::nullopt;
    for (const auto& row : detail::device_models)
        if (row.model == model_number) return convert(row);
    if (model_number.front() != 'M' && model_number.size() > 1) {
        std::string alternative = "M" + std::string(model_number.substr(1));
        for (const auto& row : detail::device_models)
            if (row.model == alternative) return convert(row);
    }
    // The reference compares the input against each row's four-character
    // prefix in table order; the first hit wins.
    for (const auto& row : detail::device_models) {
        const auto prefix = row.model.substr(0, 4);
        if (model_number.size() >= prefix.size() && model_number.starts_with(prefix)) return convert(row);
    }
    return std::nullopt;
}

std::optional<DeviceVideoProfile> device_video_profile(const DeviceModel& model) {
    // Apple's 5th generation specs include the original 320×240 Baseline profile.
    // Use it on both revisions, including units with older firmware.
    if (model.family == "iPod" && (model.generation == "5th Gen" || model.generation == "5.5th Gen"))
        return DeviceVideoProfile{320, 240, 13, 768, 160};
    // The Low-Complexity profile is common to the Classic and video-capable nanos.
    if ((model.family == "iPod Classic" && (model.generation == "6th Gen" ||
            model.generation == "6.5th Gen" || model.generation == "7th Gen")) ||
        (model.family == "iPod Nano" && (model.generation == "3rd Gen" ||
            model.generation == "4th Gen" || model.generation == "5th Gen")))
        return DeviceVideoProfile{640, 480, 30, 1500, 160};
    if (model.family == "iPod Nano" && model.generation == "7th Gen")
        return DeviceVideoProfile{720, 576, 30, 2500, 256};
    return std::nullopt;
}

std::span<const std::uint32_t> device_cover_art_formats(std::string_view family,
                                                        std::string_view generation) {
    const auto formats_of = [](const detail::DeviceArtworkRow& row) {
        if (!row.supports_artwork || row.count == 0) return std::span<const std::uint32_t>{};
        return std::span<const std::uint32_t>(detail::device_cover_format_ids + row.first, row.count);
    };
    for (const auto& row : detail::device_artwork_rows) {
        if (row.family == family && row.generation == generation) return formats_of(row);
    }
    // A family-only query is safe only when every generation agrees; an
    // ambiguous family yields nothing instead of a partial list.
    if (family.empty() || !generation.empty()) return {};
    std::span<const std::uint32_t> shared{};
    bool seen = false;
    for (const auto& row : detail::device_artwork_rows) {
        if (row.family != family) continue;
        const auto current = formats_of(row);
        if (!seen) {
            shared = current;
            seen = true;
            continue;
        }
        if (current.size() != shared.size() || !std::equal(current.begin(), current.end(), shared.begin()))
            return {};
    }
    return shared;
}

} // namespace deintunes::ipod
