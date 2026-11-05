// SPDX-License-Identifier: MIT
// The iPod "Play Counts" file: the firmware's per-track deltas since the last
// sync. Reference: retained iOpenPod itunesdb_parser/playcounts.py, which
// follows libgpod's playcounts_read().
//
// Layout (entry_length 0x1C):
//   header  mhdp, header_length, entry_length, entry_count, padding
//   entry   play_count, last_played_mac, bookmark_time, rating,
//           unknown/podcast flag, skip_count, last_skipped_mac
// Entries are ordered 1:1 with the mhlt rows, matched by index rather than by
// track ID. After folding the deltas into the database the file has to be
// deleted so the iPod writes a fresh one.
#pragma once
#include "database_rewrite.hpp"
#include "metadata.hpp"
#include "device_time.hpp"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <vector>

namespace deintunes::ipod {

struct PlayCountEntry {
    std::uint32_t play_count = 0;
    std::uint32_t last_played_mac = 0; // device-local Mac time, 0 = not played
    std::uint32_t bookmark_time = 0;
    int rating = -1; // -1 = unchanged, otherwise the new rating (1..100)
    std::uint32_t skip_count = 0;
    std::uint32_t last_skipped_mac = 0;
    bool has_data() const noexcept { return play_count > 0 || skip_count > 0 || rating >= 0; }
    std::int64_t last_played_unix(const DeviceTimeContext& time) const {
        return time.mac_to_unix(last_played_mac);
    }
    std::int64_t last_skipped_unix(const DeviceTimeContext& time) const {
        return time.mac_to_unix(last_skipped_mac);
    }
};

// <root>/iPod_Control/iTunes/Play Counts
std::filesystem::path play_counts_path(const std::filesystem::path& device_root);
// Both return nullopt for a missing, unreadable, truncated or wrongly tagged
// file instead of throwing: a broken file only means "no new deltas".
std::optional<std::vector<PlayCountEntry>> parse_play_counts(std::span<const std::uint8_t> bytes);
std::optional<std::vector<PlayCountEntry>> read_play_counts(const std::filesystem::path& device_root,
                                                            std::uintmax_t max_bytes = 16ULL * 1024 * 1024);

// The per-track counters the merge maintains, one per mhlt row.
struct PlaybackCounters {
    std::uint32_t play_count = 0, play_count_2 = 0, skip_count = 0, bookmark_time = 0;
    std::int32_t rating = 0;
    std::optional<std::int32_t> app_rating; // backup of the value the device replaced
    std::int64_t last_played = 0, last_skipped = 0;
    std::uint32_t recent_play_count = 0, recent_skip_count = 0;
};

struct PlayCountMerge {
    std::size_t merged = 0, plays = 0, skips = 0, ratings = 0;
};

// Folds the deltas into the counters by index. Rows beyond the file only lose
// their session deltas; their cumulative counts stay untouched.
PlayCountMerge merge_play_counts(std::span<const PlayCountEntry> entries,
                                 std::span<PlaybackCounters> tracks,
                                 const DeviceTimeContext& time);

// The in-memory commit plan for one Play Counts file: the mhlt rows whose bytes
// change, plus what the merge did. Only rows the file mentions can change; a
// row keeps its cumulative counters when the file is shorter than the library.
struct PlayCountCommitPlan {
    std::vector<RecordReplacement> replacements; // one per changed mhlt row
    PlayCountMerge merge;
    std::size_t entries = 0;  // entries in the file
    bool has_data = false;    // at least one entry carries a delta
};
// Reads every counter from the database, folds the deltas and returns the record
// replacements. last_played/last_skipped are stored back as device Mac time.
// Nothing is written and no dataset is added or removed.
PlayCountCommitPlan plan_play_count_commit(const DatabaseContent& database,
    std::span<const PlayCountEntry> entries, const DeviceTimeContext& time,
    std::stop_token stop = {});

} // namespace deintunes::ipod
