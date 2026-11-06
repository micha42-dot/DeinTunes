// SPDX-License-Identifier: MIT
// The writing half of the playlist sync: turns a SyncPlaylistPlan into one
// database draft. Reference: _apply_playlist_commit_actions in
// sync/sync_executor.py:1820-1925 — remove first, then merge every add and edit,
// mirroring a regular playlist into dataset 3 when that dataset exists.
//
// Nothing here touches a device or the host database. The caller hands the draft
// to a commit path (commit_removal for a playlist-only change, or a transfer
// commit when tracks travel with it).
#pragma once
#include "deintunes/ipod/database.hpp"
#include "deintunes/ipod/device_time.hpp"
#include "sync_playlist_planner.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <vector>

namespace deintunes::desktop::qt {

struct SyncPlaylistCommitInput {
    const ipod::DatabaseContent* database = nullptr;
    const SyncPlaylistPlan* plan = nullptr;
    // _uses_dataset3_mirrors(): the device carries a dataset 3, so a regular
    // playlist is written there as well as into dataset 2.
    bool mirrorIntoDataset3 = false;
    std::uint32_t databaseId = 0;
    std::int64_t timestampUnix = 0;
    ipod::DeviceTimeContext deviceTime = ipod::DeviceTimeContext::utc();
};

struct SyncPlaylistCommitDraft {
    std::vector<std::uint8_t> database; // unsigned draft for the commit path
    std::vector<std::uint64_t> added, edited, removed;
    // Playlists the draft could not carry: a row the materializer rejects or a
    // membership without a device track id. Reported, never guessed.
    std::size_t skipped = 0;
    bool empty() const noexcept { return added.empty() && edited.empty() && removed.empty(); }
};

// Builds the draft. Nullopt when the plan has nothing to do or the database
// lacks the datasets the plan needs. A cancelled stop token returns nullopt.
std::optional<SyncPlaylistCommitDraft> build_sync_playlist_commit(
    const SyncPlaylistCommitInput& input, std::stop_token stop = {});

} // namespace deintunes::desktop::qt
