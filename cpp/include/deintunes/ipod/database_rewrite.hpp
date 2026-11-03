// SPDX-License-Identifier: MIT
#pragma once
#include "database.hpp"

namespace deintunes::ipod {
struct RecordReplacement {
    std::size_t source_offset;
    std::vector<std::uint8_t> bytes;
};
struct DatabaseRecordRewrite {
    std::vector<std::uint8_t> bytes;
    bool content_changed;
    std::optional<std::uint16_t> source_hashing_scheme;
};
// Replace existing top-level records; never add/remove datasets or records.
// Offsets are checked against the immutable source, independent of edit order.
// Returns a draft in memory. A changed draft requires higher-level dependency
// rebuilding (library/smart/artwork indexes as applicable), validation and
// signing before any future device writer may activate it. Existing signatures
// are preserved as raw bytes, NOT asserted valid. This API performs no file I/O.
DatabaseRecordRewrite rewrite_database_records(
    std::span<const std::uint8_t> source, std::span<const RecordReplacement> replacements,
    std::uintmax_t max_bytes = 512ULL * 1024 * 1024);
} // namespace deintunes::ipod
