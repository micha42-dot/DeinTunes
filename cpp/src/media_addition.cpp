// SPDX-License-Identifier: MIT
// Generalizes the retained MP3 authoring path to music, podcast and audiobook
// records. Format reference: retained iOpenPod mhit_writer/mhod_writer.
#include "deintunes/ipod/media_addition.hpp"
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/podcast_grouping.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "generated_authoring.hpp"
#include "binary.hpp"
#include "record_fields.hpp"
#include "text.hpp"
#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace deintunes::ipod {
namespace {
using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t max_text_bytes = 64U * 1024 * 1024;
constexpr std::uint32_t media_type_podcast = 0x04;

void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Media preparation cancelled");
}
std::uint64_t number(const DatabaseContent& db, const RecordIndex& record, std::string_view name) {
    const auto value = db.field(record, name);
    return value && std::holds_alternative<std::uint64_t>(*value) ? std::get<std::uint64_t>(*value) : 0;
}
std::string text(const MediaRecord& record, std::uint32_t type) {
    const MetadataObject* found = nullptr;
    for (const auto& object : record.metadata) if (object.type == type) {
        if (found || !object.text) throw std::invalid_argument("Ambiguous or opaque source identity text");
        found = &object;
    }
    return found ? *found->text : std::string{};
}
void require_utf8(std::string_view value) {
    if (value.size() > 65536 || value.find('\0') != std::string_view::npos ||
        detail::decode_text({reinterpret_cast<const std::uint8_t*>(value.data()), value.size()}, true) != value)
        throw std::invalid_argument("New media metadata requires bounded, NUL-free UTF-8");
}
Bytes strict_text(std::uint32_t type, std::string_view value) {
    require_utf8(value);
    auto bytes = write_mhod_text(type, value);
    if (!bytes.empty() && detail::decode_text(std::span<const std::uint8_t>(bytes).subspan(40, detail::read_le<std::uint32_t>(bytes, 28)), false) != value)
        throw std::invalid_argument("New media metadata exceeds the device text budget");
    return bytes;
}
Bytes strict_url(std::uint32_t type, std::string_view value) {
    require_utf8(value);
    return write_mhod_url(type, value);
}
void add_text(RecordDocument& record, std::uint32_t type, std::string_view value) {
    auto bytes = strict_text(type, value);
    if (!bytes.empty()) record.metadata.push_back(std::move(bytes));
}
void add_url(RecordDocument& record, std::uint32_t type, std::string_view value) {
    auto bytes = strict_url(type, value);
    if (!bytes.empty()) record.metadata.push_back(std::move(bytes));
}
RecordDocument fresh(std::span<const std::uint8_t> header) {
    RecordDocument row; row.header.assign(header.begin(), header.end()); return row;
}
RecordDocument document(const DatabaseContent& source, const RecordIndex& record) {
    return read_record(source.bytes({record.offset, record.total_length}));
}
bool is_decimal(char ch) { return ch >= '0' && ch <= '9'; }
std::string_view extension_for(std::string_view filetype) {
    if (filetype == "mp3") return ".mp3";
    if (filetype == "m4a") return ".m4a";
    if (filetype == "m4b") return ".m4b";
    throw std::invalid_argument("Media authoring supports MP3, M4A and M4B only");
}
// Python's device writer accepts :iPod_Control:Music:F00..F99:NAME.ext.
void validate_location(std::string_view value, std::string_view filetype) {
    constexpr std::string_view prefix = ":iPod_Control:Music:F";
    if (!value.starts_with(prefix) || value.size() < prefix.size() + 8 || !is_decimal(value[prefix.size()]) ||
        !is_decimal(value[prefix.size() + 1]) || value[prefix.size() + 2] != ':')
        throw std::invalid_argument("Expected a device-relative path in iPod_Control/Music/F00..F99");
    const auto file = value.substr(prefix.size() + 3);
    const auto extension = extension_for(filetype);
    if (file.size() <= extension.size() || file.size() > 36 ||
        fold_unicode_text(file.substr(file.size() - extension.size())) != fold_unicode_text(extension))
        throw std::invalid_argument("Device filename does not match the declared media format");
    const auto stem = file.substr(0, file.size() - extension.size());
    for (const char ch : stem)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || is_decimal(ch) || ch == '_' || ch == '-'))
            throw std::invalid_argument("Unsafe device media filename");
    const auto lower = fold_unicode_text(stem);
    if (lower == U"con" || lower == U"prn" || lower == U"aux" || lower == U"nul" ||
        (lower.size() == 4 && (lower.starts_with(U"com") || lower.starts_with(U"lpt")) && lower[3] >= U'1' && lower[3] <= U'9'))
        throw std::invalid_argument("Reserved device media filename");
}
void budget_text(std::size_t& used, std::string_view value) {
    if (value.size() > max_text_bytes - used) throw std::invalid_argument("Media batch text budget exceeded");
    used += value.size();
}
void validate_input(const NewMediaTrack& track, std::size_t& text_bytes) {
    const std::string* fields[]{&track.title, &track.device_location, &track.artist, &track.album, &track.album_artist,
        &track.genre, &track.composer, &track.comment, &track.grouping, &track.category, &track.description,
        &track.subtitle, &track.show_name, &track.episode_id, &track.network_name, &track.keywords, &track.sort_show,
        &track.show_locale, &track.podcast_enclosure_url, &track.podcast_rss_url, &track.filetype,
        &track.filetype_description};
    for (const auto* value : fields) budget_text(text_bytes, *value);
    validate_location(track.device_location, track.filetype);
    for (const auto* value : fields) (void)strict_text(1, *value);
    (void)strict_url(15, track.podcast_enclosure_url);
    (void)strict_url(16, track.podcast_rss_url);
    if (track.title.empty() || trim_unicode_whitespace(track.title) != track.title)
        throw std::invalid_argument("New media needs a nonempty normalized title");
    if (!track.size_bytes || !track.duration_ms || !track.bitrate_kbps || track.bitrate_kbps > 640 || track.year > 9999 ||
        (track.total_tracks && track.track_number > track.total_tracks) ||
        (track.total_discs && track.disc_number > track.total_discs))
        throw std::invalid_argument("Invalid media facts");
    constexpr std::uint32_t rates[]{8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000};
    if (std::find(std::begin(rates), std::end(rates), track.sample_rate_hz) == std::end(rates))
        throw std::invalid_argument("Unsupported media sample rate");
    if (track.bookmark_time_ms > track.duration_ms)
        throw std::invalid_argument("Bookmark position exceeds the media duration");
    // Podcast URLs move a record into the device podcast section, so they must
    // never appear on music or audiobook records.
    if (track.kind != MediaKind::podcast && (!track.podcast_enclosure_url.empty() || !track.podcast_rss_url.empty()))
        throw std::invalid_argument("Only podcast records may carry podcast URLs");
    if (track.kind == MediaKind::podcast && track.filetype != "mp3" && track.filetype != "m4a")
        throw std::invalid_argument("Podcast episodes must be MP3 or M4A");
    // Chapter markers are optional. When present they must already be a usable
    // timeline because the device writer authors them verbatim: bounded starts,
    // strictly increasing, trimmed nonempty titles and no NUL bytes.
    if (track.chapters.size() > 500)
        throw std::invalid_argument("New media allows at most 500 chapters");
    std::uint32_t previous_chapter = 0;
    bool first_chapter = true;
    for (const auto& chapter : track.chapters) {
        budget_text(text_bytes, chapter.title);
        require_utf8(chapter.title);
        if (chapter.start_ms > 0xfffffffeU || (!first_chapter && chapter.start_ms <= previous_chapter))
            throw std::invalid_argument("New media chapters need strictly increasing bounded starts");
        if (chapter.title.empty() || trim_unicode_whitespace(chapter.title) != chapter.title)
            throw std::invalid_argument("New media chapters need nonempty normalized titles");
        previous_chapter = chapter.start_ms;
        first_chapter = false;
    }
}
std::uint32_t filetype_code(std::string_view filetype) {
    if (filetype == "mp3") return 0x4D503320;  // "MP3 "
    if (filetype == "m4a") return 0x4D344120;  // "M4A "
    if (filetype == "m4b") return 0x4D344220;  // "M4B "
    throw std::invalid_argument("Unsupported media file type");
}
std::uint32_t audio_format_flag(std::string_view filetype) {
    return filetype == "m4b" ? 0x0001 : 0xFFFF;
}
// The retained writer encodes "has a sort override" per sort category in a
// small bit field. This profile authors MHOD 31 only.
void set_sort_indicators(RecordDocument& track, const NewMediaTrack& input) {
    std::array<std::uint8_t, 8> indicators{0x80, 0x80, 0x80, 0x80, 0x80, 0x80, 0x00, 0x00};
    if (!input.sort_show.empty()) indicators[5] = 0x81;
    set_record_bytes(track, "sort_mhod_indicators", indicators);
}
void set_playback_flags(RecordDocument& track, MediaKind kind) {
    set_record_unsigned(track, "media_type", static_cast<std::uint32_t>(kind));
    const bool spoken = kind != MediaKind::music;
    set_record_unsigned(track, "skip_when_shuffling", spoken ? 1 : 0);
    set_record_unsigned(track, "remember_position", spoken ? 1 : 0);
    set_record_unsigned(track, "use_podcast_now_playing_flag", kind == MediaKind::podcast ? 1 : 0);
}
void add_kind_metadata(RecordDocument& track, const NewMediaTrack& input) {
    add_text(track, 6, input.filetype_description);
    add_text(track, 9, input.category);
    add_text(track, 14, input.description);
    add_text(track, 18, input.subtitle);
    add_text(track, 19, input.show_name);
    add_text(track, 20, input.episode_id);
    add_text(track, 21, input.network_name);
    add_text(track, 24, input.keywords);
    add_text(track, 31, input.sort_show);
    add_text(track, 25, input.show_locale);
    add_text(track, 13, input.grouping);
    add_url(track, 15, input.podcast_enclosure_url);
    add_url(track, 16, input.podcast_rss_url);
    // MHOD 17 stays the last metadata object, matching the retained writer's
    // field order. Empty chapters produce no MHOD at all.
    if (!input.chapters.empty()) {
        std::vector<Chapter> chapters;
        chapters.reserve(input.chapters.size());
        for (const auto& chapter : input.chapters) chapters.push_back({chapter.start_ms, chapter.title});
        auto bytes = write_chapter_data(std::span<const Chapter>(chapters));
        if (bytes.empty()) throw std::invalid_argument("New media chapters could not be authored");
        track.metadata.push_back(std::move(bytes));
    }
}
struct PodcastRebuild {
    DatabaseContent database;
    std::vector<std::uint64_t> playlists;
    std::uint32_t added_groups = 0, removed_groups = 0;
};
PodcastRebuild rebuild_podcast_playlists(DatabaseContent database, std::stop_token stop);
struct CategoryEdit {
    std::size_t offset;
    Bytes bytes;
    std::uint64_t playlist_id;
};
std::vector<CategoryEdit> category_edits(const DatabaseContent& database, std::span<const AddedMediaTrack> added,
    const std::map<std::uint32_t, MediaKind>& types, std::stop_token stop);

