// SPDX-License-Identifier: MIT
// Image adapter for the transfer path: decodes one embedded picture and scales
// it to the exact visible size of every requested device artwork format.
#pragma once
#include "deintunes/ipod/artwork_authoring.hpp"
#include <cstdint>
#include <span>
#include <string>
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

} // namespace deintunes::desktop::qt
