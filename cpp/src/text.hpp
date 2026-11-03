// SPDX-License-Identifier: MIT
#pragma once
#include "binary.hpp"
#include <string_view>
namespace deintunes::ipod::detail {
std::string decode_text(Bytes bytes, bool utf8);
void utf8_append(std::string& text, std::uint32_t cp);
std::vector<std::uint8_t> encode_utf16be(std::string_view text);
}
