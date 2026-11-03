// SPDX-License-Identifier: MIT
#pragma once
#include "database.hpp"
#include <memory>
#include <string_view>
#include <variant>

namespace deintunes::ipod {
struct ByteRange { std::size_t offset; std::size_t length; };
// Raw on-device units: timestamps are not yet converted to Unix/device time,
// sample rates at sample_rate_1 retain their 16.16 representation.
using HeaderValue = std::variant<std::uint64_t, std::int64_t, float, ByteRange>;
struct HeaderField { std::string_view name; HeaderValue value; };

struct MetadataObject {
    RecordIndex chunk;
    std::optional<std::uint32_t> type;
    std::optional<std::string> text; // decoded UTF-8; null for opaque objects
};
struct MediaRecord {
    RecordIndex chunk;
    std::vector<MetadataObject> metadata;
    ByteRange trailing_bytes;
};
struct PlaylistEntry {
    MediaRecord record;
};
struct PlaylistRecord {
    MediaRecord record;
    std::uint32_t dataset_type; // 2, 3 and 5 intentionally remain distinct
    std::vector<PlaylistEntry> entries;
};

class DatabaseContent {
public:
    explicit DatabaseContent(std::vector<std::uint8_t> source, std::stop_token stop = {});
    DatabaseIndex index;
    std::vector<MediaRecord> tracks, albums, artists;
    std::vector<PlaylistRecord> playlists;
    std::span<const std::uint8_t> bytes(ByteRange range) const;
    std::span<const std::uint8_t> bytes() const noexcept { return *source_; }
    // Header fields are decoded on demand, avoiding hundreds of allocations
    // per track when the UI only needs a few columns.
    std::vector<HeaderField> fields(const RecordIndex& record) const;
    std::optional<HeaderValue> field(const RecordIndex& record, std::string_view name) const;
private:
    std::shared_ptr<const std::vector<std::uint8_t>> source_;
};

DatabaseContent read_database(std::vector<std::uint8_t> source, std::stop_token stop = {});
DatabaseContent read_database_file(const std::filesystem::path& file,
                                  std::uintmax_t max_bytes = 512ULL * 1024 * 1024);
} // namespace deintunes::ipod
