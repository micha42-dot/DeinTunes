// SPDX-License-Identifier: MIT
// Per-feed slot planning: which episodes belong on the device and which have to
// go. Reference: retained iOpenPod podcasts/podcast_sync.py
// (build_podcast_managed_plan with _plan_newest_mode and _plan_next_mode).
#pragma once
#include "podcast_feed.hpp"
#include "podcast_sync.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace deintunes::desktop::qt {

// One decision, identified by the position in the feed list and its episodes.
struct PlannedEpisode {
    std::size_t feed = 0, episode = 0;
    bool operator==(const PlannedEpisode&) const = default;
};

struct PodcastSlotPlan {
    // Planning order: per feed the removals, then the additions.
    std::vector<PlannedEpisode> add, remove;
    std::uint64_t bytes_to_add = 0, bytes_to_remove = 0;
    bool empty() const noexcept { return add.empty() && remove.empty(); }
};

// Applies `episode_slots`, `fill_mode`, `clear_when_listened`,
// `clear_older_than` and `clear_method` of every feed. `tracks` is the device
// view (see read_device_podcast_tracks), `now` are Unix seconds for the age
// thresholds. Nothing is written, downloaded or deleted here.
PodcastSlotPlan plan_podcast_slots(const std::vector<PodcastFeed>& feeds,
                                   const std::vector<DevicePodcastTrack>& tracks,
                                   std::int64_t now);

} // namespace deintunes::desktop::qt
