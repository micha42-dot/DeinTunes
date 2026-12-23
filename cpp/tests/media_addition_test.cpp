// SPDX-License-Identifier: MIT
#include "deintunes/ipod/media_addition.hpp"
#include "deintunes/ipod/library_index.hpp"
#include "deintunes/ipod/media_removal.hpp"
#include "deintunes/ipod/music_addition.hpp"
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <iostream>
#include <set>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) {
    try { operation(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size); std::copy_n(magic, 4, bytes.begin()); put(bytes, 4, size); return bytes;
}
RecordDocument playlist(std::uint64_t id, bool master, std::uint32_t flags = 0) {
    RecordDocument row; row.header = header("mhyp", 184);
    set_record_unsigned(row, "playlist_id", id);
    set_record_unsigned(row, "playlist_id_2", master ? 0 : id);
    set_record_unsigned(row, "master_flag", master);
    set_record_unsigned(row, "playlist_kind_flags", flags);
    row.metadata = {write_mhod_text(1, "Library")};
    row.trailing_bytes = {0xab, 0xcd};
    return row;
}
RecordDocument music_category(std::uint64_t id, std::uint32_t type) {
    auto row = playlist(id, true);
    set_record_unsigned(row, "mhsd5_type", type);
    set_record_unsigned(row, "playlist_id", id);
    return row;
}
Bytes dataset(std::uint32_t type, const char* magic, const std::vector<Bytes>& records) {
    auto out = header("mhsd", 16); put(out, 12, type);
    auto list = header(magic, 12); put(list, 8, records.size());
    out.insert(out.end(), list.begin(), list.end());
    for (const auto& record : records) out.insert(out.end(), record.begin(), record.end());
    put(out, 8, out.size()); return out;
}
Bytes database(std::uint32_t version = 79, bool with_artists = true, const std::vector<Bytes>& tracks = {},
               bool mixed_indices = false) {
    auto root = header("mhbd", 244);
    put(root, 12, 1); put(root, 16, version); put(root, 20, with_artists ? 7 : 6);
    put(root, 24, 2000, 8); put(root, 32, 2, 2); put(root, 36, 3000, 8);
    auto podcast = playlist(200, false, 1);
    const auto with_entries = [&](RecordDocument master) {
        for (const auto& raw : tracks) {
            PlaylistEntryValues entry;
            entry.track_id = static_cast<std::uint32_t>(raw[16]) | (static_cast<std::uint32_t>(raw[17]) << 8) |
                (static_cast<std::uint32_t>(raw[18]) << 16) | (static_cast<std::uint32_t>(raw[19]) << 24);
            entry.position = static_cast<std::uint32_t>(master.entries.size());
            master.entries.push_back(read_record(write_playlist_entry(entry)));
        }
        if (mixed_indices) {
            const std::vector<LibraryIndexTrack> initial(tracks.size());
            const auto title = build_library_index(initial, LibrarySort::title);
            master.metadata.push_back(write_library_index52(title));
            master.metadata.push_back(write_library_index53(title));
            master.metadata.push_back(write_library_index52(build_library_index(initial, LibrarySort::album)));
        }
        return write_record(master);
    };
    std::vector<Bytes> type2{with_entries(playlist(100, true)), write_record(podcast)};
    std::vector<Bytes> type3{with_entries(playlist(101, true)), write_record(podcast)};
    std::vector<Bytes> type5{write_record(music_category(500, 4)), write_record(music_category(501, 5))};
    std::vector<Bytes> children{dataset(1, "mhlt", tracks), dataset(2, "mhlp", type2),
        dataset(3, "mhlp", type3), dataset(4, "mhla", {}), dataset(5, "mhlp", type5)};
    if (with_artists) children.insert(children.begin() + 4, dataset(8, "mhli", {}));
    for (const auto& child : children) root.insert(root.end(), child.begin(), child.end());
    auto opaque = header("mhsd", 16); put(opaque, 12, 9);
    opaque.insert(opaque.end(), {1, 2, 3}); put(opaque, 8, opaque.size());
    root.insert(root.end(), opaque.begin(), opaque.end());
    put(root, 8, root.size()); return root;
}
std::uint64_t number(const DatabaseContent& db, const RecordIndex& record, std::string_view key) {
    const auto field = db.field(record, key);
    return field && std::holds_alternative<std::uint64_t>(*field) ? std::get<std::uint64_t>(*field) : 0;
}
std::string metadata_text(const DatabaseContent& db, const MediaRecord& record, std::uint32_t type) {
    for (const auto& object : record.metadata) if (object.type == type) return object.text.value_or(std::string{});
    return {};
}
NewMediaTrack track(MediaKind kind, std::string location, std::string title) {
    NewMediaTrack result;
    result.kind = kind;
    result.title = std::move(title);
    result.device_location = std::move(location);
    result.artist = "Author";
    result.album = "Show";
    result.genre = "Podcast";
    result.size_bytes = 123456;
    result.duration_ms = 120000;
    result.bitrate_kbps = 128;
    result.year = 2026;
    return result;
}
MediaAdditionOptions options() {
    MediaAdditionOptions result(1700000000);
    result.identity_source = [next = std::uint64_t{10000}]() mutable { return next++; };
    return result;
}
const PlaylistRecord& find_playlist(const DatabaseContent& db, std::uint32_t dataset, std::uint64_t id) {
    for (const auto& row : db.playlists)
        if (row.dataset_type == dataset && number(db, row.record.chunk, "playlist_id") == id) return row;
    throw std::runtime_error("Expected playlist is missing");
}
std::vector<std::uint64_t> entry_track_ids(const DatabaseContent& db, const PlaylistRecord& row) {
    std::vector<std::uint64_t> result;
    for (const auto& entry : row.entries) result.push_back(number(db, entry.record.chunk, "track_id"));
    return result;
}
void checks() {
    auto raw = database();
    const Bytes device{0, 1, 2, 3, 4, 5, 6, 7};
    sign_hash58(raw, device);
    const auto source = read_database(raw);
    const auto settings = options();

    // ── Music through the generalized author finalizes the music category ──
    auto music = track(MediaKind::music, ":iPod_Control:Music:F00:SONG.mp3", "Song");
    music.artist = "Band"; music.album = "Record"; music.genre = "Rock";
    const auto music_draft = prepare_media_batch_addition(source, {&music, 1}, settings);
    require(music_draft.tracks.size() == 1 && music_draft.tracks[0].kind == MediaKind::music,
        "Music draft did not report its new track");
    const auto& music_row = music_draft.database->tracks.front();
    require(number(*music_draft.database, music_row.chunk, "media_type") == 0x01,
        "Music media_type changed");
    require(number(*music_draft.database, music_row.chunk, "skip_when_shuffling") == 0 &&
            number(*music_draft.database, music_row.chunk, "remember_position") == 0 &&
            number(*music_draft.database, music_row.chunk, "use_podcast_now_playing_flag") == 0,
        "Music received spoken-word playback flags");
    require(music_draft.finalized_category_playlists == std::vector<std::uint64_t>{500},
        "Music category was not finalized");
    require(entry_track_ids(*music_draft.database, find_playlist(*music_draft.database, 5, 500)) ==
            std::vector<std::uint64_t>{music_draft.tracks[0].track_id},
        "Music category membership is missing");
    require(entry_track_ids(*music_draft.database, find_playlist(*music_draft.database, 5, 501)).empty(),
        "Audiobook category received a music track");

    // The retained MP3 entry point must keep reporting categories as pending.
    NewMp3Track legacy;
    legacy.title = "Song"; legacy.artist = "Band"; legacy.album = "Record"; legacy.genre = "Rock";
    legacy.device_location = ":iPod_Control:Music:F00:SONG.mp3";
    legacy.size_bytes = 123456; legacy.duration_ms = 120000; legacy.bitrate_kbps = 128;
    MusicAdditionOptions legacy_options(1700000000);
    legacy_options.identity_source = [next = std::uint64_t{10000}]() mutable { return next++; };
    const auto legacy_draft = prepare_music_addition(source, legacy, legacy_options);
    require(legacy_draft.category_playlists_to_finalize == std::vector<std::uint64_t>{500, 501},
        "Retained MP3 entry point changed its pending-category contract");
    require(entry_track_ids(*legacy_draft.database, find_playlist(*legacy_draft.database, 5, 500)).empty(),
        "Retained MP3 entry point modified a device category");
    require(!std::equal(legacy_draft.database->bytes().begin(), legacy_draft.database->bytes().end(),
                        music_draft.database->bytes().begin(), music_draft.database->bytes().end()),
        "Category finalization made no observable difference");

    // ── Artwork link ─────────────────────────────────────────────────────
    // The image link is only authored when the caller supplies one; a track
    // without artwork keeps its template bytes and a short MHIT header refuses
    // the reference instead of dropping it.
    {
        require(number(*music_draft.database, music_row.chunk, "artwork_id_ref") == 0,
            "Track without artwork received a link");
        auto linked_source = read_database(database(45)); // 0x2d: extended header
        auto linked = music;
        linked.artwork_id = 4321;
        linked.artwork_size = 8192;
        const auto linked_draft = prepare_media_batch_addition(linked_source, {&linked, 1}, settings);
        const auto& linked_row = linked_draft.database->tracks.front();
        require(number(*linked_draft.database, linked_row.chunk, "artwork_count") == 1,
            "artwork_count was not written");
        require(number(*linked_draft.database, linked_row.chunk, "artwork_size") == 8192,
            "artwork_size was not written");
        require(number(*linked_draft.database, linked_row.chunk, "has_artwork") == 1,
            "has_artwork flag was not set");
        require(number(*linked_draft.database, linked_row.chunk, "artwork_id_ref") == 4321,
            "artwork_id_ref was not written");
        auto old_source = read_database(database(25)); // 0x19: no extended header
        rejects([&] { prepare_media_batch_addition(old_source, {&linked, 1}, settings); },
            "Artwork link was accepted for a short MHIT header");
    }

    // ── Database version classes ─────────────────────────────────
    // The MHIT profile depends only on the version class. A real iPod mini 2G
    // writes version 115 (0x73) and must get the same 624-byte profile as 0x4f;
    // anything up to 0x12 has no profile here and is refused.
    {
        auto modern = read_database(database(115));
        auto linked = music;
        linked.artwork_id = 7;
        linked.artwork_size = 1024;
        const auto modern_draft = prepare_media_batch_addition(modern, {&linked, 1}, settings);
        require(modern_draft.database->tracks.size() == 1, "Version 0x73 was rejected");
        const auto& modern_row = modern_draft.database->tracks.front();
        require(modern_row.chunk.header_length == 624, "Version 0x73 did not use the modern profile");
        require(number(*modern_draft.database, modern_row.chunk, "artwork_id_ref") == 7,
            "Version 0x73 lost the artwork link");
        auto classic = read_database(database(79));
        const auto classic_draft = prepare_media_batch_addition(classic, {&linked, 1}, settings);
        require(classic_draft.database->tracks.front().chunk.header_length == 624,
            "Version 0x4f did not use the modern profile");
        auto ancient = read_database(database(18)); // 0x12: 156-byte profile, not ported
        rejects([&] { prepare_media_batch_addition(ancient, {&music, 1}, settings); },
            "Version 0x12 was accepted without a profile");
    }

    // ── A device without an artist list gets one ─────────────────
    // An iPod mini carries no artist dataset. The authoring path creates the
    // container from the retained writer's empty MHSD 8 and puts the first
    // artist into it instead of refusing the transfer.
    {
        auto without = read_database(database(115, false));
        require(std::none_of(without.index.datasets.begin(), without.index.datasets.end(),
                    [](const auto& row) { return row.type == 8U; }),
            "The fixture still carries an artist list");
        const auto draft = prepare_media_batch_addition(without, {&music, 1}, settings);
        const auto artists = std::find_if(draft.database->index.datasets.begin(),
            draft.database->index.datasets.end(), [](const auto& row) { return row.type == 8U; });
        require(artists != draft.database->index.datasets.end(), "No artist list was created");
        require(artists->records.size() == 1, "The artist record is missing");
        const auto bytes = draft.database->bytes(
            {artists->chunk.offset, artists->chunk.total_length});
        require(bytes.size() > 188 && std::string_view(reinterpret_cast<const char*>(bytes.data()), 4) == "mhsd",
            "The created container is not an mhsd chunk");
        // Reference shape: 96-byte dataset header, then a 92-byte MHLI header.
        require(bytes[4] == 96, "The dataset header does not follow the reference layout");
        require(std::string_view(reinterpret_cast<const char*>(bytes.data() + 96), 4) == "mhli",
            "The created list is not an MHLI chunk");
        require(bytes[100] == 92, "The list header does not follow the reference layout");
        // The record count sits in the list header and the artist is counted.
        require(bytes[104] == 1, "The artist record was not counted in the list");
        require(bytes.size() > 188, "The container holds no record");
        require(deintunes::ipod::index_database(draft.database->bytes()).datasets.size() == 7,
            "The new dataset was not counted in the database header");
        require(draft.database->tracks.size() == 1, "The track was not added");
    }

    // ── A created artist list holds one entry per name ────────────
    // Two tracks name the same artist under different ids and a third names no
    // artist at all. The list gets one entry per name, the duplicate id is folded
    // onto the first and the nameless reference is cleared — the shape a
    // reference rewrite produces.
    {
        const auto track = [](std::uint32_t id, std::uint32_t artist, const char* name) {
            RecordDocument row; row.header = header("mhit", 624);
            set_record_unsigned(row, "track_id", id);
            set_record_unsigned(row, "db_track_id", 0x9000 + id);
            set_record_unsigned(row, "artist_id_ref", artist);
            row.metadata.push_back(write_mhod_text(1, "Titel"));
            row.metadata.push_back(write_mhod_text(2, ":iPod_Control:Music:F00:" + std::to_string(id) + ".mp3"));
            if (*name) row.metadata.push_back(write_mhod_text(4, name));
            return write_record(row);
        };
        const std::vector<Bytes> rows{track(900, 700, "Lenka"), track(901, 701, "Lenka"), track(902, 702, "")};
        auto source = read_database(database(115, false, rows));
        const auto draft = prepare_media_batch_addition(source, {&music, 1}, settings);
        const auto artists = std::find_if(draft.database->index.datasets.begin(),
            draft.database->index.datasets.end(), [](const auto& row) { return row.type == 8U; });
        require(artists != draft.database->index.datasets.end() && artists->records.size() == 2,
            "The created list does not hold one entry per artist name");
        const auto artist_ref = [&](std::size_t index) {
            const auto row = draft.database->tracks.at(index).chunk;
            const auto raw = draft.database->bytes({row.offset, row.total_length});
            std::uint32_t value = 0;
            for (unsigned i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(raw[480 + i]) << (8 * i);
            return value;
        };
        require(artist_ref(0) == 700, "The canonical artist id was not kept");
        require(artist_ref(1) == 700, "A duplicate artist id was not folded onto the first");
        require(artist_ref(2) == 0, "A nameless artist reference was not cleared");
    }

    // ── Podcast: type, flags, MHOD text, grouped device list ──────────────
    auto episode = track(MediaKind::podcast, ":iPod_Control:Music:F00:EP1.mp3", "Episode 1");
    episode.album = "Daily Show"; episode.artist = "Host";
    episode.category = "News"; episode.description = "First episode";
    episode.subtitle = "Sub"; episode.show_name = "Daily Show"; episode.episode_id = "ep-1";
    episode.network_name = "Network"; episode.keywords = "news";
    episode.filetype_description = "MPEG audio file";
    episode.podcast_enclosure_url = "https://example.invalid/ep1.mp3";
    episode.podcast_rss_url = "https://example.invalid/feed.xml";
    // Some devices provide letter jumps only for a subset of the master sorts.
    auto mixed = database(79, true, {}, true);
    sign_hash58(mixed, device);
    const auto mixed_source = read_database(mixed);
    const auto podcast_draft = prepare_media_batch_addition(mixed_source, {&episode, 1}, settings);
    const auto& episode_row = podcast_draft.database->tracks.front();
    require(number(*podcast_draft.database, episode_row.chunk, "media_type") == 0x04,
        "Podcast media_type is wrong");
    require(number(*podcast_draft.database, episode_row.chunk, "use_podcast_now_playing_flag") == 1 &&
            number(*podcast_draft.database, episode_row.chunk, "skip_when_shuffling") == 1 &&
            number(*podcast_draft.database, episode_row.chunk, "remember_position") == 1,
        "Podcast playback flags are missing");
    require(metadata_text(*podcast_draft.database, episode_row, 9) == "News" &&
            metadata_text(*podcast_draft.database, episode_row, 14) == "First episode" &&
            metadata_text(*podcast_draft.database, episode_row, 19) == "Daily Show" &&
            metadata_text(*podcast_draft.database, episode_row, 15) == "https://example.invalid/ep1.mp3" &&
            metadata_text(*podcast_draft.database, episode_row, 16) == "https://example.invalid/feed.xml" &&
            metadata_text(*podcast_draft.database, episode_row, 6) == "MPEG audio file",
        "Podcast metadata MHODs are missing or wrong");
    require(podcast_draft.finalized_category_playlists.empty(),
        "Podcasts must not enter a dataset-5 category");
    // Device 3 shows one group header (flag 256, no track) plus the episode.
    const auto& grouped = find_playlist(*podcast_draft.database, 3, 200);
    require(grouped.entries.size() == 2, "Podcast device list is not grouped");
    const auto group_id = number(*podcast_draft.database, grouped.entries[0].record.chunk, "group_id");
    require(number(*podcast_draft.database, grouped.entries[0].record.chunk, "podcast_group_flag") == 256 &&
            number(*podcast_draft.database, grouped.entries[0].record.chunk, "track_id") == 0 &&
            number(*podcast_draft.database, grouped.entries[1].record.chunk, "track_id") == podcast_draft.tracks[0].track_id &&
            number(*podcast_draft.database, grouped.entries[1].record.chunk, "group_id_ref") == group_id,
        "Podcast group header or child reference is wrong");
    require(metadata_text(*podcast_draft.database, grouped.entries[0].record, 1) == "Daily Show",
        "Podcast group title does not match the show");
    require(podcast_draft.added_podcast_groups == 1 && podcast_draft.removed_podcast_groups == 0,
        "Podcast group deltas are wrong");
    require(podcast_draft.rebuilt_podcast_playlists == std::vector<std::uint64_t>{200},
        "Podcast playlist was not reported as rebuilt");
    require(entry_track_ids(*podcast_draft.database, find_playlist(*podcast_draft.database, 2, 200)) ==
            std::vector<std::uint64_t>{podcast_draft.tracks[0].track_id},
        "Flat podcast copy lost its membership");
    require(podcast_draft.references.references_consistent(),
        "Podcast authoring produced inconsistent references");

    // ── Long show notes: the reference clamps, it does not fail ─────────────
    // Podcast notes regularly run to several thousand characters. mhod_writer.py:74-124
    // clamps a string MHOD to 8192 UTF-16 bytes for comment, description and lyrics (4096
    // for every other text) and drops a dangling high surrogate. The port compared its
    // round trip against the *input*, so every episode with longer notes was rejected with
    // "New media metadata exceeds the device text budget" and could not reach the iPod.
    {
        auto long_episode = episode;
        long_episode.device_location = ":iPod_Control:Music:F00:EP2.mp3";
        long_episode.title = "Episode 2";
        long_episode.description = std::string(5000, 'A');
        long_episode.comment = std::string(5000, 'C');
        const auto draft = prepare_media_batch_addition(source, {&long_episode, 1}, settings);
        const auto& row = draft.database->tracks.front();
        require(metadata_text(*draft.database, row, 14).size() == 4096,
            "A long description is not clamped to the reference's 4096 characters");
        require(metadata_text(*draft.database, row, 8).size() == 4096,
            "The comment copy of the notes is not clamped as well");
        // A show name is identity text: shortening it would rename the show on the iPod
        // without telling anyone, so it is refused instead of stored half.
        auto long_name = long_episode;
        long_name.device_location = ":iPod_Control:Music:F00:EP4.mp3";
        long_name.title = "Episode 4";
        long_name.description = "Short notes";
        long_name.show_name = std::string(3000, 'B');
        rejects([&] { prepare_media_batch_addition(source, {&long_name, 1}, settings); },
            "A long show name was stored shortened");
        // A surrogate pair at the cut is dropped whole: the text stays valid UTF-8 and
        // loses only the pair, never a half character.
        auto emoji_episode = long_episode;
        emoji_episode.device_location = ":iPod_Control:Music:F00:EP3.mp3";
        emoji_episode.title = "Episode 3";
        emoji_episode.description =
            std::string(4095, 'A') + "\xF0\x9F\x8E\xA7" + std::string(100, 'A');
        const auto emoji_draft = prepare_media_batch_addition(source, {&emoji_episode, 1}, settings);
        require(metadata_text(*emoji_draft.database, emoji_draft.database->tracks.front(), 14) ==
                    std::string(4095, 'A'),
            "A description cut inside a surrogate pair kept more than the pair");
    }

    // ── Audiobook: M4B profile, spoken-word flags, audiobook category ──────
    auto book = track(MediaKind::audiobook, ":iPod_Control:Music:F01:BOOK.m4b", "Chapter 1");
    book.filetype = "m4b"; book.album = "A Book"; book.artist = "Narrator";
    book.genre = "Audiobook"; book.bookmark_time_ms = 5000;
    book.filetype_description = "AAC audio file";
    const auto book_draft = prepare_media_batch_addition(source, {&book, 1}, settings);
    const auto& book_row = book_draft.database->tracks.front();
    require(number(*book_draft.database, book_row.chunk, "media_type") == 0x08,
        "Audiobook media_type is wrong");
    require(number(*book_draft.database, book_row.chunk, "filetype") == 0x4D344220 &&
            number(*book_draft.database, book_row.chunk, "mp3_flag") == 0 &&
            number(*book_draft.database, book_row.chunk, "audio_format_flag") == 1,
        "M4B format fields are wrong");
    require(number(*book_draft.database, book_row.chunk, "bookmark_time") == 5000,
        "Audiobook bookmark position was not written");
    require(number(*book_draft.database, book_row.chunk, "skip_when_shuffling") == 1 &&
            number(*book_draft.database, book_row.chunk, "remember_position") == 1 &&
            number(*book_draft.database, book_row.chunk, "use_podcast_now_playing_flag") == 0,
        "Audiobook playback flags are wrong");
    require(book_draft.finalized_category_playlists == std::vector<std::uint64_t>{501},
        "Audiobook category was not finalized");
    require(entry_track_ids(*book_draft.database, find_playlist(*book_draft.database, 5, 501)) ==
            std::vector<std::uint64_t>{book_draft.tracks[0].track_id},
        "Audiobook category membership is missing");
    require(entry_track_ids(*book_draft.database, find_playlist(*book_draft.database, 5, 500)).empty(),
        "Music category received an audiobook");
    require(find_playlist(*book_draft.database, 3, 200).entries.empty(),
        "Audiobook was added to the grouped podcast list");

    // ── Audiobook chapters: MHOD 17 with the authored timeline ────────────
    auto chaptered = book;
    chaptered.title = "Kapitelbuch";
    chaptered.device_location = ":iPod_Control:Music:F03:CHAPTERS.m4b";
    chaptered.chapters = {{0, "Kapitel 1"}, {60000, "Kapitel 2"}};
    const auto chaptered_draft = prepare_media_batch_addition(source, {&chaptered, 1}, settings);
    const auto& chaptered_row = chaptered_draft.database->tracks.front();
    const MetadataObject* chapter_object = nullptr;
    for (const auto& object : chaptered_row.metadata) if (object.type == 17) chapter_object = &object;
    require(chapter_object != nullptr, "Chapter MHOD 17 is missing");
    require(!chapter_object->text.has_value(), "Chapter MHOD must stay opaque");
    const auto chapter_document = read_chapter_data(
        chaptered_draft.database->bytes({chapter_object->chunk.offset, chapter_object->chunk.total_length}));
    require(chapter_document.root.type == "sean" && chapter_document.root.children.size() == 3,
        "Chapter MHOD does not contain the authored timeline");
    require(chapter_document.root.children[0].type == "chap" && chapter_document.root.children[0].start_ms == 0 &&
            chapter_document.root.children[0].children.size() == 1 &&
            chapter_document.root.children[0].children[0].text == "Kapitel 1",
        "First chapter atom is wrong");
    require(chapter_document.root.children[1].start_ms == 60000 &&
            chapter_document.root.children[1].children[0].text == "Kapitel 2",
        "Second chapter atom is wrong");
    require(chaptered_draft.references.references_consistent(),
        "Chapter authoring produced inconsistent references");

    // ── Rejections keep the source snapshot untouched ──────────────────────
    const auto before = source.bytes().size();
    auto mismatched = music; mismatched.filetype = "m4a";
    rejects([&] { prepare_media_batch_addition(source, {&mismatched, 1}, settings); },
        "Location/format mismatch was accepted");
    auto book_with_url = book; book_with_url.podcast_enclosure_url = "https://example.invalid/x.mp3";
    rejects([&] { prepare_media_batch_addition(source, {&book_with_url, 1}, settings); },
        "Audiobook with a podcast URL was accepted");
    auto music_with_url = music; music_with_url.podcast_rss_url = "https://example.invalid/feed.xml";
    rejects([&] { prepare_media_batch_addition(source, {&music_with_url, 1}, settings); },
        "Music with a podcast URL was accepted");
    auto podcast_m4b = episode; podcast_m4b.filetype = "m4b";
    podcast_m4b.device_location = ":iPod_Control:Music:F02:BOOK.m4b";
    rejects([&] { prepare_media_batch_addition(source, {&podcast_m4b, 1}, settings); },
        "M4B podcast was accepted");
    auto late_bookmark = book; late_bookmark.bookmark_time_ms = book.duration_ms + 1;
    rejects([&] { prepare_media_batch_addition(source, {&late_bookmark, 1}, settings); },
        "Bookmark beyond the duration was accepted");
    auto duplicate = episode;
    rejects([&] { prepare_media_batch_addition(source, {&episode, &duplicate}, settings); },
        "Duplicate device path was accepted");
    auto traversal = music; traversal.device_location = ":iPod_Control:Music:F00:..:EVIL.mp3";
    rejects([&] { prepare_media_batch_addition(source, {&traversal, 1}, settings); },
        "Unsafe device filename was accepted");
    auto decreasing_chapters = book;
    decreasing_chapters.title = "Bad chapters";
    decreasing_chapters.device_location = ":iPod_Control:Music:F04:BADCH.m4b";
    decreasing_chapters.chapters = {{60000, "Zwei"}, {30000, "Eins"}};
    rejects([&] { prepare_media_batch_addition(source, {&decreasing_chapters, 1}, settings); },
        "Out-of-order chapters were accepted");
    auto many_chapters = book;
    many_chapters.title = "Many chapters";
    many_chapters.device_location = ":iPod_Control:Music:F05:MANY.m4b";
    many_chapters.chapters.resize(501);
    for (std::size_t index = 0; index < many_chapters.chapters.size(); ++index)
        many_chapters.chapters[index] = {static_cast<std::uint32_t>(index * 1000),
                                         "Kapitel " + std::to_string(index + 1)};
    rejects([&] { prepare_media_batch_addition(source, {&many_chapters, 1}, settings); },
        "More than 500 chapters were accepted");
    require(source.bytes().size() == before && source.tracks.empty() && source.albums.empty() && source.artists.empty(),
        "A rejected batch modified the source snapshot");

    // ── Cooperative cancellation returns no draft ─────────────────────────
    std::stop_source stop;
    stop.request_stop();
    auto cancelled_settings = options();
    cancelled_settings.stop = stop.get_token();
    rejects([&] { prepare_media_batch_addition(source, {&episode, 1}, cancelled_settings); },
        "Cancelled media batch was not rejected");
}
void removal_checks() {
    // Two authored tracks, then one of them leaves again: the removal has to
    // unpick every structure the authoring path created.
    auto empty = read_database(database(115, false));
    const auto settings = options();
    auto first = track(MediaKind::music, ":iPod_Control:Music:F00:EINS.mp3", "Erster");
    first.artist = "Band";
    first.album = "Werk";
    auto second = track(MediaKind::music, ":iPod_Control:Music:F00:ZWEI.mp3", "Zweiter");
    second.artist = "Andere";
    second.album = "Anderes Werk";
    const std::array<NewMediaTrack, 2> inputs{first, second};
    const auto additions = prepare_media_batch_addition(empty, inputs, settings);
    require(additions.tracks.size() == 2 && additions.database->tracks.size() == 2,
        "The removal fixture was not authored");
    const auto survivor_before = additions.database->bytes(
        {additions.database->tracks[1].chunk.offset, additions.database->tracks[1].chunk.total_length});
    const std::uint32_t victim = additions.tracks[0].track_id;
    MediaRemovalOptions removal(settings.now_unix);
    removal.device_time = settings.device_time;
    const auto draft = prepare_media_removal(*additions.database, std::span<const std::uint32_t>(&victim, 1), removal);
    require(draft.removed.size() == 1 && draft.removed[0].track_id == victim &&
            draft.removed[0].device_location == first.device_location,
        "The removed track lost its identity or device location");
    require(draft.database->tracks.size() == 1, "The track row survived the removal");
    require(draft.removed_albums == 1 && draft.removed_artists == 1,
        "Orphaned album/artist rows survived the removal");
    require(draft.references.references_consistent(), "The removal draft is inconsistent");
    const auto survivor = draft.database->bytes(
        {draft.database->tracks[0].chunk.offset, draft.database->tracks[0].chunk.total_length});
    require(std::equal(survivor_before.begin(), survivor_before.end(), survivor.begin(), survivor.end()),
        "The surviving track changed");
    for (const auto& row : draft.database->playlists) {
        if (row.dataset_type != 2 && row.dataset_type != 3) continue;
        if (!number(*draft.database, row.record.chunk, "master_flag")) continue;
        require(entry_track_ids(*draft.database, row).size() == 1, "A master entry survived the removal");
    }
    // The built-in music category lost the removed member as well.
    for (const auto& row : draft.database->playlists) {
        if (row.dataset_type != 5 || number(*draft.database, row.record.chunk, "mhsd5_type") != 4) continue;
        require(entry_track_ids(*draft.database, row).size() == 1, "The music category kept the removed member");
    }
    // Unknown, repeated and empty requests are refused before any work is done.
    const std::uint32_t stranger = 999;
    rejects([&] { prepare_media_removal(*additions.database, std::span<const std::uint32_t>(&stranger, 1), removal); },
        "An unknown track identity was accepted");
    const std::uint32_t twice[2]{victim, victim};
    rejects([&] { prepare_media_removal(*additions.database, std::span<const std::uint32_t>(twice, 2), removal); },
        "A repeated track identity was accepted");
    rejects([&] { prepare_media_removal(*additions.database, {}, removal); }, "An empty removal was accepted");
}

void video_checks() {
    auto raw = database();
    auto source = read_database(raw);
    std::vector<DatabaseListEdit> lists;
    for (const auto& list : source.index.datasets) {
        if (list.type != 5) continue;
        DatabaseListEdit edit{list.chunk.offset, {}};
        for (const auto& row : list.records) edit.records.push_back(ExistingDatabaseRecord{row.offset});
        edit.records.push_back(write_record(music_category(502, 2)));
        edit.records.push_back(write_record(music_category(503, 3)));
        lists.push_back(std::move(edit));
    }
    source = read_database(rebuild_database_lists(raw, lists).draft.bytes);
    for (const auto version : {25U, 45U, 79U}) {
        raw.assign(source.bytes().begin(), source.bytes().end());
        put(raw, 16, version);
        const auto db = read_database(raw);
        auto movie = track(MediaKind::movie, ":iPod_Control:Music:F00:FILM.mp4", "Film");
        movie.filetype = "mp4";
        movie.bitrate_kbps = 1500;
        auto series = track(MediaKind::tv_show, ":iPod_Control:Music:F00:SERIE.m4v", "Folge");
        series.filetype = "m4v"; series.show_name = "Reihe";
        series.season_number = 2; series.episode_number = 3;
        const std::array<NewMediaTrack, 2> inputs{movie, series};
        const auto result = prepare_media_batch_addition(db, inputs, options());
        require(result.references.references_consistent() && result.database->tracks.size() == 2,
                "Video authoring produced inconsistent device records");
        const auto& stored = *result.database;
        require(number(stored, stored.tracks[0].chunk, "media_type") == 2 &&
                number(stored, stored.tracks[1].chunk, "media_type") == 0x40 &&
                number(stored, stored.tracks[1].chunk, "movie_flag") == 1 &&
                number(stored, stored.tracks[1].chunk, "season_number") == 2 &&
                number(stored, stored.tracks[1].chunk, "episode_number") == 3 &&
                metadata_text(stored, stored.tracks[1], 19) == "Reihe",
                "Video kind, playback flag or TV metadata was not authored");
        require(entry_track_ids(stored, find_playlist(stored, 5, 502)) ==
                    std::vector<std::uint64_t>{result.tracks[0].track_id} &&
                entry_track_ids(stored, find_playlist(stored, 5, 503)) ==
                    std::vector<std::uint64_t>{result.tracks[1].track_id},
                "Movie and TV browsing categories gained the wrong media kind");
    }
}
} // namespace

int main() {
    try {
        checks();
        removal_checks();
        video_checks();
        std::cout << "Validated music, podcast and audiobook authoring, chapter timelines, device categories, "
                     "grouped podcast lists, format flags and rejection paths\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
