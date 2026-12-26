// SPDX-License-Identifier: MIT
// Feed retrieval. Reference: retained iOpenPod podcasts/feed_parser.py
// (_fetch_feed_bytes, _decode_feed_bytes and fetch_feed).
#pragma once
#include "podcast_feed.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace deintunes::desktop::qt {

struct FeedFetchOptions {
    int timeout_ms = 20000;    // reference _TIMEOUT
    int max_redirects = 10;    // requests' default limit
    std::int64_t max_bytes = 64 * 1024 * 1024; // applies to both wire and decoded bytes
    // The retained client identifies as the reference app; servers that gate on
    // the agent keep answering identically.
    std::string user_agent = "iOpenPod (Podcast Manager)";
};

// Decodes a payload according to its Content-Encoding. Compressed data that
// does not decode is returned untouched: some podcast CDNs advertise gzip while
// sending plain XML, and the feed must still parse.
std::string decode_feed_bytes(std::string_view data, std::string_view content_encoding,
                              std::int64_t max_bytes = FeedFetchOptions{}.max_bytes);

struct FeedResponse {
    std::string body;       // already decoded
    std::string final_url;  // after following redirects
    std::string content_encoding;
};

// GET with Accept-Encoding: identity, following safe redirects. Throws
// std::runtime_error on transport errors, HTTP >= 400, timeouts and bodies
// larger than options.max_bytes.
FeedResponse fetch_feed_bytes(std::string_view url, const FeedFetchOptions& options = {});

// Parses a response body exactly like the reference: a malformed document
// without any episode is rejected, everything else is accepted as is.
PodcastFeed feed_from_response_body(std::string_view body, std::string_view feed_url,
                                    const std::optional<PodcastFeed>& existing = std::nullopt);

// Fetches and parses; with `existing` the fetched metadata and episodes are
// merged into it so local state survives the refresh.
PodcastFeed fetch_feed(std::string_view url, const std::optional<PodcastFeed>& existing = std::nullopt,
                       const FeedFetchOptions& options = {});

} // namespace deintunes::desktop::qt
