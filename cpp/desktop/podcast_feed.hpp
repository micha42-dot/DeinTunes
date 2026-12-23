// SPDX-License-Identifier: MIT
// RSS/Atom podcast feed parser. Reference: retained iOpenPod
// podcasts/feed_parser.py and podcasts/models.py.
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// Episode states, identical to the retained model constants.
inline constexpr std::string_view podcast_status_not_downloaded = "not_downloaded";
inline constexpr std::string_view podcast_status_downloading = "downloading";
inline constexpr std::string_view podcast_status_downloaded = "downloaded";
inline constexpr std::string_view podcast_status_on_ipod = "on_ipod";

struct PodcastEpisode {
    std::string guid, title, description, audio_url;
    std::int64_t pub_date = 0; // Unix seconds; 0 when absent or unparseable
    std::uint32_t duration_seconds = 0, size_bytes = 0;
    std::optional<std::uint32_t> episode_number, season_number;

    // Local state that survives a refresh; never read from the feed itself.
    std::string status{std::string(podcast_status_not_downloaded)}, downloaded_path;
    std::uint32_t ipod_db_track_id = 0, play_count = 0;
    std::int64_t last_played = 0;
    std::optional<bool> listened_override;
    // "Gefällt mir nicht" (dislike) of the episode context menu; local state that
    // survives a refresh like the listening override.
    bool disliked = false;
    bool archived = false; // An imported episode can outlive its entry in the live feed.
    bool operator==(const PodcastEpisode&) const = default;
};

struct PodcastFeed {
    std::string feed_url, title, author, description, artwork_url, category, language;
    std::vector<PodcastEpisode> episodes;

    // Per-feed state. Persisted on the device; the parser leaves the defaults.
    std::string artwork_path;
    double last_refreshed = 0.0;
    std::uint32_t episode_slots = 3;
    std::string fill_mode = "newest", clear_older_than = "never", clear_method = "remove";
    bool clear_when_listened = false;
    // "Zu Favoriten hinzufügen": the show-level mark of the podcast context menu.
    bool favorite = false;
    // A show the device carries but nobody subscribed to. It has no feed address,
    // its episodes are the device's own podcast tracks, and it is rebuilt from the
    // database on every reconciliation — so it is never written to the
    // subscription file (podcastTree.py shows such shows under their group name).
    bool device_only = false;
    // PC library entry retained after unsubscribing.
    bool subscribed = true;

    bool has_subscription() const { return subscribed && !device_only && !feed_url.empty(); }
};

// "3600", "60:00" or "1:00:00" -> seconds; anything else is 0.
std::uint32_t parse_podcast_duration(std::string_view raw);
// Moves a stray extension-only query into the path (item.jpg?item.jpg stays).
std::string normalize_artwork_url(std::string_view url);

// Parses RSS 2.0 or Atom with the retained rules: only entries that expose an
// audio enclosure become episodes, missing titles fall back to the reference
// defaults, and unknown elements are ignored. `feed_url` is copied verbatim.
PodcastFeed parse_podcast_feed(std::span<const std::uint8_t> bytes, std::string_view feed_url = {});

} // namespace deintunes::desktop::qt
