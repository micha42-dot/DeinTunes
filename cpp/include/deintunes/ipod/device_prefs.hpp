// SPDX-License-Identifier: MIT
// iTunesPrefs ("frpd") reader and protective writer. Reference: retained
// iOpenPod sync/itunes_prefs.py.
#pragma once
#include "deintunes/ipod/prefs_plist.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace deintunes::ipod {

struct SyncHistoryEntry {
    std::string username, hostname;
    bool operator==(const SyncHistoryEntry&) const = default;
};

// Parsed state of iPod_Control/iTunes/iTunesPrefs. `valid` is false when the
// file is missing, shorter than 32 bytes or carries a foreign magic; all flags
// then stay at their defaults, exactly like the reference parser.
struct ITunesPrefs {
    bool valid = false;
    bool setup_done = false;
    bool auto_open = false;
    bool sync_mode_auto = true;        // false = Manual sync
    bool sync_entire_library = true;   // false = selected playlists only
    std::array<std::uint8_t, 8> library_link_id{};
    bool enable_disk_use = false;
    bool checked_only = false;
    std::vector<SyncHistoryEntry> sync_history;
};

// Parses the frpd binary. Offsets: 8 setup, 9 auto-open, 10 sync mode,
// 11 sync type, 12..19 library id, 31 disk use, 34 checked only; the sync
// history starts at 384 as 128-byte user/host blocks.
ITunesPrefs parse_itunes_prefs(std::span<const std::uint8_t> bytes);
// Reads iPod_Control/iTunes/iTunesPrefs; a missing file is not an error.
ITunesPrefs read_itunes_prefs(const std::filesystem::path& device_root,
                              std::uintmax_t max_bytes = 8192);
// MHBD library persistent ID (0x48..0x50), or an all-zero ID when the database
// is absent or carries no usable id.
std::array<std::uint8_t, 8> read_library_link_id(const std::filesystem::path& device_root);

struct ProtectOptions {
    // Zero resolves the id from the existing prefs and then from the database.
    std::array<std::uint8_t, 8> library_id{};
    std::string username = "iOpenPod";
    std::string hostname = "iOpenPod";
    // Totals the protective path writes into iTunesPrefs.plist
    // (protect_from_itunes(**category_totals)). The volume numbers are filled
    // from the device volume when the caller leaves them at zero.
    DeviceTotalsInput totals{};
};

// Applies the protective settings to `existing` and returns the exact bytes the
// reference writes: manual sync, no auto-open, setup done, disk use on and one
// sync-history block at offset 384. Unknown bytes, trailing blocks and the
// file length are preserved; a missing/foreign file becomes a zeroed 1232-byte
// frpd buffer like the reference.
std::vector<std::uint8_t> protect_itunes_prefs_bytes(std::span<const std::uint8_t> existing,
                                                     const ProtectOptions& options);
// Reads, protects and atomically replaces iTunesPrefs, then refreshes
// iTunesPrefs.plist the way the reference does (protected binary as
// "iPodPrefs", rebuilt EstimatedDeviceTotals, sixteen standard arrays).
// Returns the state parsed from the written binary. Never touches anything
// outside iPod_Control/iTunes.
ITunesPrefs protect_from_itunes(const std::filesystem::path& device_root, ProtectOptions options = {});

} // namespace deintunes::ipod
