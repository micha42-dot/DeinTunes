// SPDX-License-Identifier: MIT
#pragma once
#include "smart_selection.hpp"
#include "podcast_feed.hpp"
#include <map>
#include <memory>
#include <utility>

namespace deintunes::desktop::qt {
// An ephemeral view over real indexed files and downloaded RSS episodes. No
// database/file writes, fabricated media, or replacement of the retained index.
std::shared_ptr<const LibrarySnapshot> playlist_library_snapshot(
    const LibrarySnapshot* indexed, const std::vector<PodcastFeed>& feeds,
    const std::filesystem::path& library_directory, bool include_archived = false);
// Resolves referenced playlists with cycle/missing-reference protection, then
// invokes the one native evaluator. `now_unix` is captured once for the job.
SmartSelection evaluate_smart_library(const QJsonObject& payload,
    std::span<const LibraryTrack> tracks, const QJsonObject& playlist_lookup,
    std::int64_t now_unix, const PlaybackFacts& playback = {});
}
