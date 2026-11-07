// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/ipod/database.hpp"

namespace deintunes::ipod::detail {
// A view of bytes that already exist (parsed chunks, buffers). A function that *produces*
// bytes returns std::vector<std::uint8_t> instead: `Bytes` over a local dies with it, and
// the compiler cannot tell the difference (§101).
using Bytes = std::span<const std::uint8_t>;
inline void require_range(Bytes bytes, std::size_t at, std::size_t length, std::size_t end) {
    if (end > bytes.size() || at > end || length > end - at)
        throw DatabaseError(DatabaseErrorCode::truncated, at, "Chunk exceeds its containing buffer");
}
template<class T> T read_le(Bytes bytes, std::size_t at) {
    require_range(bytes, at, sizeof(T), bytes.size());
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i)
        value |= static_cast<std::uint64_t>(bytes[at + i]) << (8 * i);
    return static_cast<T>(value);
}
inline std::string magic_at(Bytes bytes, std::size_t at) {
    require_range(bytes, at, 4, bytes.size());
    std::string magic;
    for (std::size_t i = 0; i < 4; ++i) {
        const auto ch = bytes[at + i];
        if (ch < 0x20 || ch > 0x7e)
            throw DatabaseError(DatabaseErrorCode::invalid_header, at, "Non-ASCII chunk magic");
        magic.push_back(static_cast<char>(ch));
    }
    return magic;
}
inline RecordIndex chunk_at(Bytes bytes, std::size_t at, std::size_t end, bool count_header = false) {
    require_range(bytes, at, 12, end);
    RecordIndex chunk{magic_at(bytes, at), at, read_le<std::uint32_t>(bytes, at + 4),
                      read_le<std::uint32_t>(bytes, at + 8)};
    if (chunk.header_length < 12)
        throw DatabaseError(DatabaseErrorCode::invalid_header, at + 4, "Header shorter than 12 bytes");
    require_range(bytes, at, chunk.header_length, end);
    if (!count_header) {
        if (chunk.total_length < chunk.header_length)
            throw DatabaseError(DatabaseErrorCode::invalid_length, at + 8, "Chunk shorter than its header");
        require_range(bytes, at, chunk.total_length, end);
    }
    return chunk;
}
inline void expect(const RecordIndex& record, const std::string& expected) {
    if (record.magic != expected)
        throw DatabaseError(DatabaseErrorCode::unexpected_chunk, record.offset, "Expected " + expected);
}
std::vector<std::uint8_t> load_database_bytes(const std::filesystem::path& file, std::uintmax_t max_bytes);
} // namespace deintunes::ipod::detail
