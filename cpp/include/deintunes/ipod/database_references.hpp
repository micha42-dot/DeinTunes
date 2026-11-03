// SPDX-License-Identifier: MIT
#pragma once
#include "metadata.hpp"

namespace deintunes::ipod {
enum class ReferenceIssueCode {
    missing_dataset, duplicate_dataset, unsupported_track_dataset,
    missing_track_id, duplicate_track_id, missing_track_persistent_id, duplicate_track_persistent_id, conflicting_track_alias,
    missing_album_id, duplicate_album_id, missing_artist_id, duplicate_artist_id,
    dangling_album, dangling_artist, dangling_album_track,
    missing_playlist_id, duplicate_playlist_id, conflicting_playlist_alias,
    missing_master, duplicate_master, master_missing_track, master_duplicate_track,
    dangling_track, conflicting_entry_persistent_id, missing_entry_track,
    duplicate_entry_id, unsupported_group_flag, invalid_group_header, unexpected_group_header, dangling_group,
    dangling_parent, parent_not_folder, folder_cycle
};
std::string_view reference_issue_name(ReferenceIssueCode code);
struct ReferenceIssue {
    ReferenceIssueCode code;
    std::size_t record_offset;
    std::uint32_t dataset_type;
    std::uint64_t identity;
    std::optional<std::size_t> related_record_offset = {};
    bool operator==(const ReferenceIssue&) const = default;
};
struct ReferenceCheckLimits {
    std::size_t records = 300000, playlist_entries = 1000000, issues = 1024;
    std::size_t datasets = 1024;
};
struct DatabaseReferenceReport {
    bool complete = true; // false if more issues exist than the reporting budget
    std::vector<ReferenceIssue> issues;
    std::vector<std::uint32_t> uninspected_dataset_types;
    bool references_consistent() const { return complete && issues.empty(); }
};
// Read-only, bounded reference diagnostics over a parsed immutable snapshot.
// References resolve in the relevant entity/dataset maps; 2/3/5 stay distinct.
// Device-specific global allocation conventions are outside this check.
// Ordinary playlists may repeat tracks. A primary master must cover every track
// exactly once. Zero optional aliases/references mean unset, not fabricated IDs.
// Checks primary tracks, albums/artists, MHIP links, podcast groups and folder
// parents/cycles. Smart-rule dependencies use the separate smart-refresh checker.
// This report says nothing about signatures, media paths, artwork, index contents,
// device capabilities or write readiness. No repair, file I/O or authorization.
DatabaseReferenceReport inspect_database_references(const DatabaseContent& database,
    ReferenceCheckLimits limits = {}, std::stop_token stop = {});
}
