// SPDX-License-Identifier: MIT
// Playlist files of the configured media folders and the managed identities the
// retained sync assigns to them. Reference: sync/sync_playlist_files.py (scan,
// id rule, path keys) plus sync/playlist_parser.py (_derive_name) and
// sync/path_identity.py (stable_path_key). Nothing here writes a device, a
// playlist file or the host database.
#pragma once
#include "playlist_file.hpp"
#include "sync_policy.hpp"
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// sync_playlist_files.py:24 — the "_source" marker of every managed playlist.
inline constexpr const char* k_sync_playlist_source = "sync_playlist_file";

// The managed id occupies the top 24 bits; the low 40 bits are a BLAKE2b digest
// of the playlist file's stable path key (sync_playlist_files.py:26-27).
inline constexpr std::uint64_t k_managed_playlist_prefix = 0x494F50ULL;
inline constexpr int k_managed_playlist_shift = 40;

// The playlist formats the retained parser understands: .m3u/.m3u8/.pls/.xspf.
// The argument is a bare extension with its dot, case-insensitive.
bool is_sync_playlist_extension(std::string_view extension);
bool is_sync_playlist_file(const std::filesystem::path& file);

// playlist_parser.py:130-133 — the file stem with '_' and '-' turned into
// spaces, stripped, title-cased, and "Imported Playlist" when nothing remains.
// The result is UTF-8. Casing follows Python's str.title(): the first cased
// character of every word is upper case and the remaining cased ones lower.
std::string sync_playlist_title_from_path(const std::filesystem::path& file);

// The managed playlist id of a source playlist file. Deterministic for a given
// path: stable path key, UTF-8 bytes, BLAKE2b digest size 5 read big-endian,
// shifted under the managed prefix. Two spellings of the same file share an id.
std::uint64_t sync_playlist_file_id(const std::filesystem::path& file);
// Same rule for an already normalized key, so a planner can re-derive an id
// without touching the filesystem.
std::uint64_t sync_playlist_file_id_from_key(std::string_view stable_key);
// True when the top 24 bits carry the managed prefix (sync_playlist_files.py:66-68).
bool is_managed_sync_playlist_id(std::uint64_t playlist_id);

struct SyncPlaylistItem {
    // Stable path key of the referenced media file.
    std::string source_path;
};

struct SyncPlaylistFile {
    std::string source_path;      // stable path key of the playlist file itself
    std::uint64_t playlist_id = 0;
    std::string title;
    std::vector<SyncPlaylistItem> items;
    std::vector<std::string> media_paths;
    std::size_t total_entries = 0;   // entries the file really contained
    std::size_t skipped_entries = 0; // unsupported, missing or unresolved entries
    std::vector<std::string> skipped_paths;
};

struct SyncPlaylistDiscovery {
    std::vector<SyncPlaylistFile> playlists;
    // Referenced media files, unique, in first-seen order.
    std::vector<std::string> media_paths;
    // Managed ids of every scanned playlist file, in scan order. A file that
    // cannot be parsed still carries its id, exactly like the reference.
    std::vector<std::uint64_t> source_playlist_ids;
    // True when a folder could not be walked; the scan then keeps what it has.
    bool incomplete = false;
    std::string unreadable_path;
};

// Reports the scan of the configured playlist folders. `stage` is "scan" while
// the files are read and "entries" while their references are resolved; `done`
// counts towards `total`. Reference: planning_stages.py:159-205, which reports
// the same two steps to its progress panel.
using SyncPlaylistProgress =
    std::function<void(std::string_view stage, std::size_t done, std::size_t total)>;

// sync_playlist_files.py:71-130 — scans the roots whose media types include
// "playlists", parses every supported playlist file and resolves its entries to
// existing files. Parsers omit streams. Unsupported or missing local entries
// are retained as skipped paths for review. A file that cannot be parsed is
// skipped; the rest of the scan continues. `include_video` admits video entries.
// A cancelled `stop` keeps what was scanned and marks the result incomplete.
SyncPlaylistDiscovery discover_sync_playlist_files(const std::vector<MediaFolderEntry>& roots,
                                                   bool include_video, std::stop_token stop = {},
                                                   const SyncPlaylistProgress& progress = {});

} // namespace deintunes::desktop::qt
