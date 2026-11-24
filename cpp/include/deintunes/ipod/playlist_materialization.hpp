// SPDX-License-Identifier: MIT
#pragma once
#include "smart_evaluation.hpp"
#include "record_codec.hpp"

namespace deintunes::ipod {
struct PlaylistMaterialization {
    std::vector<std::uint8_t> bytes;
    std::vector<std::uint32_t> added_track_ids, removed_track_ids;
    bool selection_changed = false;
    bool content_changed = false;
};
// Explicit ordered DEVICE selection, for regular or smart flat playlists.
// Retained entry/header/opaque data survive; new MHIPs use real track identities.
// Smart documents, when present, must be paired and structurally valid. Master,
// folder/category rows, grouped entries and stale identities are rejected.
// Pure membership draft: never deletes media or mutates the input snapshot.
// Regular editors may opt into repeated tracks; occurrences retain their own
// original entry metadata. Smart/sync callers retain the strict unique default.
PlaylistMaterialization materialize_flat_playlist(const RecordDocument& source,
    std::span<const SmartTrack> device_tracks, std::span<const std::uint64_t> selected_track_ids,
    std::stop_token stop = {}, bool allow_repeated_tracks = false);
} // namespace deintunes::ipod
