// SPDX-License-Identifier: MIT
#include "sync_playlist_files.hpp"
#include "deintunes/ipod/blake2b.hpp"
#include <QString>
#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <system_error>

namespace deintunes::desktop::qt {
namespace {

// sync/_formats.py AUDIO_EXTENSIONS / VIDEO_EXTENSIONS.
constexpr std::array<std::string_view, 14> k_audio_extensions{
    ".mp3", ".m4a", ".m4p", ".m4b", ".aac", ".flac", ".wav",
    ".aif", ".aiff", ".ogg", ".opus", ".wma", ".aa", ".aax"};
constexpr std::array<std::string_view, 16> k_video_extensions{
    ".m4v", ".mp4", ".mov", ".mkv", ".avi", ".webm", ".wmv", ".mpg",
    ".mpeg", ".3gp", ".3g2", ".flv", ".mts", ".m2ts", ".ts", ".ogv"};
// sync_playlist_files.py:23.
constexpr std::array<std::string_view, 4> k_playlist_extensions{
    ".m3u", ".m3u8", ".pls", ".xspf"};

std::string ascii_lower(std::string_view text) {
    std::string lower(text);
    for (auto& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return lower;
}

std::string utf8_of(const std::filesystem::path& path) {
    const auto bytes = path.u8string();
    return std::string(bytes.begin(), bytes.end());
}

template <std::size_t Size>
bool in_set(std::string_view suffix, const std::array<std::string_view, Size>& set) {
    const auto lower = ascii_lower(suffix);
    return std::find(set.begin(), set.end(), lower) != set.end();
}

std::filesystem::path fs_path(const QString& text) {
    const auto utf8 = text.toUtf8();
    return path_from_utf8(std::string_view(utf8.constData(), static_cast<std::size_t>(utf8.size())));
}

// A file the sync may attach to a device playlist: an audio file, or a video file
// when the device supports video (sync_playlist_files.py:179-181).
bool is_media_path(const std::filesystem::path& file, bool include_video) {
    const auto suffix = utf8_of(file.extension());
    if (in_set(suffix, k_audio_extensions)) return true;
    return include_video && in_set(suffix, k_video_extensions);
}

// Python's str.title() for the stems the reference derives: the first cased
// character of every word becomes upper case, the rest lower case. Unicode is
// handled through Qt's character tables; a surrogate pair is never a cased
// character and therefore passes through unchanged.
std::string title_case(std::string_view text) {
    const auto source = QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
    QString result;
    result.reserve(source.size());
    bool previous_cased = false;
    for (const auto character : source) {
        const auto cased = character.isLetter();
        result += cased ? (previous_cased ? character.toLower() : character.toUpper()) : character;
        previous_cased = cased;
    }
    const auto utf8 = result.toUtf8();
    return std::string(utf8.constData(), static_cast<std::size_t>(utf8.size()));
}

// _should_skip_library_file of sync_playlist_files.py:175-176.
bool should_skip_file(std::string_view name) {
    return name.starts_with("._") || name == ".DS_Store";
}

bool allows_playlist_scan(const MediaFolderEntry& entry) {
    for (const auto& type : entry.mediaTypes)
        if (type.compare(QStringLiteral("playlists"), Qt::CaseInsensitive) == 0) return true;
    return false;
}

struct ScannedPlaylistFile {
    std::filesystem::path path;
    std::string key;
};

// _scan_playlist_files of sync_playlist_files.py:133-153: every supported playlist
// file of the allowed roots, deduplicated by stable path key and sorted by it.
// A folder that cannot be walked leaves the scan incomplete instead of failing it.
std::vector<ScannedPlaylistFile> scan_playlist_files(const std::vector<MediaFolderEntry>& roots,
                                                     SyncPlaylistDiscovery& discovery, const std::stop_token& stop) {
    std::vector<ScannedPlaylistFile> files;
    std::set<std::string> seen;
    const auto unreadable = [&](const std::filesystem::path& path) {
        discovery.incomplete = true;
        if (discovery.unreadable_path.empty()) discovery.unreadable_path = utf8_of(path);
    };
    for (const auto& entry : roots) {
        if (stop.stop_requested()) {
            discovery.incomplete = true;
            break;
        }
        if (!allows_playlist_scan(entry)) continue;
        const auto root = fs_path(entry.directory);
        const auto collect = [&](const std::filesystem::path& file) {
            const auto name = utf8_of(file.filename());
            if (should_skip_file(name)) return;
            if (!in_set(utf8_of(file.extension()), k_playlist_extensions)) return;
            auto key = stable_path_key(file);
            if (!seen.insert(key).second) return;
            files.push_back({file, std::move(key)});
        };
        std::error_code error;
        if (entry.recurse) {
            std::filesystem::recursive_directory_iterator iterator(
                root, error);
            const std::filesystem::recursive_directory_iterator end;
            if (error) {
                unreadable(root);
                continue;
            }
            while (iterator != end) {
                if (stop.stop_requested()) {
                    discovery.incomplete = true;
                    return files;
                }
                const auto path = iterator->path();
                const auto is_directory = iterator->is_directory(error);
                if (error) {
                    unreadable(path);
                    error.clear();
                } else if (is_directory) {
                    if (iterator->path().filename() == L".AppleDouble")
                        iterator.disable_recursion_pending();
                } else {
                    collect(iterator->path());
                }
                iterator.increment(error);
                if (error) {
                    unreadable(path);
                    break;
                }
            }
        } else {
            std::filesystem::directory_iterator iterator(
                root, error);
            const std::filesystem::directory_iterator end;
            if (error) {
                unreadable(root);
                continue;
            }
            while (iterator != end) {
                if (stop.stop_requested()) {
                    discovery.incomplete = true;
                    return files;
                }
                const auto path = iterator->path();
                if (iterator->is_regular_file(error) && !error) collect(path);
                if (error) unreadable(path);
                error.clear();
                iterator.increment(error);
                if (error) {
                    unreadable(root);
                    break;
                }
            }
        }
    }
    std::sort(files.begin(), files.end(),
              [](const ScannedPlaylistFile& left, const ScannedPlaylistFile& right) {
                  return left.key < right.key;
              });
    return files;
}

} // namespace

bool is_sync_playlist_extension(std::string_view extension) {
    return in_set(extension, k_playlist_extensions);
}

bool is_sync_playlist_file(const std::filesystem::path& file) {
    return in_set(utf8_of(file.extension()), k_playlist_extensions);
}

std::string sync_playlist_title_from_path(const std::filesystem::path& file) {
    // _derive_name of playlist_parser.py:130-133.
    auto stem = utf8_of(file.stem());
    std::replace(stem.begin(), stem.end(), '_', ' ');
    std::replace(stem.begin(), stem.end(), '-', ' ');
    constexpr std::string_view whitespace = " \t\r\n\f\v";
    const auto first = stem.find_first_not_of(whitespace);
    if (first == std::string::npos) return "Imported Playlist";
    const auto last = stem.find_last_not_of(whitespace);
    auto title = title_case(std::string_view(stem).substr(first, last - first + 1));
    return title.empty() ? "Imported Playlist" : title;
}

std::uint64_t sync_playlist_file_id_from_key(std::string_view stable_key) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(stable_key.data());
    const auto digest = ipod::blake2b_40(std::span<const std::uint8_t>(bytes, stable_key.size()));
    return (k_managed_playlist_prefix << k_managed_playlist_shift) | digest;
}

std::uint64_t sync_playlist_file_id(const std::filesystem::path& file) {
    return sync_playlist_file_id_from_key(stable_path_key(file));
}

bool is_managed_sync_playlist_id(std::uint64_t playlist_id) {
    return (playlist_id >> k_managed_playlist_shift) == k_managed_playlist_prefix;
}

SyncPlaylistDiscovery discover_sync_playlist_files(const std::vector<MediaFolderEntry>& roots,
                                                   bool include_video, std::stop_token stop,
                                                   const SyncPlaylistProgress& progress) {
    // discover_sync_playlist_files of sync_playlist_files.py:71-130.
    SyncPlaylistDiscovery discovery;
    const auto files = scan_playlist_files(roots, discovery, stop);
    discovery.source_playlist_ids.reserve(files.size());
    for (const auto& file : files)
        discovery.source_playlist_ids.push_back(sync_playlist_file_id_from_key(file.key));

    // The files are parsed first so the entry count is known before the first
    // reference is resolved: a large library gets a real total, not a per-file
    // guess (planning_stages.py:159-205 reports the same two steps).
    struct ParsedFile {
        std::vector<std::string> raw_paths;
        bool parsed = false;
    };
    std::vector<ParsedFile> parsed(files.size());
    std::size_t total_entries = 0;
    for (std::size_t index = 0; index < files.size(); ++index) {
        if (stop.stop_requested()) {
            discovery.incomplete = true;
            break;
        }
        if (progress) progress("scan", index + 1, files.size());
        try {
            parsed[index].raw_paths = parse_playlist(files[index].path);
            parsed[index].parsed = true;
            total_entries += parsed[index].raw_paths.size();
        } catch (const std::exception&) {
            discovery.incomplete = true;
            if (discovery.unreadable_path.empty()) discovery.unreadable_path = utf8_of(files[index].path);
        }
    }

    std::set<std::string> seen_media;
    std::size_t resolved_entries = 0;
    for (std::size_t index = 0; index < files.size(); ++index) {
        const auto& file = files[index];
        if (stop.stop_requested()) {
            discovery.incomplete = true;
            break;
        }
        if (!parsed[index].parsed) continue;
        SyncPlaylistFile playlist;
        playlist.source_path = file.key;
        playlist.playlist_id = sync_playlist_file_id_from_key(file.key);
        playlist.title = sync_playlist_title_from_path(file.path);
        playlist.total_entries = parsed[index].raw_paths.size();
        for (const auto& raw_path : parsed[index].raw_paths) {
            if (progress) progress("entries", ++resolved_entries, total_entries);
            if (stop.stop_requested()) {
                discovery.incomplete = true;
                return discovery;
            }
            if (!is_media_path(path_from_utf8(raw_path), include_video)) {
                ++playlist.skipped_entries;
                playlist.skipped_paths.push_back(raw_path);
                continue;
            }
            const auto resolved = resolve_existing_playlist_path(raw_path);
            if (!resolved) {
                ++playlist.skipped_entries;
                playlist.skipped_paths.push_back(raw_path);
                continue;
            }
            auto normalized = stable_path_key(path_from_utf8(*resolved));
            playlist.items.push_back({normalized});
            playlist.media_paths.push_back(normalized);
            if (seen_media.insert(normalized).second)
                discovery.media_paths.push_back(std::move(normalized));
        }
        discovery.playlists.push_back(std::move(playlist));
    }
    return discovery;
}

} // namespace deintunes::desktop::qt
