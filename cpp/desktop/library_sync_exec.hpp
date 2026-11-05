// SPDX-License-Identifier: MIT
// Applies an approved library sync review to the device. Reference:
// sync/sync_executor.py (remove first, then copy, then rewrite the database once)
// and sync_policy.py:178-186 (a manual import never inherits removals).
//
// The removals run through commit_removal(), the additions through the proven
// transfer controller (inspect → probe → stage → author → commit with one
// database write, backup included). Nothing here runs on the GUI thread.
#pragma once
#include "sync_review.hpp"
#include "deintunes/ipod/device_write.hpp"
#include <QString>
#include <QStringList>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <vector>

namespace deintunes::desktop::qt {

// What an approved review does on the device.
struct LibrarySyncActions {
    // Device rows of the removals and of the rows a replaced file leaves behind.
    std::vector<std::uint32_t> remove_track_ids;
    // PC files that are copied (new titles and replacements), input order.
    QStringList add_files;
    quint64 bytes_add = 0, bytes_remove = 0;
    bool empty() const noexcept {
        return remove_track_ids.empty() && add_files.isEmpty();
    }
};

// Only selected rows count. An UPDATE_FILE becomes a removal of the old device
// row plus a fresh copy of the PC file — the reference re-copies a changed file
// the same way. UPDATE_METADATA and the count actions are ignored until the tag
// writer exists.
LibrarySyncActions plan_library_sync_actions(const SyncReview& review);

// The transfer sources of the additions: the tags the file really carries, and
// the file name as the title when it carries none (the reference's
// unknown-metadata fallback). Technical facts are still measured by
// plan_transfer() from the file.
std::vector<ipod::TransferSource> library_sync_transfer_sources(const LibrarySyncActions& actions);

struct LibrarySyncRemovalResult {
    bool ok = false;
    std::size_t removed = 0;
    std::filesystem::path backup;
    QString error;
};

// Removes the given device rows in one guarded commit: the database is
// replaced first, the payload files follow (device_write.hpp). `now` is Unix
// seconds; the device's own time context is used when the caller has it.
LibrarySyncRemovalResult apply_library_sync_removals(
    const ipod::DeviceInfo& device, const ipod::DatabaseContent& database,
    const std::vector<std::uint32_t>& track_ids, std::int64_t now,
    const ipod::DeviceTimeContext& device_time, std::stop_token stop = {});

} // namespace deintunes::desktop::qt