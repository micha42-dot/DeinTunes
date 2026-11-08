// SPDX-License-Identifier: MIT
// Resumable, host-only episode downloads. Reference: retained iOpenPod
// podcasts/resumable_download.py with the helpers of podcasts/downloader.py.
#pragma once
#include "podcast_feed.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>

namespace deintunes::desktop::qt {

// Content-Type -> extension, "" when the type is unknown. Reference map.
std::string podcast_extension_for_content_type(std::string_view content_type);

// File name for an episode: "Show - Episode" with filesystem-safe characters,
// plus the extension of the audio URL (".mp3" when that URL has none). Falls back
// to the GUID when both titles are empty; overlong names fall back to the hash.
std::string podcast_safe_filename(const PodcastEpisode& episode, std::string_view feed_title = {});

// sha256(guid + "\n" + audio_url) truncated to 32 hex characters. Names the
// partial file and the resume manifest, so two episodes never share them.
std::string podcast_download_identity(const PodcastEpisode& episode);

struct DownloadOptions {
    int connect_timeout_ms = 15000;  // reference timeout=(15, 30)
    int read_timeout_ms = 30000;
    std::size_t chunk_bytes = 64 * 1024;
    std::string user_agent = "DeinTunes (Podcast Manager)";
};

// received/total in bytes; total is 0 while the server sends no length.
using DownloadProgressCallback = std::function<void(std::int64_t received, std::int64_t total)>;

struct DownloadResult {
    std::filesystem::path path;
    std::int64_t size_bytes = 0;
    bool reused_existing_file = false;
};

// Downloads into `directory` and takes over resume state from a previous run.
// `episode` is updated like the reference does: downloaded_path, status and, on
// a fresh transfer, size_bytes. `feed_title` names the file ("Show - Episode");
// empty keeps the GUID name. Same show+episode twice gets " (2)", " (3)".
// Throws std::runtime_error with the reference's
DownloadResult download_local_episode(PodcastEpisode& episode, const std::filesystem::path& directory,
                                      const DownloadProgressCallback& progress = {},
                                      std::stop_token stop = {}, const DownloadOptions& options = {},
                                      std::string_view feed_title = {});
} // namespace deintunes::desktop::qt
