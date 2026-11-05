// SPDX-License-Identifier: MIT
#pragma once
#include "database_references.hpp"
#include "device_time.hpp"
#include "metadata.hpp"
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace deintunes::ipod {
// One track that leaves the device: its identity and the file it owns. The
// location is the MHOD text the device itself stores, so the caller deletes
// exactly the file this row references.
struct RemovedMediaTrack {
    std::uint32_t track_id = 0;
    std::string device_location; // ":iPod_Control:Music:F00:NAME.ext"
};

struct MediaRemovalOptions {
    explicit MediaRemovalOptions(std::int64_t clock_unix) : now_unix(clock_unix) {}
    std::int64_t now_unix;
    DeviceTimeContext device_time = DeviceTimeContext::utc();
    std::stop_token stop;
};

struct MediaRemovalDraft {
    std::shared_ptr<const DatabaseContent> database;
    std::vector<RemovedMediaTrack> removed;
    std::size_t removed_playlist_entries = 0, removed_albums = 0, removed_artists = 0;
    DatabaseReferenceReport references;
};

// Drafts one removal batch. Removed are the dataset-1 rows, every playlist entry
// that referenced them (masters, flat lists, category copies), the album/artist
// rows nothing references any more, and — through the shared pipeline — the
// master library indices, the grouped podcast lists and the smart playlists.
// The reference check runs before anything is returned, so a draft is either
// consistent or an exception.
// This is an unsigned in-memory draft: no file is deleted and no device write is
// authorized here.
MediaRemovalDraft prepare_media_removal(const DatabaseContent& source,
    std::span<const std::uint32_t> track_ids,
    const MediaRemovalOptions& options = MediaRemovalOptions{0});
} // namespace deintunes::ipod
