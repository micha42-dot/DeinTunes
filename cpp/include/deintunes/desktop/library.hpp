// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/ipod/metadata.hpp"
#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <stop_token>
#include <stdexcept>

namespace deintunes::ipod { class SmartTrack; }
namespace deintunes::desktop {
enum class MediaCategory { music, podcasts, audiobooks, tv_shows, movies, videos, unknown };
enum class TrackSort { source_order, title, artist, album, duration, date_added, date_released };
struct LibraryTrack {
    std::uint32_t id;
    std::optional<std::uint64_t> persistent_id, duration_ms, date_added_mac, date_released_mac, media_type;
    // Missing, ambiguous or opaque source metadata stays unavailable.
    std::optional<std::string> title, artist, album, genre;
    MediaCategory category;
    // ArtworkDB image ID referenced by this track; absent when the track has no
    // artwork or the field is missing/zero.
    std::optional<std::uint32_t> artwork_id = {};
    std::optional<std::filesystem::path> local_path = {};
    // Actual indexed extended metadata, retained for rule evaluation. Device
    // snapshots evaluate their original database directly instead.
    std::shared_ptr<const ipod::SmartTrack> smart_metadata = {};
    std::string episode_key = {}; // Playlist identity for an archived podcast without a local file.
};
struct LibraryPlaylist {
    std::uint64_t id;
    std::optional<std::string> title;
    std::vector<std::uint32_t> track_ids;
    bool smart, master;
};
struct LibraryFilter {
    std::optional<MediaCategory> category;
    std::optional<std::uint64_t> playlist_id;
    std::string search;
    TrackSort sort = TrackSort::source_order;
    bool ascending = true;
};
struct LibraryQuery : LibraryFilter {
    std::size_t offset = 0, limit = 200;
};
struct LibraryPage {
    std::size_t total_matches = 0;
    std::vector<std::size_t> rows; // source row indices, not copies of track objects
};
struct LibraryLimits {
    std::uintmax_t database_bytes = 64ULL * 1024 * 1024;
    std::size_t tracks = 100000;
};
struct LibrarySearchKeys {
    std::array<std::optional<std::u32string>, 4> text;
};
// Publish as shared_ptr<const LibrarySnapshot>. The original database remains
// owned and available; queries never reparse metadata or alter input files.
struct LibrarySnapshot {
    std::shared_ptr<const ipod::DatabaseContent> database;
    std::filesystem::path source_path;
    bool source_was_compressed;
    std::vector<LibraryTrack> tracks;
    std::vector<LibraryPlaylist> playlists; // primary dataset 2; copies 3/5 stay in database
    std::vector<LibrarySearchKeys> search_keys;
    bool host_index = false;
    bool host_playlist_projection = false;
    std::string configuration;
};
struct LibrarySourceChoice { std::string key, title; };
class LibrarySourceChoiceRequired : public std::runtime_error {
public:
    explicit LibrarySourceChoiceRequired(std::vector<LibrarySourceChoice> available)
        : std::runtime_error("Choose a saved PC library collection"), choices(std::move(available)) {}
    std::vector<LibrarySourceChoice> choices;
};
using LibraryLoader = std::function<std::shared_ptr<const LibrarySnapshot>(const std::filesystem::path&, LibraryLimits, std::stop_token)>;
std::shared_ptr<const LibrarySnapshot> read_library(std::vector<std::uint8_t> bytes,
    LibraryLimits limits = {}, std::stop_token stop = {});
LibraryPage query_library(const LibrarySnapshot& snapshot, const LibraryQuery& query, std::stop_token stop = {});
std::vector<std::size_t> select_library(const LibrarySnapshot& snapshot, const LibraryFilter& filter, std::stop_token stop = {});

enum class LibraryLoadStage { queued, reading, decoding, projecting, querying, ready, failed, cancelled };
struct LibraryLoadNotice {
    std::uint64_t ticket;
    LibraryLoadStage stage;
    std::filesystem::path path;
    std::shared_ptr<const LibrarySnapshot> snapshot;
    std::optional<ipod::DatabaseErrorCode> error_code;
    std::string error;
    std::optional<LibraryPage> page;
    std::shared_ptr<const std::vector<std::size_t>> selection;
    std::vector<LibrarySourceChoice> choices = {};
};
// One background reader with bounded latest-request-wins delivery. No callbacks
// run on the worker. A GUI polls take_notice() on its own thread and retains the
// last ready snapshot until a newer load succeeds. This service never writes.
class LibraryReader final {
public:
    LibraryReader();
    ~LibraryReader();
    LibraryReader(const LibraryReader&) = delete;
    LibraryReader& operator=(const LibraryReader&) = delete;
    std::uint64_t open(std::filesystem::path path, LibraryLimits limits = {});
    // Source adapters run on the same bounded worker as database reads/queries.
    std::uint64_t open_projected(std::filesystem::path path, LibraryLoader loader, LibraryLimits limits = {});
    std::uint64_t query(std::shared_ptr<const LibrarySnapshot> snapshot, LibraryQuery query);
    std::uint64_t select(std::shared_ptr<const LibrarySnapshot> snapshot, LibraryFilter filter);
    void cancel();
    std::optional<LibraryLoadNotice> take_notice();
    // Blocking helper for command-line adapters and tests, not GUI event handlers.
    std::optional<LibraryLoadNotice> wait_notice(std::chrono::milliseconds timeout);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace deintunes::desktop
