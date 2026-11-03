// SPDX-License-Identifier: MIT
// Format reference: retained iOpenPod parser/writer (native/LICENSE-iOpenPod).
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <vector>

namespace deintunes::ipod {

enum class DatabaseErrorCode { truncated, invalid_header, invalid_length, invalid_count,
                               unexpected_chunk, compressed_unsupported, io, too_large, cancelled };

class DatabaseError final : public std::runtime_error {
public:
    DatabaseError(DatabaseErrorCode code, std::size_t offset, const std::string& message);
    DatabaseErrorCode code() const noexcept { return code_; }
    std::size_t offset() const noexcept { return offset_; }
private:
    DatabaseErrorCode code_;
    std::size_t offset_;
};

// Offsets refer to the caller's input, which is never modified. A list's
// third word is a child count, not a byte length; keep those types separate.
struct RecordIndex {
    std::string magic;
    std::size_t offset;
    std::uint32_t header_length;
    std::uint32_t total_length;
};

struct DatasetIndex {
    RecordIndex chunk;
    std::uint32_t type;
    std::optional<std::string> list_magic;
    std::vector<RecordIndex> records;
};

struct DatabaseIndex {
    std::uint32_t header_length;
    std::uint32_t total_length;
    std::uint32_t compression_flag;
    std::uint32_t version;
    std::uint64_t database_id;
    std::uint16_t platform;
    std::optional<std::uint16_t> hashing_scheme;
    std::vector<DatasetIndex> datasets;
};

// This first migration slice validates the uncompressed container hierarchy,
// not track metadata, smart rules, artwork, signatures or write readiness.
DatabaseIndex index_database(std::span<const std::uint8_t> bytes, std::stop_token stop = {});
DatabaseIndex index_database_file(const std::filesystem::path& file,
                                 std::uintmax_t max_bytes = 512ULL * 1024 * 1024);

} // namespace deintunes::ipod
