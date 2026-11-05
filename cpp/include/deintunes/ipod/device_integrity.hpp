// SPDX-License-Identifier: MIT
// Read-only device consistency check. Reference: retained iOpenPod
// sync/integrity.py and sync/ipod_track_paths.py.
#pragma once
#include "metadata.hpp"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::ipod {

// One iTunesDB track whose Location names no readable file on the device.
struct MissingIntegrityFile {
    std::uint32_t track_id = 0;    // MHIT track_id (32-bit), 0 when absent
    std::uint64_t db_track_id = 0; // MHIT db_track_id (64-bit persistent ID)
    std::string title;             // MHOD 1, empty when absent
    std::string location;          // MHOD 2 as stored in the database
    std::filesystem::path expected; // resolved on-device path
};

// One iOpenPod.json entry whose db_track_id is no longer in the iTunesDB.
struct StaleIntegrityMapping {
    std::string fingerprint;
    std::uint64_t db_track_id = 0;
};

struct IntegrityLimits {
    std::size_t tracks = 300000;
    std::size_t issues = 100000;
    std::size_t scanned_files = 1000000;
};

// Result of the three reference checks. Nothing here modifies the device.
struct IntegrityReport {
    std::vector<MissingIntegrityFile> missing_files;
    std::vector<StaleIntegrityMapping> stale_mappings;
    std::vector<std::filesystem::path> orphan_files;
    // iOpenPod.json exists but cannot be parsed; the reference asks for a
    // guarded rebuild under the device writer, never an in-place rewrite here.
    bool mapping_rebuild_required = false;
    // A reporting or scan budget was reached; the report is incomplete.
    bool truncated = false;
    std::vector<std::string> errors;
    bool is_clean() const {
        return !mapping_rebuild_required && !truncated && missing_files.empty() &&
               stale_mappings.empty() && orphan_files.empty() && errors.empty();
    }
    // The reference's user-facing sentence ("Integrity check passed ..." or the
    // counted issue list).
    std::string summary() const;
};

// Reads the iTunesDB, resolves every Location and scans iPod_Control/Music/F**
// for media not referenced by the database. Read-only: no repair, no deletion,
// no signature or capability check.
IntegrityReport check_device_integrity(const std::filesystem::path& device_root,
                                       IntegrityLimits limits = {}, std::stop_token stop = {});

// Mapping snapshot: fingerprint -> the db_track_ids stored under it.
struct MappingIds {
    std::string fingerprint;
    std::vector<std::uint64_t> db_track_ids;
};
// std::nullopt when the file cannot be read; parse failures throw.
std::optional<std::vector<MappingIds>> read_mapping_db_track_ids(
    const std::filesystem::path& file, std::uintmax_t max_bytes = 64ULL * 1024 * 1024);
// Strict JSON reader for the shape MappingFile writes:
// {"version":6,...,"tracks":{<fingerprint>:[{"db_track_id":<int>,...}]}}.
std::vector<MappingIds> parse_mapping_json(std::string_view json,
                                           std::size_t max_entries = 1000000);

// Device location text -> path below `device_root`, or nullopt when the form is
// unsafe. Mirrors the reference resolver: ":iPod_Control:Music:F00:name.mp3",
// POSIX/Windows absolute paths containing iPod_Control and file:// URIs.
// Traversal segments, NUL bytes and paths escaping the device are rejected.
std::optional<std::filesystem::path> resolve_device_track_path(
    const std::filesystem::path& device_root, std::string_view location);

} // namespace deintunes::ipod
