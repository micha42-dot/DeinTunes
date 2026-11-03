// SPDX-License-Identifier: MIT
#pragma once
#include "database_rewrite.hpp"
#include <variant>

namespace deintunes::ipod {
struct ExistingDatabaseRecord { std::size_t source_offset; };
// Owned bytes are validated as one complete record of the target list's type.
using DatabaseListRecord = std::variant<ExistingDatabaseRecord, std::vector<std::uint8_t>>;
struct DatabaseListEdit {
    std::size_t dataset_source_offset;
    std::vector<DatabaseListRecord> records; // explicit complete result, including order
};
struct DatabaseRebuildLimits {
    std::uintmax_t source_bytes = 512ULL * 1024 * 1024;
    std::uintmax_t output_bytes = 512ULL * 1024 * 1024;
    std::size_t records = 100000, datasets = 1024;
};
struct DatabaseListDelta {
    std::size_t dataset_source_offset;
    std::uint32_t dataset_type;
    std::size_t source_count, result_count, inserted_records;
    std::vector<std::size_t> removed_source_offsets;
};
struct DatabaseListRebuild {
    DatabaseRecordRewrite draft;
    std::vector<DatabaseListDelta> lists;
};
// Compose records in existing, known lists; do not create/drop datasets.
// Source references must belong to that exact dataset and occur at most once.
// Untouched datasets, extended headers and retained records stay byte-identical.
// Removal deltas describe structural record removal, not user authorization.
// This is a format-level in-memory draft: callers must separately repair track
// references, master/smart playlists, album/artist/artwork indexes, compression
// and signatures, then validate a device-bound plan before any activation.
// No file I/O, implicit cleanup, device writes or deletion consent is performed.
DatabaseListRebuild rebuild_database_lists(std::span<const std::uint8_t> source,
    std::span<const DatabaseListEdit> edits, DatabaseRebuildLimits limits = {}, std::stop_token stop = {});
}
