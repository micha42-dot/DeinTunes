// SPDX-License-Identifier: MIT
// Local playlist definitions of the host, in the reference's SQLite store.
//
// Reference: application/local_playlists.py:29-52 (LocalPlaylistStore): table
// "playlists (id INTEGER PRIMARY KEY, payload TEXT NOT NULL)", one JSON payload
// per playlist, ids drawn as `secrets.randbits(61) | (1 << 61)`. The payload is
// kept as text, so keys the port does not interpret (smart_playlist_rules,
// local_order, source_path, …) survive unchanged.
#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace deintunes::desktop::qt {

// <library dir>/playlists.sqlite3 next to the PC index and the playback journal
// (local_playlists.py:31).
std::filesystem::path playlists_database_path();

// The id rule of local_playlists.py:42.
std::int64_t new_playlist_id();

struct LocalPlaylist {
    std::int64_t id = 0;
    // The stored payload exactly as written.
    std::string payload;
    // payload["Title"], empty when the payload carries none.
    std::string title;
};

// SQLite store with the retained schema. Every call opens the file, so the store
// never keeps a handle open while another tool writes.
class PlaylistStore {
public:
    explicit PlaylistStore(std::filesystem::path path = playlists_database_path());
    ~PlaylistStore();
    PlaylistStore(const PlaylistStore&) = delete;
    PlaylistStore& operator=(const PlaylistStore&) = delete;

    // Creates the directory and the table like the reference
    // (CREATE TABLE IF NOT EXISTS).
    bool open(std::string& error);
    void close();
    bool opened() const;

    // All playlists ordered by id (local_playlists.py:36-38).
    std::vector<LocalPlaylist> all();

    // Stores the payload under its "playlist_id"; a payload without one gets a
    // fresh id of the reference's range, which is written into the payload
    // (local_playlists.py:40-47). Returns the id, or 0 on failure.
    std::int64_t save(const std::string& payload_json, std::string& error);
    bool remove(std::int64_t id, std::string& error);

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    struct Impl;
    std::filesystem::path path_;
    std::unique_ptr<Impl> impl_;
};

} // namespace deintunes::desktop::qt
