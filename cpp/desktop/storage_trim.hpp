// SPDX-License-Identifier: MIT
// Shortening one optional track field so a database that is too large for the
// device can still be written. Reference: application/database_storage.py:247-299
// (truncate_track_mhod_values, _truncate_text_to_bytes) as driven by
// application/jobs.py:2856-2930 (DatabaseStorageTrimWorker).
//
// The port plans against the parsed catalogue and names the record it will
// rewrite. Nothing here writes a device or the host database.
#pragma once
#include "deintunes/ipod/metadata.hpp"
#include "storage_breakdown.hpp"
#include <QString>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace deintunes::desktop::qt {

// database_storage.py:284-299 — the longest prefix whose UTF-16LE payload fits
// `max_bytes`. A surrogate pair is never split, so the prefix still decodes.
QString truncate_utf16_to_bytes(const QString& text, std::size_t max_bytes);

struct StorageTrimChange {
    ipod::RecordIndex record; // the track the field belongs to
    QString before;
    QString after; // empty: the field disappears entirely
    // MHOD 10 (lyrics) also carries a header flag that has to follow the text
    // (database_storage.py:268-279).
    bool clears_lyrics_flag = false;
};

struct StorageTrimPlan {
    std::uint32_t mhod_type = 0;
    std::size_t max_bytes = 0;
    std::vector<StorageTrimChange> changes;
    // MHOD bytes of that field across the catalogue, before and after.
    quint64 bytes_before = 0;
    quint64 bytes_after = 0;
    bool empty() const noexcept { return changes.empty(); }
    std::size_t count() const noexcept { return changes.size(); }
};

// Every value of one truncatable field that a limit of `max_bytes` would
// shorten, plus the tracks whose lyrics flag only needs clearing.
StorageTrimPlan plan_storage_trim(const ipod::DatabaseContent& database,
                                  std::uint32_t mhod_type, std::size_t max_bytes);

struct StorageTrimDraft {
    std::vector<std::uint8_t> bytes;
    bool content_changed = false;
    std::size_t rewritten_records = 0;
};

// Writes the plan as one database draft; the source stays untouched.
StorageTrimDraft apply_storage_trim(const ipod::DatabaseContent& database,
                                    const StorageTrimPlan& plan);

} // namespace deintunes::desktop::qt
