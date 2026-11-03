// SPDX-License-Identifier: MIT
#pragma once
#include "smart_materialization.hpp"

namespace deintunes::ipod {
struct SmartPlaylistChange {
    std::uint64_t playlist_id;
    std::vector<std::uint32_t> added_track_ids, removed_track_ids;
    bool evaluated = false, selection_changed = false;
    std::size_t changed_records = 0;
    std::vector<std::uint32_t> added_group_ids, removed_group_ids;
};
struct SmartRefreshLimits {
    std::size_t max_playlists = 4096, max_dependency_edges = 100000;
    std::size_t max_rule_nodes = 100000, max_document_bytes = 64ULL * 1024 * 1024;
    std::size_t max_pending_bytes = 512ULL * 1024 * 1024;
};
struct SmartPlaylistsDatabaseDraft {
    DatabaseRecordRewrite database;
    std::vector<SmartPlaylistChange> playlists; // Primary source order.
    std::vector<std::uint64_t> evaluation_order; // Dependencies before users.
    std::uint64_t rule_evaluations = 0;
};
// One atomic draft for all eligible primary flat smart playlists and their
// matching copies (podcasts grouped in dataset 3). Frozen/static lists remain
// dependency leaves by default.
// Resolves nested positive AND negative membership references, rejects missing
// references and cycles, and shares one actual rule-visit budget across the job.
// No recursive playlist graph traversal, no repeated full-database rebuilds.
// Canonical source order breaks independent ties. Rules-disabled lists ignore
// dormant dependencies. Built-in/master/folder rows are not refresh candidates.
// No I/O, file deletion, signature finalization or device-write authorization.
SmartPlaylistsDatabaseDraft refresh_all_primary_smart_playlists(
    const DatabaseContent& database, const SmartPlaylistRefreshOptions& options,
    SmartRefreshLimits limits = {});
} // namespace deintunes::ipod
