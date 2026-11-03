// SPDX-License-Identifier: MIT
#pragma once
#include "database.hpp"
#include <stop_token>

namespace deintunes::ipod {
struct DecodedDatabase {
    std::vector<std::uint8_t> bytes;
    bool source_was_compressed;
};
// Decode an actual iTunesDB/iTunesCDB envelope into an indexable in-memory
// snapshot. Compressed headers are normalized to flag 1, cdb_flag 0 and actual
// uncompressed length; other bytes survive. Old signature bytes are source
// metadata, NOT a valid signature of the normalized snapshot. Strictly rejects
// flag mismatches, truncation, bad Adler checksums and bytes after zlib EOF.
DecodedDatabase decode_itunes_database(std::span<const std::uint8_t> source,
    std::uintmax_t max_bytes = 512ULL * 1024 * 1024, std::stop_token stop = {});
// Validate an uncompressed snapshot, compress payload with zlib (level 1 default)
// and set actual on-disk length and flags. Draft ONLY: sign AFTER compression.
// No source mutation, file I/O, signature finalization or device activation.
std::vector<std::uint8_t> encode_itunescdb(std::span<const std::uint8_t> source,
    int level = 1, std::uintmax_t max_bytes = 512ULL * 1024 * 1024, std::stop_token stop = {});
} // namespace deintunes::ipod
