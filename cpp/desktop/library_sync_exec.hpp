// SPDX-License-Identifier: MIT
// Translates a reviewed library sync into additions and removals for the worker.
#pragma once
#include "sync_review.hpp"
#include "deintunes/ipod/media_transfer.hpp"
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
    // Parallel to add_files for a reviewed sync. A zero is an independent
    // addition, otherwise the removal belongs to this particular update.
    std::vector<std::uint32_t> update_track_ids;
    bool empty() const noexcept {
        return remove_track_ids.empty() && add_files.isEmpty();
    }
};

// Only selected rows count. An UPDATE_FILE becomes a removal of the old device
// row plus a fresh copy of the PC file — the reference re-copies a changed file
// the same way. UPDATE_METADATA and the count actions are ignored until the tag
// writer exists.
LibrarySyncActions plan_library_sync_actions(const SyncReview& review);

// The preview and the actual copy must agree about the device media type.
ipod::MediaKind library_sync_media_kind(const QString& file, const ipod::MediaFileTags& tags);

// The transfer sources of the additions: the tags the file really carries, and
// the file name as the title when it carries none (the reference's
// unknown-metadata fallback). Technical facts are still measured by
// plan_transfer() from the file.
std::vector<ipod::TransferSource> library_sync_transfer_sources(const LibrarySyncActions& actions);

} // namespace deintunes::desktop::qt
