// SPDX-License-Identifier: MIT
#pragma once
#include "device_identities.hpp"
#include "library_index.hpp"
#include "smart_refresh.hpp"

namespace deintunes::ipod {
struct NewMp3Track {
    std::string title, device_location, artist, album, album_artist, genre;
    std::uint32_t size_bytes = 0, duration_ms = 0, bitrate_kbps = 0, sample_rate_hz = 44100;
    std::uint32_t year = 0, track_number = 0, total_tracks = 0, disc_number = 1, total_discs = 1;
    bool vbr = false;
};
struct MusicAdditionOptions {
    explicit MusicAdditionOptions(std::int64_t clock_unix) : now_unix(clock_unix) {}
    std::int64_t now_unix;
    DeviceTimeContext device_time = DeviceTimeContext::utc();
    std::optional<std::string> new_playlist_title; // A new root playlist containing all added tracks in input order.
    PersistentIdSource identity_source;
    LibraryIndexOptions library_indices;
    std::stop_token stop;
};
struct MusicAdditionDraft {
    std::shared_ptr<const DatabaseContent> database;
    std::uint32_t track_id, album_id, artist_id;
    std::uint64_t track_persistent_id;
    std::optional<std::uint64_t> playlist_id;
    std::vector<SmartPlaylistChange> smart_playlists;
    // Firmware/category evaluation remains a separate device-profile step.
    std::vector<std::uint64_t> category_playlists_to_finalize;
    DatabaseReferenceReport references;
};
struct AddedMusicTrack {
    std::uint32_t track_id, album_id, artist_id;
    std::uint64_t track_persistent_id;
};
struct MusicBatchAdditionDraft {
    std::shared_ptr<const DatabaseContent> database;
    std::vector<AddedMusicTrack> tracks; // Exactly input order; existing tracks are not repeated here.
    std::optional<std::uint64_t> playlist_id;
    std::vector<SmartPlaylistChange> smart_playlists;
    std::vector<std::uint64_t> category_playlists_to_finalize;
    DatabaseReferenceReport references;
};
// One common composition + smart refresh, rather than one full rewrite per file.
// 1..10,000 inputs, at most 100,000 resulting tracks and 64 MiB of input UTF-8.
// Validates the entire request before allocating identities; duplicate paths
// within the batch or against the source reject the whole job. Album/artist
// identities are shared across new tracks. Failure/cancellation returns no draft.
// Same MP3 profile and device-write limitations as the single-track entry point.
MusicBatchAdditionDraft prepare_music_batch_addition(const DatabaseContent& source,
    std::span<const NewMp3Track> tracks, const MusicAdditionOptions& options);
// First authoring profile: MP3 music, database versions 0x19/0x2d/0x4f.
// Appends a real MHIT, resolves exact plain album/artist identities or authors
// new MHIA/MHII rows, updates flat masters + their library indices, optionally
// adds one normal primary playlist, then refreshes eligible live smart lists.
// Existing record identities and unrelated opaque data survive. Ambiguous source
// text, unsupported master layouts, duplicate device paths and invalid sources
// abort the job. Input facts must come from the later real media-probe pipeline.
// No file reads/copies, signing, device activation, confirmation or write readiness.
MusicAdditionDraft prepare_music_addition(const DatabaseContent& source, const NewMp3Track& track,
    const MusicAdditionOptions& options);
}
