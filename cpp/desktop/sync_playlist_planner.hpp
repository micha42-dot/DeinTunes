// SPDX-License-Identifier: MIT
// The playlist half of a media-folder sync: which managed playlist files are
// added to the device, which are edited and which managed playlists the device
// no longer has a source for. Reference: sync/sync_playlist_planner.py
// (build_sync_playlist_changes, the payload and update rules) together with
// sync/track_identity.py:22-87 (PlaylistTrackIdentityIndex) and
// itunesdb_shared/playlist_kinds.py (the row kinds the planner leaves alone).
//
// Nothing here writes a device or the host database: the plan is a description.
#pragma once
#include "sync_playlist_files.hpp"
#include "deintunes/ipod/metadata.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// One playlist row the open database holds. The flags name what the planner
// must not touch: masters carry the library order, category rows are the
// built-in browsing lists, smart rows have their own rules and podcast rows are
// rebuilt by the podcast pipeline.
struct DevicePlaylistFacts {
    std::uint64_t playlistId = 0;
    std::uint32_t datasetType = 0; // 2, 3 or 5
    bool master = false;
    bool smart = false;
    bool category = false; // dataset-5 browsing row
    bool podcast = false;  // dataset-3 podcast row
    bool folder = false;   // parent_folder_playlist_id is set
    std::string title;     // MHOD type 1, empty when absent
    std::vector<std::uint32_t> trackIds;
};

// Every playlist row of the database in file order. The field names are the
// retained ones ("playlist_id", "master_flag", "parent_folder_playlist_id");
// a smart row is recognized by its MHOD 50/51 objects.
std::vector<DevicePlaylistFacts> read_device_playlists(const ipod::DatabaseContent& database);

// One resolved source file: a known device track, a track this sync still adds,
// or nothing the planner may attach.
struct ResolvedPlaylistTrack {
    std::string sourcePath;
    std::uint32_t dbTrackId = 0;
    bool pendingAdd = false;
};

// track_identity.py:22-87 — the three safe states of one source path.
class PlaylistTrackIdentityIndex {
public:
    static PlaylistTrackIdentityIndex build(
        const std::map<std::string, std::uint32_t>& sourcePathToDbTrackId,
        const std::set<std::string>& pendingAddSourcePaths,
        const std::set<std::string>& validSourcePaths,
        const std::map<std::string, std::string>& sourcePathAliases = {});

    std::string canonical_source_path(std::string_view path) const;
    // A known track, a track still to add, or nullopt when attaching would guess.
    std::optional<ResolvedPlaylistTrack> resolve_playlist_source(std::string_view path) const;

private:
    std::map<std::string, std::uint32_t> dbTrackIds_;
    std::set<std::string> pendingAdd_;
    std::set<std::string> valid_;
    std::map<std::string, std::string> aliases_;
};

struct PlannedPlaylistItem {
    std::string sourcePath;
    std::uint32_t dbTrackId = 0; // 0 while the track still needs an id
};

// The resolved playlist the authoring step writes: a title, managed id and the
// ordered tracks. `skippedEntries` counts everything the file held but the
// device cannot take (unsupported media, missing files, unknown identities).
struct PlannedPlaylist {
    bool isNew = true;
    std::uint64_t playlistId = 0;
    std::string title;
    std::string sourcePath;
    std::size_t totalEntries = 0;
    std::size_t skippedEntries = 0;
    std::vector<PlannedPlaylistItem> items;
    std::vector<std::string> skippedPaths;
};

struct SyncPlaylistPlan {
    std::vector<PlannedPlaylist> toAdd, toEdit;
    std::vector<DevicePlaylistFacts> toRemove;
    std::vector<PlannedPlaylist> held;
    bool empty() const noexcept { return toAdd.empty() && toEdit.empty() && toRemove.empty(); }
    std::size_t count() const noexcept { return toAdd.size() + toEdit.size() + toRemove.size(); }
};

// Everything the planner reads. Device track ids are the database track ids, so
// no separate old-to-new id map is needed; a track that this sync copies is
// named by `pendingAddSourcePaths` instead.
struct SyncPlaylistPlannerInput {
    const SyncPlaylistDiscovery* discovery = nullptr;
    std::vector<DevicePlaylistFacts> existingPlaylists;
    std::map<std::string, std::uint32_t> sourcePathToDbTrackId;
    std::set<std::string> pendingAddSourcePaths;
    std::set<std::string> validSourcePaths;
    std::map<std::string, std::string> sourcePathAliases;
    // Optional restriction to these playlist source keys.
    std::set<std::string> selectedPlaylistSourceKeys;
    bool restrictToSelection = false;
};

// sync_playlist_planner.py:71-126 — add, edit and remove decisions for the
// discovered playlist files. Only managed ids are ever removed.
SyncPlaylistPlan build_sync_playlist_plan(const SyncPlaylistPlannerInput& input);

} // namespace deintunes::desktop::qt
