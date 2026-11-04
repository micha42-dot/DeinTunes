// SPDX-License-Identifier: MIT
#pragma once
#include "database_compression.hpp"
#include "device_models.hpp"
#include "media_transfer.hpp"
#include <filesystem>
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
};
struct TransferCommitResult {
    std::filesystem::path backup, database;
    std::size_t files_written = 0;
    std::size_t artwork_files_written = 0;
    bool compressed = false;
    std::uint16_t hashing_scheme = 0;
};
// Writes the staged payload and then the database. Order:
//   1. take the writer lock; 2. validate the request against the device;
//   3. compress (when the device uses iTunesCDB) and sign; 4. verify the
//      signature; 5. copy payload files to their device paths; 6. write the
//      artwork files (shards before ArtworkDB, each verified before replacing
//      and backed up); 7. keep one database backup, write a temporary file,
//      re-read and parse it, then replace the database atomically;
//   8. release the lock.
// Any failure or cancellation removes new payload files, restores replaced
// artwork files, restores the previous database and deletes temporary files.
// Existing media payload files are never overwritten. HASH72/HASHAB devices are
// rejected explicitly: their signatures need the USB device UUID/HASHAB master
// key, which is not ported yet.
TransferCommitResult commit_transfer(const DeviceInfo& device, const TransferCommitRequest& request,
    std::stop_token stop = {});
} // namespace deintunes::ipod
