// SPDX-License-Identifier: MIT
#include "deintunes/ipod/library_index.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "generated_unicode.hpp"
#include "text.hpp"
#include <algorithm>
#include <iterator>

namespace deintunes::ipod {
namespace {
using namespace detail;
template<class T, std::size_t N> const T* lookup(const T (&table)[N], std::uint32_t cp) {
    const auto found = std::lower_bound(std::begin(table), std::end(table), cp,
        [](const auto& value, auto key) { return value.cp < key; });
    return found != std::end(table) && found->cp == cp ? found : nullptr;
}
template<std::size_t N> bool contains(const UnicodeRange (&table)[N], std::uint32_t cp) {
    const auto found = std::upper_bound(std::begin(table), std::end(table), cp,
        [](auto key, const auto& value) { return key < value.first; });
    return found != std::begin(table) && cp <= (found - 1)->last;
}
std::uint32_t combining_class(char32_t cp) {
    const auto value = lookup(combining_values, cp); return value ? value->value : 0;
}
std::u32string scalars(std::string_view utf8) {
    const auto text = decode_text(Bytes{reinterpret_cast<const std::uint8_t*>(utf8.data()), utf8.size()}, true);
    std::u32string result;
    result.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        const auto lead = static_cast<std::uint8_t>(text[at++]);
        std::uint32_t cp = lead; unsigned extra = 0;
        if (lead >= 0xf0) { cp &= 7; extra = 3; }
        else if (lead >= 0xe0) { cp &= 15; extra = 2; }
        else if (lead >= 0xc0) { cp &= 31; extra = 1; }
        while (extra--) cp = (cp << 6) | (static_cast<std::uint8_t>(text[at++]) & 63);
        result.push_back(static_cast<char32_t>(cp));
    }
    return result;
}
std::uint16_t jump_letter(std::u32string_view text) {
    for (const auto cp : text) {
        if (!contains(alnum_ranges, cp)) continue;
        if (contains(digit_ranges, cp)) return '0';
        const auto mapped = lookup(upper_first_values, cp);
        const auto upper = mapped ? mapped->value : static_cast<std::uint32_t>(cp);
        if (upper <= 0xffff) return static_cast<std::uint16_t>(upper);
    }
    return '0';
}
std::size_t article_length(std::u32string_view text) {
    const auto lower = [](char32_t cp) { return cp >= U'A' && cp <= U'Z' ? cp + 32 : cp; };
    for (const std::u32string_view article : {U"the ", U"a ", U"an "}) {
        if (text.size() < article.size()) continue;
        bool match = true;
        for (std::size_t i = 0; i < article.size(); ++i) match &= lower(text[i]) == article[i];
        if (match) return article.size();
    }
    return 0;
}
} // namespace
std::u32string fold_unicode_text(std::u32string_view input) {
    if (input.size() > 262144) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Unicode casefold exceeds scalar limit");
    std::u32string result;
    result.reserve(input.size());
    for (const auto cp : input) {
        if (const auto mapping = lookup(casefold_mappings, cp)) {
            if (mapping->length > 262144 - result.size())
                throw DatabaseError(DatabaseErrorCode::too_large, 0, "Unicode casefold exceeds scalar limit");
            result.append(casefold_pool + mapping->offset, mapping->length);
        } else {
            if (result.size() >= 262144) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Unicode casefold exceeds scalar limit");
            result.push_back(cp);
        }
    }
    return result;
}
std::u32string fold_unicode_text(std::string_view utf8) {
    if (utf8.size() > 65536) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Casefold input exceeds 64 KiB");
    return fold_unicode_text(scalars(utf8));
}
std::string trim_unicode_whitespace(std::string_view utf8) {
    if (utf8.size() > 65536) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Trim input exceeds 64 KiB");
    const auto input = scalars(utf8);
    std::size_t first = 0, last = input.size();
    while (first < last && contains(whitespace_ranges, input[first])) ++first;
    while (last > first && contains(whitespace_ranges, input[last - 1])) --last;
    std::string result;
    for (auto i = first; i < last; ++i) utf8_append(result, static_cast<std::uint32_t>(input[i]));
    return result;
}
LibraryTextKey make_library_text_key(std::string_view utf8) {
    if (utf8.size() > 65536) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Library sort text exceeds 64 KiB");
    const auto input = scalars(utf8);
    LibraryTextKey result{{}, jump_letter(input)};
    std::u32string decomposed;
    decomposed.reserve(input.size());
    std::size_t segment = 0;
    const auto reorder = [&] {
        std::stable_sort(decomposed.begin() + static_cast<std::ptrdiff_t>(segment), decomposed.end(),
            [](auto left, auto right) { return combining_class(left) < combining_class(right); });
    };
    const auto append = [&](char32_t cp) {
        if (decomposed.size() >= 262144) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Library sort key exceeds scalar limit");
        if (combining_class(cp) == 0) { reorder(); decomposed.push_back(cp); segment = decomposed.size(); }
        else decomposed.push_back(cp);
    };
    for (std::size_t at = article_length(input); at < input.size(); ++at) {
        const auto cp = input[at];
        if (cp >= 0xac00 && cp <= 0xd7a3) {
            const auto offset = cp - 0xac00;
            append(0x1100 + offset / 588); append(0x1161 + (offset % 588) / 28);
            if (offset % 28) append(0x11a7 + offset % 28);
        } else if (const auto mapping = lookup(nfkd_mappings, cp)) {
            for (std::size_t i = 0; i < mapping->length; ++i) append(nfkd_pool[mapping->offset + i]);
        } else append(cp);
    }
    reorder();
    result.sort_key = fold_unicode_text(decomposed);
    return result;
}
} // namespace deintunes::ipod
