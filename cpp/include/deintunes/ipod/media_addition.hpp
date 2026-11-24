// SPDX-License-Identifier: MIT
#pragma once
#include "music_addition.hpp"

namespace deintunes::ipod {
// Device media kind. The values are the iTunesDB media_type flags shared by the
// retained Python writer and the parser, not an independent enumeration.
enum class MediaKind : std::uint32_t { music = 0x01, movie = 0x02, podcast = 0x04,
                                      audiobook = 0x08, tv_show = 0x40 };
constexpr bool is_video(MediaKind kind) noexcept {
    return kind == MediaKind::movie || kind == MediaKind::tv_show;
}

// One chapter marker as measured from the real media file or supplied by the
// caller. The value is a millisecond start position inside the track; the title
// is the chapter label shown on the device. This mirrors mhod_codec.hpp's
// Chapter without making the authoring header depend on the codec header.
struct MediaChapter {
    std::uint32_t start_ms = 0;
    std::string title;
};

// One new media item. Music uses only the common fields; podcasts and
// audiobooks additionally carry their MHOD text and playback flags.
// All facts must come from the real media-probe pipeline; nothing here reads,
// copies, converts or signs a file.
struct NewMediaTrack {
    MediaKind kind = MediaKind::music;
    std::string title, device_location, artist, album, album_artist, genre;
    std::string composer, comment, grouping, category, description, subtitle;
    std::string show_name, episode_id, network_name, keywords, sort_show, show_locale;
    std::string podcast_enclosure_url, podcast_rss_url;
    std::string filetype = "mp3";            // mp3, m4a, m4b, mp4, m4v
    std::string filetype_description;         // MHOD 6, for example "MPEG audio file"
    std::uint32_t size_bytes = 0, duration_ms = 0, bitrate_kbps = 0, sample_rate_hz = 44100;
    std::uint32_t year = 0, track_number = 0, total_tracks = 0, disc_number = 1, total_discs = 1;
    std::uint32_t season_number = 0, episode_number = 0;
    std::uint32_t bookmark_time_ms = 0;       // resume position written to MHIT +0x6C
    bool vbr = false, compilation = false;
    // ArtworkDB image ID this track points at; zero means "no artwork". The
    // link needs the extended MHIT header (database 0x2d/0x4f); a shorter
    // header is rejected instead of silently dropping the reference.
    std::uint32_t artwork_id = 0;
    std::uint32_t artwork_size = 0;           // source image size reported to the device
    // MHOD 17 chapter timeline. Empty means "no chapters"; at most 500 entries
    // with strictly increasing start positions are authored.
    std::vector<MediaChapter> chapters;
};

struct AddedMediaTrack {
    std::uint32_t track_id, album_id, artist_id;
    std::uint64_t track_persistent_id;
    MediaKind kind;
};

struct MediaAdditionOptions {
    explicit MediaAdditionOptions(std::int64_t clock_unix) : now_unix(clock_unix) {}
    std::int64_t now_unix;
    DeviceTimeContext device_time = DeviceTimeContext::utc();
    std::optional<std::string> new_playlist_title; // one new flat root playlist
    PersistentIdSource identity_source;
    LibraryIndexOptions library_indices;
    std::stop_token stop;
    // Dataset-5 browsing categories that receive the new tracks. Podcasts are
    // grouped into dataset 3 instead and therefore have no dataset-5 category.
    std::vector<std::uint32_t> music_categories{4};      // 4 = Music
    std::vector<std::uint32_t> audiobook_categories{5};  // 5 = Audiobooks
};

struct MediaBatchAdditionDraft {
    std::shared_ptr<const DatabaseContent> database;
    std::vector<AddedMediaTrack> tracks; // exactly input order
    std::optional<std::uint64_t> playlist_id;
    std::vector<SmartPlaylistChange> smart_playlists;
    // Dataset-5 category rows whose membership gained the new tracks.
    std::vector<std::uint64_t> finalized_category_playlists;
    // Ordinary podcast playlists rebuilt with grouped dataset-3 membership.
    std::vector<std::uint64_t> rebuilt_podcast_playlists;
    std::uint32_t added_podcast_groups = 0, removed_podcast_groups = 0;
    DatabaseReferenceReport references;
};

// Appends audio, movie and TV episode records in one common composition:
//   - one MHIT profile per database version with kind-specific media_type,
//     podcast/audiobook playback flags, file type, bookmark and MHOD text;
//   - plain album/artist identities shared across the batch;
//   - every existing dataset 2/3 master playlist plus library indices;
//   - optional one new flat root playlist;
//   - grouped dataset-3 membership for every ordinary podcast playlist;
//   - dataset-5 music/audiobook/movie/TV categories;
//   - a dependent live smart-playlist refresh and a reference report.
//
// 1..10,000 inputs, at most 100,000 resulting tracks and 64 MiB of input UTF-8.
// Validation happens before identity allocation; failure or cooperative
// cancellation returns no draft and does not touch the source snapshot.
// No file reads/copies, no signing, no compression and no device write.
MediaBatchAdditionDraft prepare_media_batch_addition(const DatabaseContent& source,
    std::span<const NewMediaTrack> tracks, const MediaAdditionOptions& options);
} // namespace deintunes::ipod
