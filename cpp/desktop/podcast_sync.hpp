// SPDX-License-Identifier: MIT
// Reconciles subscriptions with the podcast tracks the device actually holds.
// Reference: retained iOpenPod podcasts/podcast_sync.py (PodcastTrackMatcher and
// the playback helpers around it).
#pragma once
#include "podcast_feed.hpp"
#include "deintunes/ipod/device_time.hpp"
#include "deintunes/ipod/metadata.hpp"
#include "deintunes/ipod/playcounts.hpp"
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace deintunes::desktop::qt {

// One podcast track as the device database exposes it, in the shape the retained
// matcher works on. `last_played` is Unix seconds, converted from the device's
// Mac timestamp like the retained parser does.
struct DevicePodcastTrack {
    std::uint32_t track_id = 0, media_type = 0;
    // play_count is the stored cumulative count, recent_play_count the delta of
    // the Play Counts file. The database alone carries no delta, so callers that
    // only read iTunesDB leave it at zero.
    std::uint32_t play_count = 0, recent_play_count = 0;
    std::int64_t last_played = 0;
    // Frame size of the device file and the moment it was added, both needed by
    // the slot planner; times are Unix seconds.
    std::uint64_t size_bytes = 0;
    std::int64_t date_added = 0;
    std::string title, album, enclosure_url;
};

// Every track the database holds, with the podcast columns filled in. The
// matcher keeps only the podcast-flagged ones, exactly like the reference index.
std::vector<DevicePodcastTrack> read_device_podcast_tracks(
    const ipod::DatabaseContent& database,
    const ipod::DeviceTimeContext& time = ipod::DeviceTimeContext::utc());

// The device tracks a catalogue is matched against, indexed once. Rebuilding the two
// maps inside reconcile_feed() for every feed made a full reconciliation
// O(feeds × tracks) with a complete set of case-folded strings per feed.
struct PodcastTrackIndex {
    // Enclosure URL -> track and (lowered title, lowered album) -> track.
    std::map<std::string, const DevicePodcastTrack*> by_enclosure;
    std::map<std::pair<std::string, std::string>, const DevicePodcastTrack*> by_title_album;
};

// Builds the index over every podcast-flagged track, last definition winning.
PodcastTrackIndex build_podcast_track_index(const std::vector<DevicePodcastTrack>& tracks);

// Links every podcast episode to a track: by enclosure URL first, otherwise by
// title+album (case-insensitive), both matched against the last definition.
// Episodes without a track lose a stale link and fall back to `downloaded` or
// `not_downloaded`; a download path whose file disappeared is cleared. Playback
// observed on the device is taken over when it is ahead of the stored history.
// Returns true when anything changed, so the caller can decide to save.
bool reconcile_feed(PodcastFeed& feed, const PodcastTrackIndex& index,
                    const std::function<bool(const std::string&)>& file_exists = {});
// The same for one feed: the index is built here, which is only worth it for a
// single call (a catalogue builds it once and reuses it).
bool reconcile_feed(PodcastFeed& feed, const std::vector<DevicePodcastTrack>& tracks,
                    const std::function<bool(const std::string&)>& file_exists = {});
// Shows the device carries without a subscription: the podcast tracks no feed claims,
// grouped by show name (album) and ordered like the page shows a subscribed show.
// The page lists them next to the subscriptions, so an episode that was synced by
// iTunes is not invisible; they are derived, never stored (see PodcastFeed::device_only).
std::vector<PodcastFeed> device_only_podcast_feeds(const std::vector<DevicePodcastTrack>& tracks,
                                                   const std::vector<PodcastFeed>& feeds);
// True when an episode counts as listened: an explicit override wins, otherwise
// a play count on either side does.
bool episode_was_listened(const PodcastEpisode& episode, const DevicePodcastTrack* track = nullptr);

// Folds the deltas of the device's Play Counts file into the view, by mhlt index
// (the file is ordered like the track list). The reconciliation then sees what
// the device played since the last sync.
ipod::PlayCountMerge apply_play_counts(std::vector<DevicePodcastTrack>& tracks,
                                       std::span<const ipod::PlayCountEntry> entries,
                                       const ipod::DeviceTimeContext& time);

// The device's own clock: its Preferences zone when that file carries one,
// otherwise the offset its database was written with (header +0x6C). Falls back
// to UTC when neither exists. Mac timestamps are device-local, so converting
// them with UTC shifts every played time by the device's offset.
ipod::DeviceTimeContext read_device_time(const std::filesystem::path& device_root,
                                         const std::filesystem::path& database);

} // namespace deintunes::desktop::qt