MediaBatchAdditionDraft build_media_batch_impl(const DatabaseContent& source, std::span<const NewMediaTrack> inputs,
    const MediaAdditionOptions& options, bool finalize_categories) {
    check(options.stop);
    if (inputs.empty() || inputs.size() > 10000 || source.tracks.size() > 100000 ||
        inputs.size() > 100000 - source.tracks.size())
        throw std::invalid_argument("Media batch needs 1..10000 inputs and at most 100000 resulting tracks");
    std::size_t text_bytes = 0;
    if (options.now_unix <= 0) throw std::invalid_argument("New media needs an explicit positive timestamp");
    if (options.new_playlist_title) {
        budget_text(text_bytes, *options.new_playlist_title);
        (void)strict_text(1, *options.new_playlist_title);
        if (options.new_playlist_title->empty() || trim_unicode_whitespace(*options.new_playlist_title) != *options.new_playlist_title)
            throw std::invalid_argument("New playlist needs a nonempty normalized title");
    }
    for (const auto& input : inputs) { check(options.stop); validate_input(input, text_bytes); }
    // The retained writer derives the MHIT profile purely from the database
    // version: <= 0x12 uses 156 bytes (not ported), <= 0x19 uses 328,
    // <= 0x2d uses 504 and everything above uses 624. Measured against the
    // reference for 0x13/0x15/0x19, 0x1a/0x28/0x2d and 0x2e/0x4f/0x55/0x61/
    // 0x73/0x7f/0x80: every version inside a class renders identical bytes.
    std::span<const std::uint8_t> track_header;
    if (source.index.version <= 0x12) {
        throw std::invalid_argument("Media authoring does not support this database version yet");
    } else if (source.index.version <= 0x19) {
        track_header = detail::fresh_mp3_19;
    } else if (source.index.version <= 0x2d) {
        track_header = detail::fresh_mp3_2d;
    } else {
        track_header = detail::fresh_mp3_4f;
    }
    if (source.index.header_length < 44) throw std::invalid_argument("Missing database secondary identity");
    const auto database_id = detail::read_le<std::uint64_t>(source.bytes(), 36);
    if (!database_id) throw std::invalid_argument("Missing database secondary identity");
    const auto timestamp = options.device_time.unix_to_mac(options.now_unix);
    std::set<std::u32string> locations;
    for (const auto& row : source.tracks) { check(options.stop); locations.insert(fold_unicode_text(text(row, 2))); }
    using AlbumKey = std::pair<std::string, std::string>;
    std::map<AlbumKey, std::uint32_t> albums;
    std::map<std::string, std::uint32_t> artists;
    for (const auto& input : inputs) {
        check(options.stop);
        if (!locations.insert(fold_unicode_text(input.device_location)).second)
            throw std::invalid_argument("Device media path is already referenced or duplicated in the batch");
        albums.emplace(AlbumKey{input.album, input.album_artist.empty() ? input.artist : input.album_artist}, 0);
        if (!input.artist.empty()) artists.emplace(input.artist, 0);
    }
    std::map<std::uint32_t, const DatasetIndex*> datasets;
    for (const auto& row : source.index.datasets) if (row.list_magic) datasets.emplace(row.type, &row);
    for (const auto type : {1U, 2U, 4U})
        if (!datasets.contains(type))
            throw std::invalid_argument("Media authoring needs existing track, playlist and album containers");
    // Older devices (an iPod mini among them) carry no artist list. The retained
    // writer creates an empty one instead of refusing, so the authoring path
    // does the same: the container comes from the retained writer byte for byte.
    std::vector<DatabaseListAddition> additions;
    if (!datasets.contains(8U)) {
        DatabaseListAddition addition;
        addition.dataset_type = 8;
        addition.empty_dataset.assign(detail::fresh_mhsd_type8.begin(), detail::fresh_mhsd_type8.end());
        additions.push_back(std::move(addition));
    }
    for (const auto& row : source.albums) {
        check(options.stop);
        const auto name = text(row, 200);
        const auto first = albums.lower_bound({name, {}});
        if (first == albums.end() || first->first.first != name) continue;
        const auto found = albums.find({name, text(row, 201)});
        if (found != albums.end() && text(row, 203).empty() && text(row, 204).empty() &&
            !number(source, row.chunk, "album_compilation_flag") && !number(source, row.chunk, "season_number")) {
            if (found->second) throw std::invalid_argument("Ambiguous existing plain album identity");
            found->second = static_cast<std::uint32_t>(number(source, row.chunk, "album_id"));
        }
    }
    if (!artists.empty()) for (const auto& row : source.artists) {
        check(options.stop);
        const auto found = artists.find(text(row, 300));
        if (found != artists.end()) {
            if (found->second) throw std::invalid_argument("Ambiguous existing artist identity");
            found->second = static_cast<std::uint32_t>(number(source, row.chunk, "artist_id"));
        }
    }
    DeviceIdentityAllocator identities(source, options.identity_source, options.stop);
    std::map<std::uint32_t, std::vector<Bytes>> appended;
    std::vector<AddedMediaTrack> added;
    added.reserve(inputs.size());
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
        const auto track_id = identities.next_record_id();
        const auto persistent = identities.next_persistent_id();
        auto track = fresh(track_header);
        for (const auto& [name, value] : std::initializer_list<std::pair<std::string_view, std::uint64_t>>{
            {"track_id", track_id}, {"db_track_id", persistent}, {"db_track_id_2", persistent}, {"db_id_2_ref", database_id},
            {"album_id", album_id}, {"size", input.size_bytes}, {"size_2", input.size_bytes}, {"length", input.duration_ms},
            {"bitrate", input.bitrate_kbps}, {"sample_rate_1", static_cast<std::uint64_t>(input.sample_rate_hz) << 16},
            {"year", input.year}, {"track_number", input.track_number}, {"total_tracks", input.total_tracks},
            {"disc_number", input.disc_number}, {"total_discs", input.total_discs}, {"date_added", timestamp},
            {"last_modified", timestamp}, {"vbr_flag", input.vbr}, {"compilation_flag", input.compilation},
            {"bookmark_time", input.bookmark_time_ms}, {"filetype", filetype_code(input.filetype)},
            {"mp3_flag", input.filetype == "mp3"}, {"audio_format_flag", audio_format_flag(input.filetype)}}) {
            set_record_unsigned(track, name, value);
        }
        set_record_float(track, "sample_rate_2", static_cast<float>(input.sample_rate_hz));
        set_playback_flags(track, input.kind);
        set_sort_indicators(track, input);
        if (track.header.size() >= 484) set_record_unsigned(track, "artist_id_ref", artist_id);
        if (input.artwork_id) {
            // artwork_count/artwork_size/has_artwork fit every template; the
            // 32-bit image link only exists in the extended 0x2d/0x4f header.
            if (track.header.size() < 360)
                throw std::invalid_argument(
                    "This database version cannot link artwork; refusing to write a track without its cover");
            set_record_unsigned(track, "artwork_count", 1);
            set_record_unsigned(track, "artwork_size", input.artwork_size);
            set_record_unsigned(track, "has_artwork", 1);
            set_record_unsigned(track, "artwork_id_ref", input.artwork_id);
        }
        add_text(track, 1, input.title);
        add_text(track, 2, input.device_location);
        add_text(track, 4, input.artist);
        add_text(track, 3, input.album);
        add_text(track, 5, input.genre);
        add_text(track, 22, input.album_artist);
        add_text(track, 12, input.composer);
        add_text(track, 8, input.comment);
        add_kind_metadata(track, input);
        LibraryIndexTrack new_index;
        new_index.title = input.title; new_index.artist = input.artist; new_index.album = input.album;
        new_index.genre = input.genre; new_index.album_artist = input.album_artist; new_index.composer = input.composer;
        new_index.track_number = input.track_number; new_index.disc_number = input.disc_number;
        new_index.show_name = input.show_name; new_index.sort_show = input.sort_show;
        library_tracks.push_back(std::move(new_index));
        appended[1].push_back(write_record(track));
        if (new_album) {
            auto album = fresh(detail::fresh_album);
            set_record_unsigned(album, "album_id", album_id);
            set_record_unsigned(album, "sql_id", identities.next_persistent_id());
            set_record_unsigned(album, "album_track_db_id", persistent);
            add_text(album, 200, input.album); add_text(album, 201, album_artist);
            appended[4].push_back(write_record(album));
        }
        if (new_artist) {
            auto artist = fresh(detail::fresh_artist);
            set_record_unsigned(artist, "artist_id", artist_id);
            set_record_unsigned(artist, "sql_id", identities.next_persistent_id());
            add_text(artist, 300, input.artist);
            if (additions.empty()) appended[8].push_back(write_record(artist));
            else additions.front().records.push_back(write_record(artist));
        }
        added.push_back({track_id, album_id, artist_id, persistent, input.kind});
    }
    std::map<std::size_t, Bytes> replacements;
    std::set<std::uint64_t> track_ids;
    for (const auto& row : source.tracks) { check(options.stop); track_ids.insert(number(source, row.chunk, "track_id")); }
    for (const auto& row : source.playlists) {
        check(options.stop);
        if ((row.dataset_type != 2 && row.dataset_type != 3) || !number(source, row.record.chunk, "master_flag")) continue;
        auto master = document(source, row.record.chunk);
        auto missing = track_ids;
        for (const auto& entry : row.entries) {
            check(options.stop);
            if (number(source, entry.record.chunk, "podcast_group_flag") || !missing.erase(number(source, entry.record.chunk, "track_id")))
                throw std::invalid_argument("Unsupported auxiliary master membership");
        }
        if (!missing.empty()) throw std::invalid_argument("Unsupported auxiliary master subset");
        for (const auto& item : added) {
            check(options.stop);
            PlaylistEntryValues entry;
            entry.track_id = item.track_id; entry.track_persistent_id = item.track_persistent_id;
            entry.position = static_cast<std::uint32_t>(master.entries.size());
            master.entries.push_back(read_record(write_playlist_entry(entry)));
        }
        replacements.emplace(row.record.chunk.offset,
            write_record(rebuild_master_library_indices(master, library_tracks, options.library_indices, options.stop, source.tracks.size())));
    }
    std::optional<std::uint64_t> playlist_id;
    if (options.new_playlist_title) {
        playlist_id = identities.next_persistent_id();
        auto playlist = fresh(detail::fresh_playlist);
        set_record_unsigned(playlist, "playlist_id", *playlist_id);
        set_record_unsigned(playlist, "playlist_id_2", *playlist_id);
        set_record_unsigned(playlist, "db_id_2", database_id);
        set_record_unsigned(playlist, "timestamp", timestamp);
        set_record_unsigned(playlist, "timestamp_2", timestamp);
        add_text(playlist, 1, *options.new_playlist_title);
        playlist.metadata.emplace_back(detail::fresh_playlist_preferences.begin(), detail::fresh_playlist_preferences.end());
        for (const auto& item : added) {
            check(options.stop);
            PlaylistEntryValues entry;
            entry.track_id = item.track_id; entry.track_persistent_id = item.track_persistent_id;
            entry.position = static_cast<std::uint32_t>(playlist.entries.size());
            playlist.entries.push_back(read_record(write_playlist_entry(entry)));
        }
        appended[2].push_back(write_record(playlist));
    }
    std::vector<DatabaseListEdit> edits;
    for (const auto type : {1U, 2U, 3U, 4U, 8U}) {
        if (!datasets.contains(type)) continue;
        const auto& dataset = *datasets.at(type);
        DatabaseListEdit edit{dataset.chunk.offset, {}};
        bool changed = appended.contains(type);
        for (const auto& record : dataset.records) {
            check(options.stop);
            const auto found = replacements.find(record.offset);
            if (found == replacements.end()) edit.records.push_back(ExistingDatabaseRecord{record.offset});
            else { edit.records.push_back(std::move(found->second)); changed = true; }
        }
        if (appended.contains(type)) for (auto& bytes : appended.at(type)) edit.records.push_back(std::move(bytes));
        if (changed) edits.push_back(std::move(edit));
    }
    auto composed = rebuild_database_lists(source.bytes(), edits, additions, {}, options.stop);
    auto prepared = read_database(std::move(composed.draft.bytes), options.stop);
    auto podcast = rebuild_podcast_playlists(std::move(prepared), options.stop);
    std::map<std::uint32_t, MediaKind> category_types;
    if (finalize_categories) {
        for (const auto type : options.music_categories) category_types.emplace(type, MediaKind::music);
        for (const auto type : options.audiobook_categories) category_types.emplace(type, MediaKind::audiobook);
    }
    auto categories = category_edits(podcast.database, added, category_types, options.stop);
    auto current = std::move(podcast.database);
    std::vector<std::uint64_t> finalized;
    if (!categories.empty()) {
        std::vector<RecordReplacement> category_records;
        category_records.reserve(categories.size());
        for (auto& edit : categories) {
            finalized.push_back(edit.playlist_id);
            category_records.push_back({edit.offset, std::move(edit.bytes)});
        }
        auto rewritten = rewrite_database_records(current.bytes(), category_records);
        current = read_database(std::move(rewritten.bytes), options.stop);
    }
    SmartPlaylistRefreshOptions refresh(options.now_unix);
    refresh.device_time = options.device_time;
    refresh.stop = options.stop;
    auto smart = refresh_all_primary_smart_playlists(current, refresh);
    auto result = std::make_shared<const DatabaseContent>(read_database(std::move(smart.database.bytes), options.stop));
    auto references = inspect_database_references(*result, {}, options.stop);
    if (!references.references_consistent()) throw std::logic_error("Media authoring produced inconsistent references");
    check(options.stop);
    return {std::move(result), std::move(added), playlist_id, std::move(smart.playlists), std::move(finalized),
        std::move(podcast.playlists), podcast.added_groups, podcast.removed_groups, std::move(references)};
}
PodcastRebuild rebuild_podcast_playlists(DatabaseContent database, std::stop_token stop) {
    std::vector<std::uint64_t> ids;
    for (const auto& row : database.playlists) {
        check(stop);
        if (row.dataset_type != 2 || number(database, row.record.chunk, "master_flag") ||
            (number(database, row.record.chunk, "playlist_kind_flags") & 0x100) ||
            number(database, row.record.chunk, "mhsd5_type") ||
            !(number(database, row.record.chunk, "playlist_kind_flags") & 1)) continue;
        ids.push_back(number(database, row.record.chunk, "playlist_id"));
    }
    PodcastRebuild result{std::move(database), std::move(ids), 0, 0};
    if (result.playlists.empty()) return result;
    // The grouped device-3 list always shows every current podcast episode.
    std::vector<std::uint64_t> selection;
    for (const auto& row : result.database.tracks) {
        check(stop);
        if (number(result.database, row.chunk, "media_type") & media_type_podcast)
            selection.push_back(number(result.database, row.chunk, "track_id"));
    }
    for (const auto id : result.playlists) {
        check(stop);
        auto draft = rebuild_podcast_playlist(result.database, id, selection, stop);
        result.added_groups += static_cast<std::uint32_t>(draft.added_group_ids.size());
        result.removed_groups += static_cast<std::uint32_t>(draft.removed_group_ids.size());
        result.database = read_database(std::move(draft.database.bytes), stop);
    }
    return result;
}
std::vector<CategoryEdit> category_edits(const DatabaseContent& database, std::span<const AddedMediaTrack> added,
    const std::map<std::uint32_t, MediaKind>& types, std::stop_token stop) {
    std::vector<CategoryEdit> edits;
    if (types.empty() || added.empty()) return edits;
    for (const auto& row : database.playlists) {
        check(stop);
        if (row.dataset_type != 5) continue;
        const auto type = static_cast<std::uint32_t>(number(database, row.record.chunk, "mhsd5_type"));
        const auto wanted = types.find(type);
        if (wanted == types.end()) continue;
        auto document = read_record(database.bytes({row.record.chunk.offset, row.record.chunk.total_length}));
        std::set<std::uint64_t> present;
        std::uint64_t position = 0;
        for (const auto& entry : document.entries) {
            check(stop);
            // Built-in categories are flat; grouped entries belong to dataset 3.
            if (detail::record_unsigned(entry.header, "podcast_group_flag") ||
                detail::record_unsigned(entry.header, "group_id_ref"))
                throw std::invalid_argument("Device category contains grouped entries");
            const auto id = detail::record_unsigned(entry.header, "track_id");
            if (!id || !present.insert(id).second)
                throw std::invalid_argument("Stale or repeated device category membership");
            ++position;
        }
        bool changed = false;
        for (const auto& track : added) {
            check(stop);
            if (track.kind != wanted->second || !present.insert(track.track_id).second) continue;
            PlaylistEntryValues entry;
            entry.track_id = track.track_id;
            entry.track_persistent_id = track.track_persistent_id;
            entry.position = static_cast<std::uint32_t>(position++);
            document.entries.push_back(read_record(write_playlist_entry(entry)));
            changed = true;
        }
        if (changed) edits.push_back({row.record.chunk.offset, write_record(document),
            number(database, row.record.chunk, "playlist_id")});
    }
    return edits;
}
} // namespace

namespace detail {
// Shared with the retained MP3 entry point, which must not finalize the
// dataset-5 categories and therefore skips that authoring step.
MediaBatchAdditionDraft build_media_batch(const DatabaseContent& source, std::span<const NewMediaTrack> inputs,
    const MediaAdditionOptions& options, bool finalize_categories) {
    return build_media_batch_impl(source, inputs, options, finalize_categories);
}
} // namespace detail

MediaBatchAdditionDraft prepare_media_batch_addition(const DatabaseContent& source,
    std::span<const NewMediaTrack> tracks, const MediaAdditionOptions& options) {
    return build_media_batch_impl(source, tracks, options, true);
}
} // namespace deintunes::ipod
