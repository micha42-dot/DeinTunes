// SPDX-License-Identifier: MIT
#pragma once
#include "media_addition.hpp"
#include "device_models.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>

namespace deintunes::ipod {
// Facts measured from the real media file, never from caller-supplied numbers.
struct MediaFileFacts {
    std::string filetype; // mp3, m4a, m4b, mp4, m4v
    std::uint32_t size_bytes = 0, duration_ms = 0, bitrate_kbps = 0, sample_rate_hz = 0;
    bool vbr = false;
};
struct MediaProbeLimits {
    std::uintmax_t max_bytes = 2ULL * 1024 * 1024 * 1024;
    std::size_t max_frames = 4000000;
};
// Measures MPEG Layer III audio and MP4 presentation duration. Transfer planning
// additionally validates the video/audio codec configurations and sample tables.
MediaFileFacts probe_media_file(const std::filesystem::path& file, MediaProbeLimits limits = {},
                                std::stop_token stop = {});

// Metadata actually present in the file. Missing fields stay empty; nothing is
// derived from the filename here.
struct MediaFileTags {
    std::string title, artist, album, album_artist, genre, composer, comment, grouping;
    std::string category, description, subtitle, show_name, episode_id, network_name, keywords;
    std::string sort_show, show_locale, podcast_enclosure_url, podcast_rss_url;
    std::uint32_t year = 0, track_number = 0, total_tracks = 0, disc_number = 0, total_discs = 0;
    bool is_podcast = false, is_audiobook = false;
    // MP4 "stik" content kind: "movie", "tv_show" or "music_video"; empty for
    // audio files and unknown kinds. The category of the PC index follows it.
    std::string video_kind;
    // Embedded chapter markers: Nero "chpl" in MP4 containers and ID3v2 CHAP
    // frames in MP3 files. Already normalized (ordered, bounded, nonempty
    // titles) or empty when the file exposes no usable timeline.
    std::vector<MediaChapter> chapters;
    // First embedded picture as stored in the file (ID3v2 APIC/PIC or MP4
    // "covr"). Raw bytes, no decoding or resizing; empty when absent. The
    // caller decides which device formats to derive.
    std::string cover_art_mime;
    std::vector<std::uint8_t> cover_art;
    // ID3v2 POPM rating byte (0-255) and play counter; the device rating is a
    // separate conversion. has_rating is false when no POPM frame exists.
    bool has_rating = false;
    std::uint8_t rating = 0;
    std::uint32_t rating_counter = 0;
    // MP4 "tvsn" and "tves"; zero when absent.
    std::uint32_t tv_season = 0, tv_episode = 0;
};
// Reads ID3v2 (MP3) or the MP4 "ilst" atoms (M4A/M4B/MP4/M4V). Unknown frames are
// ignored, malformed tag structures are rejected instead of guessed. No
// network access; the file is only read.
MediaFileTags read_media_tags(const std::filesystem::path& file,
                              std::uintmax_t max_bytes = 2ULL * 1024 * 1024 * 1024);

struct TransferSource {
    std::filesystem::path file;
    MediaKind kind = MediaKind::music;
    // Everything except the device location and the measured media facts.
    NewMediaTrack metadata;
};
struct TransferEntry {
    std::filesystem::path source;
    std::string device_location;
    MediaFileFacts facts;
    NewMediaTrack track; // complete request, ready for prepare_media_batch_addition
    // Embedded picture the file carries, already read during planning. The
    // caller decides whether to author it; nothing here decodes or resizes it.
    std::string cover_art_mime;
    std::vector<std::uint8_t> cover_art;
};
struct TransferLimits {
    std::uintmax_t free_space_reserve = 64ULL * 1024 * 1024;
    std::uintmax_t max_total_bytes = 4ULL * 1024 * 1024 * 1024;
    std::size_t max_files = 10000;
    std::uint32_t first_folder = 0, folder_count = 50; // F00..F49, as in the retained sync
    std::optional<DeviceVideoProfile> video;
    // Let a duplicate review narrow the plan before enforcing device space.
    // File count and probe byte limits still apply to the entire selection.
    bool defer_space_check_until_staging = false;
};
struct TransferPlan {
    std::vector<TransferEntry> entries; // exactly input order
    std::uintmax_t required_bytes = 0, available_bytes = 0, reserve_bytes = 0;
};
// Called once at the start of each file, in input order (zero-based index).
using TransferFileStarted = std::function<void(std::size_t)>;
// Verifies every real file, assigns a collision-free device path and checks the
// free-space budget of the target volume unless deferred for duplicate review.
// Nothing is copied and no device file is created or modified.
TransferPlan plan_transfer(const DatabaseContent& database, const std::filesystem::path& device_root,
    std::span<const TransferSource> sources, TransferLimits limits = {}, std::stop_token stop = {},
    const TransferFileStarted& file_started = {});

struct StagedTransfer {
    std::vector<std::filesystem::path> files; // parallel to plan.entries
    std::uintmax_t bytes = 0;
};
// Checks the final free-space budget before creating any files, then copies the
// planned files into an empty staging directory and re-verifies each
// size. Any failure or cancellation removes every partial copy again. The
// staged files are payload only; committing them belongs to the device writer.
StagedTransfer stage_transfer(const TransferPlan& plan, const std::filesystem::path& staging_root,
    std::stop_token stop = {}, const TransferFileStarted& file_started = {});
} // namespace deintunes::ipod
