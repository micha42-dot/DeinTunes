// SPDX-License-Identifier: MIT
// First writer for the PC media index. It produces the same SQLite schema and
// the same collection key as the retained Python MediaIndex, so both
// applications can read what the other wrote.
#pragma once
#include "deintunes/desktop/library.hpp"
#include <cstdint>
#include <filesystem>
#include <span>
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
// `media_types` mirrors the reference "media_types" list; it defaults to the
// audio-only collection the retained application wrote before video support.
std::string configuration_key(const std::filesystem::path& folder, bool recurse,
                              const std::vector<std::string>& media_types = {"music"});

// Opens or creates `index`, scans `folder` for MP3/M4A/M4B/MP4/M4V, writes one
// row per readable track and one snapshot row, all in one transaction. Existing
// rows are updated in place, never deleted. Cancellation or any error rolls the
// whole import back and leaves the previous snapshot untouched.
//
// Video files (.mp4/.m4v) are probed through the MP4 movie header for duration
// and the "stik" tag for kind (movie/tv_show/music_video); no codec decoding or
// ffprobe is required for these native containers. Other video containers that
// need transcoding are outside this index's scope. Photo import is deferred to
// the dedicated photo database module (Photos/Photo Database), matching the
// reference's separate photos.py path; the PC index only handles audio/video.
HostImportResult import_media_folder(const std::filesystem::path& index,
                                     const std::filesystem::path& folder, bool recurse = true,
                                     std::stop_token stop = {},
                                     const std::vector<std::string>& media_types = {"music"});

// Adds explicit files to the PC index. Each file joins the collection of its own
// folder — the same key a folder import of that folder produces — so a later
// folder import extends that collection instead of creating a second one, and
// the file import never shortens it. Files from several folders land in several
// collections; `configuration` names the first, which is the one to open.
HostImportResult import_media_files(const std::filesystem::path& index,
                                    const std::vector<std::filesystem::path>& files,
                                    std::stop_token stop = {},
                                    const std::vector<std::string>& media_types = {"music"});

// Maintenance of an existing PC index, mirroring the retained MediaIndex API.
// Paths use the same key as the writer (index_path_key).
// MediaIndex.set_checked: 0/1 in the `unchecked` column.
void set_index_checked(const std::filesystem::path& index,
                       std::span<const std::filesystem::path> paths, bool checked);
// MediaIndex.invalidate: clears the stamp so the next scan re-reads the entry.
void invalidate_index_entries(const std::filesystem::path& index,
                              std::span<const std::filesystem::path> paths);
// MediaIndex.record_play: one local play and the wall-clock timestamp.
void record_index_play(const std::filesystem::path& index, const std::filesystem::path& path);
// Explicit removal of rows (the reference re-scans instead, so this is a
// deliberate user action). Returns the number of removed rows.
std::size_t remove_index_entries(const std::filesystem::path& index,
                                 std::span<const std::filesystem::path> paths);

} // namespace deintunes::desktop::qt
