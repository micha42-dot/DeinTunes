// SPDX-License-Identifier: MIT
// Authoring one new regular playlist row (MHYP) for tracks the device already
// holds. Reference: the row the retained sync builds for a playlist file it has
// to add (sync/sync_executor.py:_apply_playlist_commit_actions together with the
// fresh MHYP template the retained writer uses).
//
// This is the "add" counterpart of materialize_flat_playlist: that one rewrites
// an existing row's membership, this one produces a complete row that a caller
// appends to dataset 2 or 3. No file I/O, no device write and no deletion.
#pragma once
#include "device_time.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace deintunes::ipod {

struct NewManagedPlaylistTrack {
    std::uint32_t track_id = 0;
    std::uint64_t track_persistent_id = 0;
};

struct NewManagedPlaylist {
    // Managed id of the source playlist file; also written as playlist_id_2.
    std::uint64_t playlist_id = 0;
    std::string title; // MHOD type 1; must not be empty
    // Membership in the order the source file lists it. The position of every
    // MHIP is its index here.
    std::vector<NewManagedPlaylistTrack> tracks;
};

struct NewPlaylistAuthoringOptions {
    std::uint32_t database_id = 0; // db_id_2 of the new row
    std::int64_t timestamp_unix = 0;
    DeviceTimeContext device_time = DeviceTimeContext::utc();
    bool allow_empty = false;
};

// A complete MHYP row ready to append to dataset 2 or 3: header with the managed
// id, alias id, database id and both timestamps; the title as MHOD type 1; the
// retained preferences MHOD; and one MHIP per track in input order. The bytes are
// an owned record, so DatabaseListEdit can carry them directly.
// Rejects an empty title, a zero playlist id and a track without an id.
std::vector<std::uint8_t> author_new_playlist_row(const NewManagedPlaylist& playlist,
                                                  const NewPlaylistAuthoringOptions& options);

} // namespace deintunes::ipod
