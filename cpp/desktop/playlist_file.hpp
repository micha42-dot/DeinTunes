// SPDX-License-Identifier: MIT
// Local M3U/M3U8 playlists. Reference: retained iOpenPod application/m3u_edit.py
// plus sync/playlist_parser.py (_resolve_path, _parse_m3u) and
// sync/path_identity.py (stable_path_key).
//
// The editor keeps everything a media player wrote: comments, EXTINF/EXTGRP/
// EXT-VLC groups, entries whose files are gone and the original text encoding
// and newline style. Only the requested membership changes are applied, and the
// file is replaced atomically.
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// Canonical case-normalized absolute key for a local path; equal keys mean the
// same file. Mirrors os.path.normcase(str(Path(path).resolve())).
std::string stable_path_key(const std::filesystem::path& path);

// UTF-8 text as a filesystem path. Windows converts through UTF-16, so umlauts
// and CJK names survive instead of being read in the ANSI code page.
std::filesystem::path path_from_utf8(std::string_view text);

// Absolute path for one playlist entry, or nullopt for blank input and
// http(s) URLs. Handles surrounding quotes, file:// URIs, percent escapes and
// relative entries against `base_dir`. Never touches the filesystem.
std::optional<std::string> resolve_playlist_entry(std::string_view raw,
                                                  const std::filesystem::path& base_dir);

// Absolute entries of an .m3u/.m3u8 file in file order; comments and blank
// lines are skipped. Throws std::invalid_argument for other extensions.
std::vector<std::string> parse_m3u(const std::filesystem::path& file);

// Same for every supported format: .m3u/.m3u8, .pls (FileN=) and .xspf
// (<trackList><track><location>). Streams are omitted like the reference.
std::vector<std::string> parse_playlist(const std::filesystem::path& file);

// First existing file for one playlist entry: plain paths, surrounding quotes,
// percent escapes, file:// URIs (including UNC netloc forms) and Windows drive
// spellings are tried in the reference order. nullopt when nothing exists.
std::optional<std::string> resolve_existing_playlist_path(std::string_view raw);

// Adds and/or removes entries and returns the playlist as it is after the edit.
// `remove` matches by path identity, `add` entries must exist and keep their
// filesystem form. Unrelated lines, groups of removed entries and unknown tags
// stay untouched. Nothing is written when the text would not change; otherwise
// the file is replaced only if it did not change underneath us.
std::vector<std::string> edit_m3u(const std::filesystem::path& file,
                                  const std::vector<std::filesystem::path>& add = {},
                                  const std::vector<std::filesystem::path>& remove = {});

} // namespace deintunes::desktop::qt
