// SPDX-License-Identifier: MIT
// The retained MP3 entry point is an adapter over the generalized media
// author. Its observable output stays byte-identical to the Python writer:
// it does not finalize device categories and never groups podcast lists.
#include "deintunes/ipod/music_addition.hpp"
#include "media_authoring.hpp"

namespace deintunes::ipod {
namespace {
MediaAdditionOptions options_for(const MusicAdditionOptions& source) {
    MediaAdditionOptions options(source.now_unix);
    options.device_time = source.device_time;
    options.new_playlist_title = source.new_playlist_title;
    options.identity_source = source.identity_source;
    options.library_indices = source.library_indices;
    options.stop = source.stop;
    return options;
}
NewMediaTrack media_track(const NewMp3Track& source) {
    NewMediaTrack track;
    track.kind = MediaKind::music;
    track.title = source.title;
    track.device_location = source.device_location;
    track.artist = source.artist;
    track.album = source.album;
    track.album_artist = source.album_artist;
    track.genre = source.genre;
    track.filetype = "mp3";
    track.size_bytes = source.size_bytes;
    track.duration_ms = source.duration_ms;
    track.bitrate_kbps = source.bitrate_kbps;
    track.sample_rate_hz = source.sample_rate_hz;
    track.year = source.year;
    track.track_number = source.track_number;
    track.total_tracks = source.total_tracks;
    track.disc_number = source.disc_number;
    track.total_discs = source.total_discs;
    track.vbr = source.vbr;
    return track;
}
// The MP3 adapter keeps the historical contract: dataset-5 categories are
// reported as still to be finalized, never modified here.
std::vector<std::uint64_t> pending_categories(const DatabaseContent& database) {
    std::vector<std::uint64_t> result;
    for (const auto& row : database.playlists) {
        if (row.dataset_type != 5) continue;
        const auto type = database.field(row.record.chunk, "mhsd5_type");
        if (type && std::holds_alternative<std::uint64_t>(*type) && std::get<std::uint64_t>(*type))
            result.push_back(std::get<std::uint64_t>(*database.field(row.record.chunk, "playlist_id")));
    }
    return result;
}
} // namespace
MusicBatchAdditionDraft prepare_music_batch_addition(const DatabaseContent& source,
    std::span<const NewMp3Track> inputs, const MusicAdditionOptions& options) {
    std::vector<NewMediaTrack> tracks;
    tracks.reserve(inputs.size());
    for (const auto& input : inputs) tracks.push_back(media_track(input));
    auto draft = detail::build_media_batch(source, tracks, options_for(options), false);
    std::vector<AddedMusicTrack> added;
    added.reserve(draft.tracks.size());
    for (const auto& track : draft.tracks)
        added.push_back({track.track_id, track.album_id, track.artist_id, track.track_persistent_id});
    auto categories = pending_categories(*draft.database);
    return {std::move(draft.database), std::move(added), draft.playlist_id, std::move(draft.smart_playlists),
        std::move(categories), std::move(draft.references)};
}
MusicAdditionDraft prepare_music_addition(const DatabaseContent& source, const NewMp3Track& track,
    const MusicAdditionOptions& options) {
    auto batch = prepare_music_batch_addition(source, {&track, 1}, options);
    const auto item = batch.tracks.front();
    return {std::move(batch.database), item.track_id, item.album_id, item.artist_id, item.track_persistent_id,
        batch.playlist_id, std::move(batch.smart_playlists), std::move(batch.category_playlists_to_finalize),
        std::move(batch.references)};
}
} // namespace deintunes::ipod
