// SPDX-License-Identifier: MIT
#pragma once
#include "smart_evaluation.hpp"
#include "record_codec.hpp"
#include "database_rewrite.hpp"
#include "playlist_materialization.hpp"

namespace deintunes::ipod {
using SmartPlaylistMaterialization = PlaylistMaterialization;
// Materialize an explicitly computed DEVICE selection into one flat smart MHYP.
// Keeps retained MHIPs, opaque headers/metadata/trailers and original MHOD 50/51.
// New entries use the actual track persistent ID; optional entry IDs/timestamps
// remain unset (0), matching the reference writer. Track IDs must fit device u32.
// Master/folder/category/grouped playlists, ambiguous positions and stale track
// references are rejected. No file I/O; removals affect membership, not media.
SmartPlaylistMaterialization materialize_smart_playlist(
    const RecordDocument& source, std::span<const SmartTrack> device_tracks,
    std::span<const std::uint64_t> selected_track_ids, std::stop_token stop = {});

enum class SmartRefreshMode { live_only, explicit_refresh };
struct SmartPlaylistRefreshOptions {
    explicit SmartPlaylistRefreshOptions(std::int64_t clock_unix) : now_unix(clock_unix) {}
    std::int64_t now_unix;
    DeviceTimeContext device_time = DeviceTimeContext::utc();
    SmartRefreshMode mode = SmartRefreshMode::live_only;
    std::optional<std::uint64_t> random_seed;
    std::uint64_t max_rule_evaluations = 20000000;
    std::stop_token stop;
};
struct SmartPlaylistDatabaseDraft {
    DatabaseRecordRewrite database;
    std::vector<std::uint32_t> added_track_ids, removed_track_ids; // Primary row.
    bool evaluated = false, selection_changed = false;
    std::size_t changed_records = 0; // Includes matching flat/grouped copies in 3/5.
    std::vector<std::uint32_t> added_group_ids, removed_group_ids;
};
// Refresh one unambiguous primary (dataset 2) smart playlist from this snapshot.
// Uses actual snapshot memberships; refresh order/dependency orchestration is
// deliberately the caller's responsibility. Frozen lists stay byte-identical
// unless explicit_refresh is requested. Matching copies in 3/5 are updated
// together; dataset-3 podcast copies use grouped MHIPs. Conflicting rules/settings,
// duplicates, unsupported grouping and category copies abort the whole draft.
// Other logical playlists and source bytes are unchanged.
// This remains an unsigned database draft, never a device-write authorization.
SmartPlaylistDatabaseDraft refresh_primary_smart_playlist(
    const DatabaseContent& database, std::uint64_t playlist_id,
    const SmartPlaylistRefreshOptions& options);
} // namespace deintunes::ipod
