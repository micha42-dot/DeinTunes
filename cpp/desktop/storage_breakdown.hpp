// SPDX-License-Identifier: MIT
// Byte breakdown of a classic iTunesDB and the read-only inspection of one
// truncatable field. Reference: application/database_storage.py — the chunk walk
// at :521-609, the accumulators at :416-518 and the field inspection at
// :144-244 — shown by gui/widgets/databaseStorageBrowser.py.
//
// The port stops before the reference's truncation (:247-306): nothing here
// writes a database. The "Inspect…" row control exists, it only lists what is
// stored.
#pragma once
#include <QString>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// One row of the breakdown tree (database_storage.py:28-48). `kind` is the
// reference's own vocabulary: "classic_database", "chunk_header",
// "mhod_group", "mhod", "unknown" and "error".
struct StorageBreakdownNode {
    QString label;
    quint64 bytes = 0;
    QString detail;
    QString kind;
    std::optional<std::uint32_t> mhod_type;
    std::vector<StorageBreakdownNode> children;

    // The first node with this label in the subtree, or null.
    const StorageBreakdownNode* find(const QString& wanted) const;
};

// database_storage.py:382-413 — walks the chunk tree of a logical iTunesDB and
// sums the bytes per container and per MHOD type. A file whose headers do not
// parse yields an "error" node instead of an exception; the walk never reads
// outside `data`. `physical_bytes` only feeds the detail line.
StorageBreakdownNode build_classic_storage_tree(std::span<const std::uint8_t> data,
                                               quint64 physical_bytes);

// database_storage.py:124-141 — the MHOD types the reference exposes as
// storage-saving controls.
bool is_truncatable_mhod_type(std::uint32_t mhod_type);

// itunesdb_shared/constants.py:121-135 and :154-212. An unknown chunk keeps its
// four letters; an unknown MHOD type becomes "MHOD <n>".
QString storage_chunk_label(std::string_view chunk_type);
QString storage_mhod_label(std::optional<std::uint32_t> mhod_type);

// One stored text value and the payload bytes it occupies.
struct StorageFieldValue {
    QString value;
    quint64 bytes = 0;
};

// database_storage.py:170-244 — every stored value of one truncatable field in
// file order. An untruncatable type returns nothing, like the reference raising
// for it; a database that does not parse returns nothing as well.
std::vector<StorageFieldValue> read_storage_field_values(std::span<const std::uint8_t> data,
                                                        std::uint32_t mhod_type);

} // namespace deintunes::desktop::qt
