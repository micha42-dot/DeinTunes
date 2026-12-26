// SPDX-License-Identifier: MIT
#pragma once
#include "database_compression.hpp"
#include "device_models.hpp"
#include "media_transfer.hpp"
#include "playcounts.hpp"
#include <array>
#include <filesystem>
#include <functional>
#include <string>

namespace deintunes::ipod {
// Read-only device inspection. Nothing here writes to the device.
struct DeviceIdentity {
    std::string firewire_guid_hex, serial_number, model_number;
    std::vector<std::uint8_t> firewire_id; // decoded GUID; empty when absent or zero
};
struct DeviceInfo {
    std::filesystem::path root, ipod_control, device_dir, itunes_dir, database_path;
    DeviceIdentity identity;
    // Identified from SysInfo ModelNumStr; absent when the model table has no
    // entry. Never guessed from the capacity or the database version.
    std::optional<DeviceModel> model;
    std::uint16_t hashing_scheme = 0; // 0 none, 1 HASH58, 2 HASH72, 3 HASHAB
    // The HASH72 signing material from iPod_Control/Device/HashInfo. It is a
    // plain file on the device, not a USB query (device/info.py:1356-1374);
    // `has_hash72_info` stays false when the file is missing or unreadable.
    std::array<std::uint8_t, 20> hash72_uuid{};
    std::array<std::uint8_t, 12> hash72_random{};
    std::array<std::uint8_t, 16> hash72_iv{};
    bool has_hash72_info = false;
    std::uint32_t database_version = 0;
    std::uint16_t platform = 0;
    bool compressed = false; // iTunesCDB envelope (mhbd flag 2)
    bool has_database = false;
};
// Reads iPod_Control/Device/SysInfo and the database header. A path without
// iPod_Control is rejected. No file is created or modified.
DeviceInfo inspect_device(const std::filesystem::path& root,
    std::uintmax_t max_bytes = 512ULL * 1024 * 1024);

// Reads only iPod_Control/Device/SysInfo and resolves the model row. Cheap
// enough for UI refreshes because it never opens the database. Nullopt when
// SysInfo is missing or the model table has no entry.
std::optional<DeviceModel> read_device_model(const std::filesystem::path& ipod_control,
    std::uintmax_t max_bytes = 256ULL * 1024);

// Exclusive advisory writer lock inside iPod_Control. A second live writer is
// rejected; the file is removed by the destructor. A stale lock after a crash
// must be removed deliberately by the user, never silently.
class DeviceLock {
public:
    explicit DeviceLock(std::filesystem::path ipod_control);
    ~DeviceLock();
    DeviceLock(const DeviceLock&) = delete;
    DeviceLock& operator=(const DeviceLock&) = delete;
    const std::filesystem::path& path() const noexcept { return path_; }
private:
    std::filesystem::path path_;
};

// One complete file for iPod_Control/Artwork: an .ithmb shard or ArtworkDB.
// The name is a bare basename; path separators are rejected. An existing file
// is replaced (backed up and restored on failure), which is how the retained
// writer rotates artwork shards.
struct ArtworkFile {
    std::string filename;
    std::vector<std::uint8_t> bytes;
};
struct TransferCommitRequest {
    std::vector<std::filesystem::path> staged_files;  // parallel to device_locations
    std::vector<std::string> device_locations;        // ":iPod_Control:Music:F00:NAME.ext"
    std::vector<std::uint8_t> database;               // unsigned draft from the author
    std::vector<ArtworkFile> artwork;                 // written before the database
    std::span<const std::uint8_t> expected_source;    // decoded database the draft was made from
    std::vector<std::string> remove_locations;       // unreferenced payloads, after the database swap
    // For append-only cover batches, require unchanged ArtworkDB bytes and
    // fresh shard names under the writer lock. An empty snapshot means absent.
    std::optional<std::vector<std::uint8_t>> expected_artwork;
};
struct TransferCommitResult {
    std::filesystem::path backup, database;
    std::size_t files_written = 0;
    std::size_t artwork_files_written = 0;
    bool compressed = false;
    std::uint16_t hashing_scheme = 0;
    std::size_t files_removed = 0;
    std::vector<std::filesystem::path> cleanup_errors;
};
// Writes the staged payload and then the database. Order:
//   1. take the writer lock; 2. validate the request against the device;
//   3. compress (when the device uses iTunesCDB) and sign; 4. verify the
//      signature; 5. copy payload files to their device paths; 6. write the
//      artwork files (shards before ArtworkDB, each verified before replacing
//      and backed up); 7. keep one database backup, write a temporary file,
//      re-read and parse it, then replace the database atomically;
//   8. clean up approved, unreferenced payloads and release the lock.
// Before the swap, failure or cancellation rolls back new payloads and artwork.
// After the swap, cleanup failures leave unreferenced media and are reported.
// Existing media payload files are never overwritten. HASH72 devices are signed
// and verified (hash72.hpp); HASHAB devices are rejected explicitly: their
// signature needs the device's USB UUID and the HASHAB master key, and the only
// reference that ships with the port is a WASM blob without sources
// (DESKTOP-PLAN.md §45).
TransferCommitResult commit_transfer(const DeviceInfo& device, const TransferCommitRequest& request,
    std::stop_token stop = {},
    const std::function<void(std::size_t, std::uintmax_t)>& copied = {});

// Folding the device's own session deltas back into the database.
struct PlayCountCommitResult {
    bool committed = false;
    std::size_t entries = 0, changed_tracks = 0, plays = 0, skips = 0, ratings = 0;
    std::filesystem::path backup;
    std::vector<std::string> cleared; // device-generated sync state that was removed
    std::uint16_t hashing_scheme = 0;
};
// Folds the device's Play Counts into iTunesDB and then deletes the
// device-generated sync state (Play Counts, iTunesStats, PlayCounts.plist,
// OTGPlaylistInfo) — exactly what the retained reference does after committing
// the deltas. The file is read here, never passed in, so a stale snapshot can
// never be folded twice.
// Order: 1. take the writer lock; 2. read the Play Counts file (absent, broken
// or without any delta means nothing happens at all); 3. read and parse the
// database as it is on disk; 4. plan the record replacements; 5. compress and
// sign; 6. keep one backup, write a temporary file, re-read and compare it, then
// replace the database; 7. clear the sync state. A failed replacement restores
// the previous database; the sync state is only touched once it is in place.
PlayCountCommitResult commit_play_counts(const DeviceInfo& device, const DeviceTimeContext& time,
    std::stop_token stop = {});

// A database-only edit never creates/removes media files. The decoded source
// must still match the reviewed snapshot under the writer lock. Track IDs,
// persistent identities and file locations must remain unchanged. This is the
// commit route for playlist and metadata edits, not the media-removal API.
struct DatabaseEditCommitResult { std::filesystem::path backup, database; };
DatabaseEditCommitResult commit_database_edit(const DeviceInfo& device,
    std::span<const std::uint8_t> expected_source, std::span<const std::uint8_t> replacement,
    std::stop_token stop = {});

// Removing tracks: the database is replaced first, the payload files follow.
struct RemovalCommitRequest {
    std::vector<std::uint8_t> database;         // unsigned draft from the author
    std::vector<std::string> device_locations;  // ":iPod_Control:Music:F00:NAME.ext"
};
struct RemovalCommitResult {
    std::filesystem::path backup, database;
    std::size_t files_removed = 0;
    std::uint16_t hashing_scheme = 0;
};
// Order: 1. take the writer lock; 2. validate the request against the device;
// 3. compress and sign; 4. keep one backup, write a temporary file, re-read and
// compare it, then replace the database; 5. delete the payload files and any
// folder that became empty. The database goes first on purpose: a failed
// deletion leaves an unreferenced file, while the opposite order would leave a
// database that points at missing media. A failed replacement restores the
// previous database and deletes nothing.
RemovalCommitResult commit_removal(const DeviceInfo& device, const RemovalCommitRequest& request,
    std::stop_token stop = {});
} // namespace deintunes::ipod
