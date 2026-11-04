// SPDX-License-Identifier: MIT
// On-device podcast subscriptions. Reference: retained iOpenPod
// podcasts/subscription_store.py and the JSON shape of podcasts/models.py.
#pragma once
#include "podcast_feed.hpp"
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// <root>/iPod_Control/iOpenPodPodcasts/subscriptions.json
std::filesystem::path podcast_subscriptions_path(const std::filesystem::path& ipod_root);

// Loads {"version":1,"feeds":[...]}. A missing file yields an empty list, a
// malformed one throws so the caller never overwrites unknown state.
std::vector<PodcastFeed> load_subscriptions(const std::filesystem::path& ipod_root);

// Writes the same document atomically (temporary file + rename). Only episodes
// that carry local state are stored; the rest come back from the feed.
void save_subscriptions(const std::filesystem::path& ipod_root, std::span<const PodcastFeed> feeds);

// Replaces the entry with the same feed URL, otherwise appends.
void upsert_feed(std::vector<PodcastFeed>& feeds, const PodcastFeed& feed);
// Removes the entry with this URL; true when it existed.
bool remove_feed(std::vector<PodcastFeed>& feeds, std::string_view feed_url);

// Merges a fetched feed into the stored one: local state is preserved per GUID,
// episodes that vanished from the feed stay while they still carry local state,
// and non-empty fetched metadata replaces the stored values.
PodcastFeed merge_fetched_feed(const PodcastFeed& existing, const PodcastFeed& fetched);

} // namespace deintunes::desktop::qt
