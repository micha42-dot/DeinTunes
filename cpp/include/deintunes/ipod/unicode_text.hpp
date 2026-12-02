// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <string_view>
namespace deintunes::ipod {
// Unicode 15 casefold only: no normalization or article stripping. Invalid
// UTF-8 is replaced. Distinct composed/decomposed strings remain distinct.
std::u32string fold_unicode_text(std::string_view utf8);
std::u32string fold_unicode_text(std::u32string_view scalars);
// CPython 3.12/Unicode 15 str.strip() whitespace, without case/normalization
// changes. Invalid UTF-8 is replaced; input limit 64 KiB.
std::string trim_unicode_whitespace(std::string_view utf8);
}
