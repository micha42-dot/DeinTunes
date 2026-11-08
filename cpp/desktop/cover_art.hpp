// SPDX-License-Identifier: MIT
// Image adapter for the transfer path: decodes one embedded picture and scales
// it to the exact visible size of every requested device artwork format.
#pragma once
#include "deintunes/ipod/artwork_authoring.hpp"
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

struct CoverTargets {
    std::vector<ipod::CoverArtTarget> targets;
    std::string error; // empty when at least one target was produced
};

// Stretches the picture to each format's visible size, matching the retained
// writer (non-square art is stretched, never letterboxed). Formats without a
// native codec and undecodable input only produce `error`, never guessed data.
CoverTargets make_cover_targets(std::span<const std::uint8_t> image,
                                std::span<const std::uint32_t> format_ids);

// Product illustration for the sidebar device card. Maps a model string such
// as "iPod classic (6th Gen)" or "iPod Nano 2nd Gen" (reference
// native/src/iopenpod/device/images.py, default colour: silver then white) to
// its asset file name (Nano/Classic/Mini/Shuffle generations, full-size iPods
// included). Unknown, empty or asset-free input maps to "iPodGeneric.png",
// the placeholder the sidebar keeps painted when the asset file is missing.
std::string ipod_model_image_name(std::string_view model);

} // namespace deintunes::desktop::qt
