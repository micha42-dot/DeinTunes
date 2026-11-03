// SPDX-License-Identifier: MIT
#include "deintunes/ipod/music_addition.hpp"
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "generated_authoring.hpp"
#include "binary.hpp"
#include "text.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace deintunes::ipod {
namespace {
using Bytes = std::vector<std::uint8_t>;
void check(std::stop_token stop) { if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Music preparation cancelled"); }
std::uint64_t number(const DatabaseContent& db, const RecordIndex& record, std::string_view name) {
    const auto value = db.field(record, name); return value ? std::get<std::uint64_t>(*value) : 0;
}
std::string text(const MediaRecord& record, std::uint32_t type) {
    const MetadataObject* found = nullptr;
    for (const auto& object : record.metadata) if (object.type == type) {
        if (found || !object.text) throw std::invalid_argument("Ambiguous or opaque source identity text");
        found = &object;
    }
    return found ? *found->text : std::string{};
}
Bytes strict_text(std::uint32_t type, std::string_view value) {
    if (value.size() > 65536 || value.find('\0') != std::string_view::npos ||
        detail::decode_text({reinterpret_cast<const std::uint8_t*>(value.data()), value.size()}, true) != value)
        throw std::invalid_argument("New music metadata requires bounded, NUL-free UTF-8");
    auto bytes = write_mhod_text(type, value);
    if (!bytes.empty() && detail::decode_text(std::span<const std::uint8_t>(bytes).subspan(40, detail::read_le<std::uint32_t>(bytes, 28)), false) != value)
        throw std::invalid_argument("New music metadata exceeds the device text budget");
    return bytes;
}
void add_text(RecordDocument& record, std::uint32_t type, std::string_view value) { auto bytes = strict_text(type, value); if (!bytes.empty()) record.metadata.push_back(std::move(bytes)); }
RecordDocument fresh(std::span<const std::uint8_t> header) { RecordDocument row; row.header.assign(header.begin(), header.end()); return row; }
RecordDocument document(const DatabaseContent& source, const RecordIndex& record) { return read_record(source.bytes({record.offset, record.total_length})); }
void validate_location(std::string_view value) {
    constexpr std::string_view prefix = ":iPod_Control:Music:F";
    const auto digit = [](char ch) { return ch >= '0' && ch <= '9'; };
    if (!value.starts_with(prefix) || value.size() < prefix.size() + 8 || !digit(value[prefix.size()]) || !digit(value[prefix.size() + 1]) || value[prefix.size() + 2] != ':')
        throw std::invalid_argument("Expected a device-relative MP3 path in iPod_Control/Music/F00..F99");
    const auto file = value.substr(prefix.size() + 3);
    if (file.size() < 5 || file.size() > 36 || fold_unicode_text(file.substr(file.size() - 4)) != U".mp3") throw std::invalid_argument("Invalid MP3 device filename");
    const auto stem = file.substr(0, file.size() - 4);
    for (const char ch : stem) if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || digit(ch) || ch == '_' || ch == '-')) throw std::invalid_argument("Unsafe MP3 device filename");
    const auto lower = fold_unicode_text(stem);
    if (lower == U"con" || lower == U"prn" || lower == U"aux" || lower == U"nul" ||
        (lower.size() == 4 && (lower.starts_with(U"com") || lower.starts_with(U"lpt")) && lower[3] >= U'1' && lower[3] <= U'9')) throw std::invalid_argument("Reserved MP3 device filename");
}
void validate_input(const NewMp3Track& track) {
    validate_location(track.device_location);
    // Bound/validate before Unicode trimming or identity matching allocates.
    const std::string* fields[]{&track.title, &track.device_location, &track.artist, &track.album, &track.album_artist, &track.genre};
    for (const auto* value : fields) (void)strict_text(1, *value);
    if (track.title.empty() || trim_unicode_whitespace(track.title) != track.title) throw std::invalid_argument("New music needs a nonempty normalized title");
    if (!track.size_bytes || !track.duration_ms || !track.bitrate_kbps || track.bitrate_kbps > 640 || track.year > 9999 ||
        (track.total_tracks && track.track_number > track.total_tracks) || (track.total_discs && track.disc_number > track.total_discs)) throw std::invalid_argument("Invalid MP3 media facts");
    constexpr std::uint32_t rates[]{8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000};
    if (std::find(std::begin(rates), std::end(rates), track.sample_rate_hz) == std::end(rates)) throw std::invalid_argument("Unsupported MP3 sample rate");
}
}
MusicBatchAdditionDraft prepare_music_batch_addition(const DatabaseContent& source, std::span<const NewMp3Track> inputs, const MusicAdditionOptions& options) {
    check(options.stop);
    if (inputs.empty() || inputs.size() > 10000 || source.tracks.size() > 100000 || inputs.size() > 100000 - source.tracks.size())
        throw std::invalid_argument("Music batch needs 1..10000 inputs and at most 100000 resulting tracks");
    std::size_t text_bytes = 0;
    const auto budget = [&](std::string_view value) {
        constexpr std::size_t maximum = 64U * 1024 * 1024;
        if (value.size() > maximum - text_bytes) throw std::invalid_argument("Music batch text budget exceeded");
        text_bytes += value.size();
    };
    if (options.now_unix <= 0) throw std::invalid_argument("New music needs an explicit positive timestamp");
    if (options.new_playlist_title) {
        budget(*options.new_playlist_title); (void)strict_text(1, *options.new_playlist_title);
        if (options.new_playlist_title->empty() || trim_unicode_whitespace(*options.new_playlist_title) != *options.new_playlist_title) throw std::invalid_argument("New playlist needs a nonempty normalized title");
    }
    for (const auto& input : inputs) {
        check(options.stop);
        const std::string* fields[]{&input.title, &input.device_location, &input.artist, &input.album, &input.album_artist, &input.genre};
        for (const auto* value : fields) budget(*value);
        validate_input(input);
    }
    std::span<const std::uint8_t> track_header;
    switch (source.index.version) {
    case 0x19: track_header = detail::fresh_mp3_19; break;
    case 0x2d: track_header = detail::fresh_mp3_2d; break;
    case 0x4f: track_header = detail::fresh_mp3_4f; break;
    default: throw std::invalid_argument("Music authoring does not support this database version yet");
    }
    if (source.index.header_length < 44) throw std::invalid_argument("Missing database secondary identity");
    const auto database_id = detail::read_le<std::uint64_t>(source.bytes(), 36);
    if (!database_id) throw std::invalid_argument("Missing database secondary identity");
    const auto timestamp = options.device_time.unix_to_mac(options.now_unix);
    std::set<std::u32string> locations;
    for (const auto& row : source.tracks) {
        check(options.stop); locations.insert(fold_unicode_text(text(row, 2)));
    }
    using AlbumKey = std::pair<std::string, std::string>;
    std::map<AlbumKey, std::uint32_t> albums;
    std::map<std::string, std::uint32_t> artists;
    for (const auto& input : inputs) {
        check(options.stop);
        if (!locations.insert(fold_unicode_text(input.device_location)).second) throw std::invalid_argument("Device media path is already referenced or duplicated in the batch");
        albums.emplace(AlbumKey{input.album, input.album_artist.empty() ? input.artist : input.album_artist}, 0);
        if (!input.artist.empty()) artists.emplace(input.artist, 0);
    }
    std::map<std::uint32_t, const DatasetIndex*> datasets;
    for (const auto& row : source.index.datasets) if (row.list_magic) datasets.emplace(row.type, &row);
    for (const auto type : {1U, 2U, 4U, 8U}) if (!datasets.contains(type)) throw std::invalid_argument("Music authoring needs existing track, playlist, album and artist containers");
    for (const auto& row : source.albums) {
        check(options.stop);
        const auto name = text(row, 200);
        const auto first = albums.lower_bound({name, {}});
        if (first == albums.end() || first->first.first != name) continue;
        const auto found = albums.find({name, text(row, 201)});
        if (found != albums.end() && text(row, 203).empty() && text(row, 204).empty() && !number(source, row.chunk, "album_compilation_flag") && !number(source, row.chunk, "season_number")) {
            if (found->second) throw std::invalid_argument("Ambiguous existing plain album identity");
            found->second = static_cast<std::uint32_t>(number(source, row.chunk, "album_id"));
        }
    }
    if (!artists.empty()) for (const auto& row : source.artists) {
        check(options.stop); const auto found = artists.find(text(row, 300));
        if (found != artists.end()) {
            if (found->second) throw std::invalid_argument("Ambiguous existing artist identity");
            found->second = static_cast<std::uint32_t>(number(source, row.chunk, "artist_id"));
        }
    }
    DeviceIdentityAllocator identities(source, options.identity_source, options.stop);
    std::map<std::uint32_t, std::vector<Bytes>> appended;
    std::vector<AddedMusicTrack> added; added.reserve(inputs.size());
    auto library_tracks = library_tracks_from_database(source, options.stop);
    library_tracks.reserve(library_tracks.size() + inputs.size());
    for (const auto& input : inputs) {
        check(options.stop);
        const auto album_artist = input.album_artist.empty() ? input.artist : input.album_artist;
        auto& album_id = albums.at({input.album, album_artist});
        std::uint32_t empty_artist = 0;
        auto& artist_id = input.artist.empty() ? empty_artist : artists.at(input.artist);
        const bool new_album = !album_id, new_artist = !artist_id && !input.artist.empty();
        if (new_album) album_id = identities.next_record_id();
        if (new_artist) artist_id = identities.next_record_id();
        const auto track_id = identities.next_record_id(); const auto persistent = identities.next_persistent_id();
        auto track = fresh(track_header);
        for (const auto& [name, value] : std::initializer_list<std::pair<std::string_view, std::uint64_t>>{
            {"track_id", track_id}, {"db_track_id", persistent}, {"db_track_id_2", persistent}, {"db_id_2_ref", database_id},
            {"album_id", album_id}, {"size", input.size_bytes}, {"size_2", input.size_bytes}, {"length", input.duration_ms},
            {"bitrate", input.bitrate_kbps}, {"sample_rate_1", static_cast<std::uint64_t>(input.sample_rate_hz) << 16},
            {"year", input.year}, {"track_number", input.track_number}, {"total_tracks", input.total_tracks},
            {"disc_number", input.disc_number}, {"total_discs", input.total_discs}, {"date_added", timestamp}, {"last_modified", timestamp}, {"vbr_flag", input.vbr}}) set_record_unsigned(track, name, value);
        set_record_float(track, "sample_rate_2", static_cast<float>(input.sample_rate_hz));
        if (track.header.size() >= 484) set_record_unsigned(track, "artist_id_ref", artist_id);
        add_text(track, 1, input.title); add_text(track, 2, input.device_location); add_text(track, 4, input.artist); add_text(track, 3, input.album); add_text(track, 5, input.genre); add_text(track, 22, input.album_artist);
        LibraryIndexTrack new_index; new_index.title = input.title; new_index.artist = input.artist; new_index.album = input.album;
        new_index.genre = input.genre; new_index.album_artist = input.album_artist; new_index.track_number = input.track_number; new_index.disc_number = input.disc_number; library_tracks.push_back(std::move(new_index));
        appended[1].push_back(write_record(track));
        if (new_album) {
            auto album = fresh(detail::fresh_album); set_record_unsigned(album, "album_id", album_id); set_record_unsigned(album, "sql_id", identities.next_persistent_id()); set_record_unsigned(album, "album_track_db_id", persistent);
            add_text(album, 200, input.album); add_text(album, 201, album_artist); appended[4].push_back(write_record(album));
        }
        if (new_artist) {
            auto artist = fresh(detail::fresh_artist); set_record_unsigned(artist, "artist_id", artist_id); set_record_unsigned(artist, "sql_id", identities.next_persistent_id()); add_text(artist, 300, input.artist); appended[8].push_back(write_record(artist));
        }
        added.push_back({track_id, album_id, artist_id, persistent});
    }
    std::map<std::size_t, Bytes> replacements;
    std::set<std::uint64_t> track_ids;
    for (const auto& row : source.tracks) { check(options.stop); track_ids.insert(number(source, row.chunk, "track_id")); }
    for (const auto& row : source.playlists) {
        check(options.stop);
        if ((row.dataset_type != 2 && row.dataset_type != 3) || !number(source, row.record.chunk, "master_flag")) continue;
        auto master = document(source, row.record.chunk); auto missing = track_ids;
        for (const auto& entry : row.entries) {
            check(options.stop);
            if (number(source, entry.record.chunk, "podcast_group_flag") || !missing.erase(number(source, entry.record.chunk, "track_id"))) throw std::invalid_argument("Unsupported auxiliary master membership");
        }
        if (!missing.empty()) throw std::invalid_argument("Unsupported auxiliary master subset");
        for (const auto& item : added) {
            check(options.stop);
            PlaylistEntryValues entry; entry.track_id = item.track_id; entry.track_persistent_id = item.track_persistent_id; entry.position = static_cast<std::uint32_t>(master.entries.size());
            master.entries.push_back(read_record(write_playlist_entry(entry)));
        }
        replacements.emplace(row.record.chunk.offset, write_record(rebuild_master_library_indices(master, library_tracks, options.library_indices, options.stop, source.tracks.size())));
    }
    std::optional<std::uint64_t> playlist_id;
    if (options.new_playlist_title) {
        playlist_id = identities.next_persistent_id(); auto playlist = fresh(detail::fresh_playlist);
        set_record_unsigned(playlist, "playlist_id", *playlist_id); set_record_unsigned(playlist, "playlist_id_2", *playlist_id); set_record_unsigned(playlist, "db_id_2", database_id);
        set_record_unsigned(playlist, "timestamp", timestamp); set_record_unsigned(playlist, "timestamp_2", timestamp);
        add_text(playlist, 1, *options.new_playlist_title); playlist.metadata.emplace_back(detail::fresh_playlist_preferences.begin(), detail::fresh_playlist_preferences.end());
        for (const auto& item : added) {
            check(options.stop);
            PlaylistEntryValues entry; entry.track_id = item.track_id; entry.track_persistent_id = item.track_persistent_id; entry.position = static_cast<std::uint32_t>(playlist.entries.size());
            playlist.entries.push_back(read_record(write_playlist_entry(entry)));
        }
        appended[2].push_back(write_record(playlist));
    }
    std::vector<DatabaseListEdit> edits;
    for (const auto type : {1U, 2U, 3U, 4U, 8U}) {
        if (!datasets.contains(type)) continue;
        const auto& dataset = *datasets.at(type); DatabaseListEdit edit{dataset.chunk.offset, {}}; bool changed = appended.contains(type);
        for (const auto& record : dataset.records) {
            check(options.stop); const auto found = replacements.find(record.offset);
            if (found == replacements.end()) edit.records.push_back(ExistingDatabaseRecord{record.offset});
            else { edit.records.push_back(std::move(found->second)); changed = true; }
        }
        if (appended.contains(type)) for (auto& bytes : appended.at(type)) edit.records.push_back(std::move(bytes));
        if (changed) edits.push_back(std::move(edit));
    }
    auto composed = rebuild_database_lists(source.bytes(), edits, {}, options.stop);
    auto prepared = read_database(std::move(composed.draft.bytes), options.stop);
    SmartPlaylistRefreshOptions refresh(options.now_unix); refresh.device_time = options.device_time; refresh.stop = options.stop;
    auto smart = refresh_all_primary_smart_playlists(prepared, refresh);
    auto result = std::make_shared<const DatabaseContent>(read_database(std::move(smart.database.bytes), options.stop));
    auto references = inspect_database_references(*result, {}, options.stop);
    if (!references.references_consistent()) throw std::logic_error("Music authoring produced inconsistent references");
    std::vector<std::uint64_t> categories;
    for (const auto& row : result->playlists) if (row.dataset_type == 5 && number(*result, row.record.chunk, "mhsd5_type")) categories.push_back(number(*result, row.record.chunk, "playlist_id"));
    check(options.stop); return {std::move(result), std::move(added), playlist_id, std::move(smart.playlists), std::move(categories), std::move(references)};
}
MusicAdditionDraft prepare_music_addition(const DatabaseContent& source, const NewMp3Track& input, const MusicAdditionOptions& options) {
    auto batch = prepare_music_batch_addition(source, {&input, 1}, options);
    const auto item = batch.tracks.front();
    return {std::move(batch.database), item.track_id, item.album_id, item.artist_id, item.track_persistent_id, batch.playlist_id,
        std::move(batch.smart_playlists), std::move(batch.category_playlists_to_finalize), std::move(batch.references)};
}
}
