// SPDX-License-Identifier: MIT
// First writer for the PC media index. It produces the same SQLite schema and
// the same collection key as the retained Python MediaIndex, so both
// applications can read what the other wrote.
#pragma once
#include "deintunes/desktop/library.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace deintunes::desktop::qt {

struct HostImportResult {
    std::size_t candidates = 0;   // files with a supported extension
    std::size_t tracks_written = 0;
    std::size_t skipped = 0;      // unreadable, implausible or unsupported
    std::string configuration;    // snapshot key of the written collection
};

// "C:\Music" -> "c:\music" on Windows, exactly like os.path.normcase(abspath()).
std::string index_path_key(const std::filesystem::path& path);
// Cache stamp of one file: "v1:<mtime_ns>:<size>".
std::string file_stamp(const std::filesystem::path& path);
// Python-compatible collection key: SHA-256 over the sorted-key JSON settings.
std::string configuration_key(const std::filesystem::path& folder, bool recurse);

// Opens or creates `index`, scans `folder` for MP3/M4A/M4B, writes one row per
// readable track and one snapshot row, all in one transaction. Existing rows are
// updated in place, never deleted. Cancellation or any error rolls the whole
// import back and leaves the previous snapshot untouched.
HostImportResult import_media_folder(const std::filesystem::path& index,
                                     const std::filesystem::path& folder, bool recurse = true,
                                     std::stop_token stop = {});

} // namespace deintunes::desktop::qt
