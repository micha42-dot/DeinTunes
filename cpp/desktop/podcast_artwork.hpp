// SPDX-License-Identifier: MIT
// Podcast artwork cache. Reference: retained iOpenPod podcasts/artwork.py
// (cache_feed_artwork, prepare_artwork_bytes, resolve_feed_artwork_source).
#pragma once
#include "podcast_feed.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// The cache directory below the podcast directory (artwork.py:30 _CACHE_DIRNAME).
inline constexpr std::string_view podcast_artwork_directory = "artwork-cache";

// Absolute file of a stored artwork path. Relative cache paths are resolved against
// the podcast directory, absolute ones (legacy files) are returned as they are
// (artwork.py:57-102 resolve_local_artwork_path). Empty when nothing can be resolved.
std::optional<std::filesystem::path> resolve_podcast_artwork(
    const std::string& source, const std::filesystem::path& podcast_directory);

// Re-encodes arbitrary image bytes as an iPod-friendly JPEG: RGBA over white, at most
// 1400 px, quality 90 (artwork.py:178-199 prepare_artwork_bytes). Returns empty when
// the data is not an image or the result is too small to be one.
std::string prepare_podcast_artwork(std::string_view data);

// The cache file name of a feed's artwork: sha256("<feed_url>|<url>")[:24].jpg inside
// the cache directory (artwork.py:248-251).
std::filesystem::path podcast_artwork_relative_path(const std::string& feed_url,
                                                    const std::string& artwork_url);

// Ensures a local cache file for the feed's artwork and writes the relative path into
// `feed.artwork_path` (artwork.py:202-297 cache_feed_artwork). A feed that already has a
// usable local file keeps it; a feed without any artwork URL stays untouched. Network
// and image failures are not fatal - the feed simply keeps no picture.
std::filesystem::path cache_feed_artwork(PodcastFeed& feed,
                                         const std::filesystem::path& podcast_directory,
                                         const std::vector<std::string>& fallback_urls = {});

} // namespace deintunes::desktop::qt
