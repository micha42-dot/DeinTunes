// SPDX-License-Identifier: MIT
// Device model identification from the SysInfo model string. Reference:
// retained iOpenPod device/lookup.py and device/models.py.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace deintunes::ipod {

// Normalises a SysInfo ModelNumStr value: "xA623" -> "MA623", "P9804" ->
// "M9804", "MC293" -> "MC293". Empty input stays empty; unknown shapes are
// upper-cased and truncated like the reference, never invented.
std::string canonical_model_number(std::string_view model_string);

struct DeviceModel {
    std::string model, family, generation, capacity, color;
};
// Exact model first, then the M-substituted variant, then a four-character
// prefix match in table order. Nullopt when nothing matches.
std::optional<DeviceModel> device_model(std::string_view model_number);

struct DeviceVideoProfile {
    std::uint32_t width, height, h264_level, video_kbps, audio_kbps;
};
// A verified subset of the model's H.264 Baseline playback capabilities.
std::optional<DeviceVideoProfile> device_video_profile(const DeviceModel& model);

// Cover-art format IDs a family/generation pair supports. Empty span when the
// pair is unknown or the device has no artwork at all.
std::span<const std::uint32_t> device_cover_art_formats(std::string_view family,
                                                        std::string_view generation);

} // namespace deintunes::ipod
