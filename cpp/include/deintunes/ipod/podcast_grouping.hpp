// SPDX-License-Identifier: MIT
#pragma once
#include "playlist_materialization.hpp"
#include "database_rewrite.hpp"

namespace deintunes::ipod {
struct PodcastTrack {
    std::uint32_t track_id;
    std::string album;
    std::uint64_t persistent_id = 0;
    bool album_available = true; // false for opaque/ambiguous source metadata.
};
struct PodcastGroupEntries {
    std::vector<RecordDocument> entries;
    std::size_t group_count;
    std::optional<std::uint32_t> next_entry_id; // null means u32 IDs exhausted.
};
// Canonical fresh MHIPs matching the retained grouped writer. Album grouping
// uses exact raw text and first occurrence order; display titles use Unicode
// strip() or "Unknown". Child position equals its MHIP ID, NOT a row index.
// Optional persistent identities remain unset, as in the reference writer.
PodcastGroupEntries write_podcast_group_entries(std::span<const PodcastTrack> episodes,
    std::uint32_t first_entry_id, std::stop_token stop = {});
struct PodcastGroupingOptions {
    explicit PodcastGroupingOptions(std::uint32_t first_id) : first_new_entry_id(first_id) {}
    std::uint32_t first_new_entry_id;
    std::span<const std::uint32_t> reserved_entry_ids;
    std::stop_token stop;
    // A real device may keep album text variants in one group (Apple groups by
    // album identity). The reference model requires one album per group, so the
    // database-level rebuild sets this: such a group's header is dropped and each
    // album gets its own group, which is what a reference rewrite produces. The
    // plain materializer keeps the strict model behaviour.
    bool flatten_album_variants = false;
};
struct PodcastPlaylistMaterialization {
    PlaylistMaterialization playlist;
    std::vector<std::uint32_t> added_group_ids, removed_group_ids;
    std::vector<std::uint32_t> allocated_entry_ids;
    std::optional<std::uint32_t> next_entry_id;
};
// Group one explicit device selection into a podcast MHYP. Retains original
// group/episode headers, identities, metadata and trailers. Groups are matched
// by the actual albums of their source members, never by clipped display text.
// Empty old groups have no album identity and are reported as removed. New
// groups/episodes allocate IDs without reusing any source/reserved ID. Fully flat
// sources can be converted; mixed/group-corrupt/stale/ambiguous input is rejected.
// This is a membership draft only, with no file I/O or media deletion.
PodcastPlaylistMaterialization materialize_podcast_playlist(const RecordDocument& source,
    std::span<const PodcastTrack> device_tracks, std::span<const std::uint64_t> selection,
    const PodcastGroupingOptions& options);
std::vector<PodcastTrack> podcast_tracks_from_database(const DatabaseContent& database, std::stop_token stop = {});
// One logical podcast playlist: primary/5 stay flat, dataset 3 becomes grouped.
// Matching smart documents are preserved, not evaluated. The caller supplies an
// actual selection; no automatic syncing/approval or signature finalization.
struct PodcastPlaylistDatabaseDraft {
    DatabaseRecordRewrite database;
    std::vector<std::uint32_t> added_track_ids, removed_track_ids, added_group_ids, removed_group_ids;
    bool selection_changed = false;
    std::size_t changed_records = 0;
};
PodcastPlaylistDatabaseDraft rebuild_podcast_playlist(const DatabaseContent& database,
    std::uint64_t playlist_id, std::span<const std::uint64_t> selection, std::stop_token stop = {});
} // namespace deintunes::ipod
