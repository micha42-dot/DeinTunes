// SPDX-License-Identifier: MIT
// Read-only sync preview of the open device: which podcast episodes the storage
// rules would remove, which downloaded episodes belong on the device and which
// wanted ones are still missing. Reference: the review iOpenPod shows before a
// sync (gui/syncReview.py, gui/syncSummary.py), composed from the building
// blocks the port already has (plan_podcast_slots, the episode files and the
// volume's free space). Nothing is written, downloaded or deleted here.
#pragma once
#include "podcast_feed.hpp"
#include "podcast_sync.hpp"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace deintunes::desktop::qt {

struct SyncPlanItem {
    enum class Action { remove, add, skip };
    Action action = Action::add;
    std::string show, title;
    // Device file size for removals, file size on the PC for additions.
    std::uint64_t bytes = 0;
};

struct SyncPlan {
    // Removals first, then additions, then the wanted episodes that are missing.
    std::vector<SyncPlanItem> items;
    std::uint64_t bytes_to_add = 0, bytes_to_remove = 0, free_bytes = 0;
    // Removals free their space before the additions need it.
    bool fits = true;
    std::string error;
    std::size_t count(SyncPlanItem::Action action) const;
    bool empty() const noexcept { return items.empty(); }
};

// Plans the podcast part of a sync for the tracks the device holds. `now` is Unix
// seconds for the age rules, `free_bytes` the volume's free space.
SyncPlan plan_podcast_sync(const std::vector<PodcastFeed>& feeds,
                           const std::vector<DevicePodcastTrack>& tracks,
                           std::int64_t now, std::uint64_t free_bytes);

// Counts and space, e.g. "2 Folgen entfernen · 3 übertragen · 1 nicht geladen ·
// 12.3 MB benötigt, 40.0 MB frei". A plan that does not fit says so.
std::string sync_plan_summary(const SyncPlan& plan, bool english);
// One line per item in the order of `items`.
std::vector<std::string> sync_plan_lines(const SyncPlan& plan, bool english);

} // namespace deintunes::desktop::qt
