// SPDX-License-Identifier: MIT
#pragma once
#include "database.hpp"
#include <array>
#include <string_view>

namespace deintunes::ipod {
struct TextMetadataOptions {
    std::uint32_t header_unknown_16 = 0, header_unknown_20 = 0;
    std::uint32_t string_unknown_32 = 1, string_unknown_36 = 0;
};
// Empty text produces no MHOD. Input is UTF-8 (invalid byte sequences are
// replaced like Python's bytes input). Text budgets do not split a code point.
std::vector<std::uint8_t> write_mhod_text(std::uint32_t type, std::string_view utf8,
                                       TextMetadataOptions options = {});
std::vector<std::uint8_t> write_mhod_url(std::uint32_t type, std::string_view utf8,
                                      TextMetadataOptions options = {});

// Atom headers, unknown payloads and trailing bytes are preserved independently.
// Only sean/chap containers and name text are interpreted; other atoms stay opaque.
struct ChapterAtom {
    std::string type;
    std::vector<std::uint8_t> source_header, payload, trailing_bytes;
    std::vector<ChapterAtom> children;
    std::optional<std::uint32_t> start_ms;
    std::optional<std::string> text;
};
struct ChapterDocument {
    std::vector<std::uint8_t> source_header;
    std::array<std::uint32_t, 3> preamble{};
    ChapterAtom root;
    std::vector<std::uint8_t> trailing_bytes;
};
struct Chapter { std::uint32_t start_ms; std::string title; };

ChapterDocument read_chapter_data(std::span<const std::uint8_t> mhod);
std::vector<std::uint8_t> write_chapter_data(const ChapterDocument& document);
// Canonical new chapter data, with the same bytes as the retained Python writer.
// Empty chapters produce no MHOD. At most 500 chapters may be authored at once.
std::vector<std::uint8_t> write_chapter_data(std::span<const Chapter> chapters,
                                           std::array<std::uint32_t, 3> preamble = {});
// SQLite Extras.itdb uses the same body without its enclosing MHOD header.
ChapterDocument read_chapter_blob(std::span<const std::uint8_t> blob);
std::vector<std::uint8_t> write_chapter_blob(const ChapterDocument& document);
} // namespace deintunes::ipod
