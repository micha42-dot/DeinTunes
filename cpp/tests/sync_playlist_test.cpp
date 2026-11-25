// SPDX-License-Identifier: MIT
// Playlist-file sync discovery: BLAKE2b managed identities against Python's
// hashlib vectors, the reference's title derivation, the id prefix rule and the
// folder scan with its skipped entries.
#include "deintunes/ipod/blake2b.hpp"
#include "deintunes/ipod/metadata.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include "sync_playlist_commit.hpp"
#include "sync_playlist_files.hpp"
#include "sync_playlist_planner.hpp"
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <random>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

using namespace deintunes::desktop::qt;
namespace fs = std::filesystem;
namespace ipod = deintunes::ipod;

namespace {

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void require_equal(const std::string& actual, const std::string& expected, const char* message) {
    if (actual != expected)
        throw std::runtime_error(std::string(message) + ": got \"" + actual + "\", expected \"" +
                                 expected + "\"");
}

void require_equal(std::uint64_t actual, std::uint64_t expected, const char* message) {
    if (actual != expected)
        throw std::runtime_error(std::string(message) + ": got " + std::to_string(actual) +
                                 ", expected " + std::to_string(expected));
}

std::string hex_of(const std::vector<std::uint8_t>& bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const auto byte : bytes) {
        text += digits[byte >> 4];
        text += digits[byte & 0x0F];
    }
    return text;
}

std::vector<std::uint8_t> bytes_of(const std::string& text) {
    return std::vector<std::uint8_t>(text.begin(), text.end());
}

// path::u8string() is std::u8string in C++20, so the bytes are taken as they are.
std::string utf8_of(const fs::path& path) {
    const auto bytes = path.u8string();
    return std::string(bytes.begin(), bytes.end());
}

// hashlib.blake2b(data, digest_size=5).hexdigest() and the first 32 hex
// characters of the full 64-byte digest, both produced by CPython 3.
void blake2b_checks() {
    struct Vector {
        std::string input;
        const char* short_digest; // 5 bytes
        const char* long_prefix;  // first 16 bytes of the 64-byte digest
    };
    const std::vector<Vector> vectors{
        {"", "7d64c5272e", "786a02f742015903c6c6fd852552d272"},
        {"abc", "44229fc0ef", "ba80a53f981c4d0d6a2797b69f12f6e9"},
        {"c:\\music\\mix.m3u8", "dd09574ea8", "01aafe6b4ab5855c09a48c4ca1c978d6"},
        {std::string(128, 'x'), "b5cf59d107", "082b91ea2e15d1556d2ceefdd5af5d64"},
        {std::string(129, 'y'), "5040a225e8", "b5a49bd30a88f4b0a5c36d2d57c3a550"},
        {std::string(300, 'z'), "ed59153c70", "b06b62e12254994680b331bc57d8695c"},
    };
    for (const auto& vector : vectors) {
        const auto bytes = bytes_of(vector.input);
        require_equal(hex_of(ipod::blake2b(bytes, 5)), vector.short_digest,
                      "5-byte BLAKE2b digest differs from hashlib");
        require(hex_of(ipod::blake2b(bytes, 64)).starts_with(vector.long_prefix),
                "64-byte BLAKE2b digest differs from hashlib");
        // A short digest is not a truncation of the long one: the length is hashed.
        require(hex_of(ipod::blake2b(bytes, 5)) != hex_of(ipod::blake2b(bytes, 64)).substr(0, 10),
                "short BLAKE2b digest must not equal the truncated long digest");
    }
    // The big-endian 40-bit form used for managed playlist identities.
    require_equal(ipod::blake2b_40(bytes_of("abc")), 0x44229fc0efULL,
                  "big-endian 40-bit BLAKE2b differs");
    require_equal(ipod::blake2b_40(bytes_of("")), 0x7d64c5272eULL,
                  "big-endian 40-bit BLAKE2b of empty differs");
    bool rejected = false;
    try {
        ipod::blake2b(bytes_of("abc"), 0);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected, "digest length 0 must be rejected");
    rejected = false;
    try {
        ipod::blake2b(bytes_of("abc"), 65);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected, "digest length 65 must be rejected");
}

// _derive_name of playlist_parser.py:130-133, with CPython's str.title() results.
void title_checks() {
    const auto title = [](const char* name) {
        return sync_playlist_title_from_path(path_from_utf8(std::string("c:\\music\\") + name));
    };
    require_equal(title("Mix_Tapes-2024.m3u8"), "Mix Tapes 2024", "underscores and hyphens");
    require_equal(title("dj_set-ibiza.m3u"), "Dj Set Ibiza", "lower case stem is title-cased");
    require_equal(title("ROCK_anthems.pls"), "Rock Anthems", "upper case stem is lower-cased");
    require_equal(title("abc2def.xspf"), "Abc2Def", "a digit starts a new title word");
    require_equal(title("MiXeD_case.m3u8"), "Mixed Case", "mixed case stem");
    require_equal(title("___.m3u"), "Imported Playlist", "empty stem falls back");
    require_equal(title("   .m3u"), "Imported Playlist", "blank stem falls back");
    // Umlauts survive the round trip through UTF-8 and Qt's character tables.
    require_equal(title("\xc3\xbc" "ber_mix.m3u"), "\xc3\x9c" "ber Mix", "umlaut stem");
}

// The managed id rule of sync_playlist_files.py:58-68 against hashlib values.
void identity_checks() {
    struct Vector {
        const char* key;
        std::uint64_t id;
    };
    const std::vector<Vector> vectors{
        {"c:\\music\\mix tapes 2024.m3u8", 0x494f50073b6333b7ULL},
        {"c:\\music\\dj set ibiza.m3u", 0x494f50b9d26bfe89ULL},
        {"c:\\music\\rock anthems.pls", 0x494f5010f7c775e0ULL},
    };
    for (const auto& vector : vectors) {
        const auto id = sync_playlist_file_id_from_key(vector.key);
        require_equal(id, vector.id, "managed playlist id differs from the reference");
        require(is_managed_sync_playlist_id(id), "managed id prefix not recognized");
    }
    require(!is_managed_sync_playlist_id(0), "id 0 must not count as managed");
    require(!is_managed_sync_playlist_id(1), "id 1 must not count as managed");
    require(!is_managed_sync_playlist_id(0x1234ULL << k_managed_playlist_shift),
            "a foreign high word must not count as managed");
    // Case differences of the same file share the id, because the key is normcased.
    require_equal(sync_playlist_file_id_from_key("c:\\music\\mix tapes 2024.m3u8"),
                  sync_playlist_file_id_from_key("c:\\music\\mix tapes 2024.m3u8"),
                  "the id of one key is deterministic");
}

void extension_checks() {
    require(is_sync_playlist_extension(".m3u"), ".m3u is a playlist");
    require(is_sync_playlist_extension(".M3U8"), ".M3U8 is a playlist, case-insensitively");
    require(is_sync_playlist_extension(".pls"), ".pls is a playlist");
    require(is_sync_playlist_extension(".xspf"), ".xspf is a playlist");
    require(!is_sync_playlist_extension(".mp3"), ".mp3 is not a playlist");
    require(!is_sync_playlist_extension("m3u"), "a bare extension without the dot is not a playlist");
    require(is_sync_playlist_file(path_from_utf8("c:\\music\\mix.M3U")), "M3U file not recognized");
    require(!is_sync_playlist_file(path_from_utf8("c:\\music\\track.mp3")), "MP3 counted as playlist");
}

// A folder that removes itself, so a failing check never leaves files behind.
struct TempFolder {
    fs::path path;
    TempFolder() {
        static int counter = 0;
        path = fs::temp_directory_path() /
               ("deintunes-playlist-sync-" + std::to_string(++counter) + "-" +
                std::to_string(std::random_device{}()));
        fs::create_directories(path);
    }
    ~TempFolder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;
};

void write_file(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!stream) throw std::runtime_error("cannot write test file " + file.string());
}

// discover_sync_playlist_files of sync_playlist_files.py:71-130 on a real folder.
void discovery_checks() {
    TempFolder folder;
    const auto root = folder.path;
    // Media the playlists reference.
    write_file(root / "a.mp3", "audio-a");
    write_file(root / "b.m4a", "audio-b");
    write_file(root / "v.mp4", "video-v");
    write_file(root / "nested" / "inner.m3u", "#EXTM3U\n../a.mp3\n");
    // Playlists in several formats plus entries the scan must skip.
    write_file(root / "mix tapes 2024.m3u8",
               "#EXTM3U\n#EXTINF:120,Alpha\na.mp3\n#EXTINF:180,Beta\nb.m4a\nmissing.mp3\n"
               "http://example.invalid/stream.mp3\n");
    write_file(root / "Rock anthems.pls", "[playlist]\nFile1=b.m4a\nTitle1=Beta\nNumberOfEntries=1\n");
    write_file(root / "UPPER.M3U", "a.mp3\n");
    write_file(root / "videos.m3u", "v.mp4\n");
    // Files the scan must ignore.
    write_file(root / "._junk.m3u", "a.mp3\n");
    write_file(root / ".DS_Store", "binary");
    write_file(root / "notes.txt", "not a playlist");

    MediaFolderEntry entry;
    entry.directory = QString::fromStdString(utf8_of(root));
    entry.recurse = true;
    entry.mediaTypes = {QStringLiteral("playlists")};

    // Video entries are dropped while the device does not support video.
    const auto audio_only = discover_sync_playlist_files({entry}, false);
    require(!audio_only.incomplete, "the scan of an existing folder must complete");
    require_equal(audio_only.playlists.size(), 5ULL, "playlist file count");
    require_equal(audio_only.source_playlist_ids.size(), 5ULL, "source playlist id count");
    for (const auto id : audio_only.source_playlist_ids)
        require(is_managed_sync_playlist_id(id), "a scanned playlist id is not managed");
    require_equal(audio_only.media_paths.size(), 2ULL, "unique referenced media files");

    // Ordered by stable path key, so the playlist order is deterministic.
    std::vector<std::string> titles;
    for (const auto& playlist : audio_only.playlists) titles.push_back(playlist.title);
    const std::vector<std::string> expected_titles{
        "Mix Tapes 2024", "Inner", "Rock Anthems", "Upper", "Videos"};
    require(titles == expected_titles, "the scan order or the derived titles differ");
    // Every discovery is sorted by its own stable path key.
    std::vector<std::string> keys;
    for (const auto& playlist : audio_only.playlists) keys.push_back(playlist.source_path);
    require(std::is_sorted(keys.begin(), keys.end()), "playlists are not key-sorted");

    // The mixed playlist counts what it could not use.
    const SyncPlaylistFile* mixed = nullptr;
    for (const auto& playlist : audio_only.playlists)
        if (playlist.title == "Mix Tapes 2024") mixed = &playlist;
    require(mixed != nullptr, "the mixed playlist is missing");
    require_equal(mixed->items.size(), 2ULL, "resolved entries of the mixed playlist");
    require_equal(mixed->total_entries, 3ULL, "the stream is not an entry");
    require_equal(mixed->skipped_entries, 1ULL, "the missing file is a skipped entry");
    require(mixed->skipped_paths.size() == 1 && mixed->skipped_paths.front().ends_with("missing.mp3"),
            "review lost the missing filename");
    require_equal(mixed->playlist_id, sync_playlist_file_id_from_key(mixed->source_path),
                  "the playlist id is the id of its file");

    // Video support admits the video playlist's entry.
    const auto with_video = discover_sync_playlist_files({entry}, true);
    require_equal(with_video.media_paths.size(), 3ULL, "video entries are admitted");
    const SyncPlaylistFile* videos = nullptr;
    for (const auto& playlist : with_video.playlists)
        if (playlist.title == "Videos") videos = &playlist;
    require(videos != nullptr && videos->items.size() == 1, "the video playlist lost its entry");

    // A flat scan stays in the top folder.
    auto flat = entry;
    flat.recurse = false;
    const auto shallow = discover_sync_playlist_files({flat}, false);
    require_equal(shallow.playlists.size(), 4ULL, "flat scan ignores the nested playlist");

    // A root that does not ask for playlists is never scanned.
    auto music_only = entry;
    music_only.mediaTypes = {QStringLiteral("music")};
    const auto ignored = discover_sync_playlist_files({music_only}, false);
    require(ignored.playlists.empty(), "a music-only root must not yield playlists");

    auto missing = entry;
    missing.directory += QStringLiteral("/unavailable");
    for (const bool recursive : {true, false}) {
        missing.recurse = recursive;
        const auto failed = discover_sync_playlist_files({entry, missing}, true);
        require(failed.incomplete && failed.unreadable_path.ends_with("unavailable"),
                "an inaccessible root looked like a complete scan");
    }
    std::stop_source stop;
    const auto cancelled = discover_sync_playlist_files({entry}, true, stop.get_token(),
        [&](std::string_view stage, std::size_t done, std::size_t total) {
            if (stage == "entries" && done == total) stop.request_stop();
        });
    require(cancelled.incomplete && cancelled.unreadable_path.empty(),
            "cancelling the last entry was mistaken for a complete scan or a read error");
    write_file(root / "damaged.xspf", "<playlist><trackList><track><location>a.mp3</location></track>"
               "<track><location>b.m4a</track></trackList></playlist>");
    const auto damaged = discover_sync_playlist_files({entry}, true);
    require(damaged.incomplete && damaged.unreadable_path.ends_with("damaged.xspf"),
            "a malformed playlist was accepted as a shorter valid playlist");
}

// --- playlist planner --------------------------------------------------------

SyncPlaylistFile playlist_file(std::string key, std::string title,
                               const std::vector<std::string>& items,
                               std::size_t skipped = 0) {
    SyncPlaylistFile file;
    file.source_path = std::move(key);
    file.playlist_id = sync_playlist_file_id_from_key(file.source_path);
    file.title = std::move(title);
    for (const auto& item : items) {
        file.items.push_back({item});
        file.media_paths.push_back(item);
    }
    file.total_entries = file.items.size() + skipped;
    file.skipped_entries = skipped;
    return file;
}

SyncPlaylistDiscovery discovery_of(std::vector<SyncPlaylistFile> playlists) {
    SyncPlaylistDiscovery discovery;
    std::set<std::string> seen;
    for (const auto& playlist : playlists) {
        discovery.source_playlist_ids.push_back(playlist.playlist_id);
        for (const auto& path : playlist.media_paths)
            if (seen.insert(path).second) discovery.media_paths.push_back(path);
    }
    discovery.playlists = std::move(playlists);
    return discovery;
}

DevicePlaylistFacts device_playlist(std::uint64_t id, std::string title,
                                    std::vector<std::uint32_t> tracks, bool master = false) {
    DevicePlaylistFacts facts;
    facts.playlistId = id;
    facts.datasetType = 2;
    facts.master = master;
    facts.title = std::move(title);
    facts.trackIds = std::move(tracks);
    return facts;
}

// build_sync_playlist_changes of sync_playlist_planner.py:29-126.
void planner_checks() {
    const std::string mix = "c:\\music\\mix tapes 2024.m3u8";
    const std::string rock = "c:\\music\\rock anthems.pls";
    const auto mix_id = sync_playlist_file_id_from_key(mix);
    const auto rock_id = sync_playlist_file_id_from_key(rock);

    // Without a discovery there is nothing to plan.
    require(build_sync_playlist_plan({}).empty(), "an empty input must plan nothing");

    // A source file the device does not know becomes an addition with real ids.
    SyncPlaylistPlannerInput input;
    auto discovery = discovery_of(
        {playlist_file(mix, "Mix Tapes 2024", {"c:\\music\\a.mp3", "c:\\music\\b.mp3"})});
    input.discovery = &discovery;
    input.sourcePathToDbTrackId = {{"c:\\music\\a.mp3", 101}, {"c:\\music\\b.mp3", 102}};
    auto plan = build_sync_playlist_plan(input);
    require(plan.toAdd.size() == 1 && plan.toEdit.empty() && plan.toRemove.empty(),
            "a missing managed playlist must be added");
    require(plan.toAdd[0].playlistId == mix_id && plan.toAdd[0].isNew,
            "the added playlist keeps its managed id and is new");
    require(plan.toAdd[0].items.size() == 2, "both known tracks are attached");
    require(plan.toAdd[0].items[0].dbTrackId == 101 && plan.toAdd[0].items[1].dbTrackId == 102,
            "the track ids follow the file order");

    // The identical playlist already on the device needs no work at all.
    input.existingPlaylists = {device_playlist(mix_id, "Mix Tapes 2024", {101, 102})};
    plan = build_sync_playlist_plan(input);
    require(plan.empty(), "an identical playlist must not be touched");

    // A changed title or a changed order needs an edit.
    input.existingPlaylists = {device_playlist(mix_id, "Mix Tapes", {101, 102})};
    plan = build_sync_playlist_plan(input);
    require(plan.toEdit.size() == 1 && !plan.toEdit[0].isNew, "a changed title must be edited");
    input.existingPlaylists = {device_playlist(mix_id, "Mix Tapes 2024", {102, 101})};
    plan = build_sync_playlist_plan(input);
    require(plan.toEdit.size() == 1, "a changed order must be edited");

    // A track the sync still adds keeps the playlist open without guessing an id.
    input.existingPlaylists = {device_playlist(mix_id, "Mix Tapes 2024", {101})};
    input.sourcePathToDbTrackId = {{"c:\\music\\a.mp3", 101}};
    input.pendingAddSourcePaths = {"c:\\music\\b.mp3"};
    plan = build_sync_playlist_plan(input);
    require(plan.toEdit.size() == 1, "a pending track must be edited once its id exists");
    require(plan.toEdit[0].items.size() == 2 && plan.toEdit[0].items[1].dbTrackId == 0,
            "the pending track stays without an id");

    // A referenced file the device can never take stays out of the device list, so
    // an otherwise matching playlist needs no update at all.
    input.pendingAddSourcePaths.clear();
    plan = build_sync_playlist_plan(input);
    require(plan.empty(), "an unknown track alone must not reopen a matching playlist");
    input.existingPlaylists.front().trackIds = {101, 102};
    plan = build_sync_playlist_plan(input);
    require(plan.empty() && plan.held.size() == 1 && !plan.held.front().isNew &&
                plan.held.front().skippedPaths == std::vector<std::string>{"c:\\music\\b.mp3"},
            "an unresolved reference shortened an existing device playlist");
    input.sourcePathToDbTrackId.clear();
    input.existingPlaylists.clear();
    plan = build_sync_playlist_plan(input);
    require(plan.empty() && plan.held.size() == 1 && plan.held.front().isNew &&
                plan.held.front().skippedPaths.size() == 2, "an entirely unmatched playlist was offered for writing");
    input.sourcePathToDbTrackId = {{"c:\\music\\a.mp3", 101}};

    // A new playlist still records what it had to skip.
    input.existingPlaylists.clear();
    plan = build_sync_playlist_plan(input);
    require(plan.toAdd.size() == 1 && plan.toAdd[0].items.size() == 1,
            "the addition keeps only the attachable track");
    require(plan.toAdd[0].skippedEntries == 1, "the unknown track counts as skipped");
    require(plan.toAdd[0].totalEntries == 2, "the file's own entry count is kept");

    // A managed playlist without a source file is removed; a foreign one is kept.
    constexpr std::uint64_t gone = 0x494f5000000000ffULL;
    input.existingPlaylists = {device_playlist(mix_id, "Mix Tapes 2024", {101, 102}),
                               device_playlist(4242, "My Favourites", {101}),
                               device_playlist(gone, "Gone", {101})};
    input.sourcePathToDbTrackId = {{"c:\\music\\a.mp3", 101}, {"c:\\music\\b.mp3", 102}};
    plan = build_sync_playlist_plan(input);
    require(plan.toRemove.size() == 1 && plan.toRemove[0].playlistId == gone,
            "only the managed playlist without a file is removed");

    discovery.incomplete = true;
    require(build_sync_playlist_plan(input).toRemove.empty(),
            "An incomplete folder scan scheduled missing managed playlists for deletion");
    discovery.incomplete = false;
    auto primary_row = device_playlist(mix_id, "Old title", {101});
    auto mirror_row = primary_row;
    mirror_row.datasetType = 3;
    mirror_row.podcast = true;
    for (const bool mirror_first : {false, true}) {
        input.existingPlaylists = mirror_first
            ? std::vector<DevicePlaylistFacts>{mirror_row, primary_row}
            : std::vector<DevicePlaylistFacts>{primary_row, mirror_row};
        require(build_sync_playlist_plan(input).toEdit.size() == 1,
                "A dataset-3 mirror hid the primary playlist from editing");
    }
    for (int flag = 0; flag < 4; ++flag) {
        auto protected_row = device_playlist(gone, "Protected", {101});
        protected_row.smart = flag == 0;
        protected_row.category = flag == 1;
        protected_row.podcast = flag == 2;
        protected_row.folder = flag == 3;
        input.existingPlaylists = {protected_row};
        require(build_sync_playlist_plan(input).toRemove.empty(),
                "A managed-looking smart, category, podcast or folder playlist was scheduled for deletion");
        protected_row.playlistId = mix_id;
        input.existingPlaylists = {protected_row};
        require(build_sync_playlist_plan(input).toEdit.empty(),
                "A file sync overwrote protected playlist rules or structure");
    }

    // A master row is never removed, even when its id looks managed.
    input.existingPlaylists = {device_playlist(0x494f5000000000aaULL, "Master", {}, true)};
    plan = build_sync_playlist_plan(input);
    require(plan.toRemove.empty(), "a master row is never removed");

    // A selection restriction plans only the chosen files, and the device keeps
    // the playlists of the files that were merely not selected this time.
    input.restrictToSelection = true;
    input.selectedPlaylistSourceKeys = {rock};
    auto both = discovery_of({playlist_file(mix, "Mix Tapes 2024", {"c:\\music\\a.mp3"}),
                              playlist_file(rock, "Rock Anthems", {"c:\\music\\b.mp3"})});
    input.discovery = &both;
    input.existingPlaylists = {device_playlist(mix_id, "Mix Tapes 2024", {101}),
        device_playlist(gone, "Unselected missing source", {102})};
    plan = build_sync_playlist_plan(input);
    require(plan.toAdd.size() == 1 && plan.toAdd[0].playlistId == rock_id,
            "only the selected playlist is added");
    require(plan.toRemove.empty(), "the unselected source keeps its device playlist");

    // An empty selection is a real answer, not a missing one: nothing is added
    // or edited, and the device keeps every playlist that still has a file. It
    // is the reason the window stores a flag beside the set.
    input.selectedPlaylistSourceKeys.clear();
    plan = build_sync_playlist_plan(input);
    require(plan.toAdd.empty() && plan.toEdit.empty(), "an empty selection plans no playlist");
    require(plan.toRemove.empty(), "an empty selection removes nothing");

    // A duplicate file resolves to the representative track of the alias map.
    input.restrictToSelection = false;
    input.selectedPlaylistSourceKeys.clear();
    input.sourcePathAliases = {{"c:\\music\\a-copy.mp3", "c:\\music\\a.mp3"}};
    auto aliased = discovery_of({playlist_file(rock, "Rock Anthems", {"c:\\music\\a-copy.mp3"})});
    input.discovery = &aliased;
    input.existingPlaylists.clear();
    plan = build_sync_playlist_plan(input);
    require(plan.toAdd.size() == 1 && plan.toAdd[0].items.size() == 1, "the alias resolves");
    require(plan.toAdd[0].items[0].dbTrackId == 101, "the alias uses the representative id");
    require(plan.toAdd[0].items[0].sourcePath == "c:\\music\\a.mp3", "the canonical path is used");
}

// --- playlist commit ---------------------------------------------------------

using Bytes = std::vector<std::uint8_t>;

void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (i * 8));
}

Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size);
    std::copy_n(magic, 4, bytes.begin());
    put(bytes, 4, static_cast<std::uint32_t>(size));
    return bytes;
}

// The parsed row with `id`, or nullptr when the commit removed it.
const ipod::PlaylistRecord* playlist_by_id(const ipod::DatabaseContent& database, std::uint64_t id) {
    for (const auto& row : database.playlists) {
        const auto value = database.field(row.record.chunk, "playlist_id");
        if (value && std::holds_alternative<std::uint64_t>(*value) &&
            std::get<std::uint64_t>(*value) == id)
            return &row;
    }
    return nullptr;
}

// Track ids of the row's MHIPs in file order, read through the public field API.
std::vector<std::uint32_t> entry_ids(const ipod::DatabaseContent& database,
                                     const ipod::PlaylistRecord& row) {
    std::vector<std::uint32_t> ids;
    for (const auto& entry : row.entries) {
        const auto value = database.field(entry.record.chunk, "track_id");
        if (value && std::holds_alternative<std::uint64_t>(*value))
            ids.push_back(static_cast<std::uint32_t>(std::get<std::uint64_t>(*value)));
    }
    return ids;
}

std::string title_of(const ipod::PlaylistRecord& row) {
    for (const auto& object : row.record.metadata)
        if (object.type && *object.type == 1 && object.text) return *object.text;
    return {};
}

// A device database with `count` tracks, one master and one regular playlist
// "Road Trip" (id 900) holding tracks 1 and 2. With `with_dataset3` the podcast
// container carries its own master, so a regular playlist is mirrored there too.
Bytes playlist_database(std::size_t count, bool with_dataset3 = false) {
    auto root = header("mhbd", 244);
    put(root, 12, 1); put(root, 16, 79); put(root, 20, with_dataset3 ? 4 : 3);
    put(root, 36, 3000); put(root, 40, 0); // non-zero secondary identity
    auto tracks = header("mhlt", 12); put(tracks, 8, static_cast<std::uint32_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        ipod::RecordDocument row; row.header = header("mhit", 212);
        ipod::set_record_unsigned(row, "track_id", i + 1);
        ipod::set_record_unsigned(row, "db_track_id", 0xfedcba9800000000ULL + i);
        ipod::set_record_unsigned(row, "length", (i + 1) * 1000);
        ipod::set_record_unsigned(row, "media_type", 1);
        row.metadata = {ipod::write_mhod_text(1, "Track " + std::to_string(i + 1)),
                        ipod::write_mhod_text(4, "Artist"), ipod::write_mhod_text(3, "Album"),
                        ipod::write_mhod_text(2, ":iPod_Control:Music:F00:Track " +
                                                     std::to_string(i + 1) + ".mp3")};
        const auto bytes = ipod::write_record(row);
        tracks.insert(tracks.end(), bytes.begin(), bytes.end());
    }
    auto track_ds = header("mhsd", 16); put(track_ds, 12, 1);
    track_ds.insert(track_ds.end(), tracks.begin(), tracks.end());
    put(track_ds, 8, static_cast<std::uint32_t>(track_ds.size()));

    auto lists = header("mhlp", 12); put(lists, 8, 2);
    {
        ipod::RecordDocument row; row.header = header("mhyp", 108);
        ipod::set_record_unsigned(row, "playlist_id", 1);
        ipod::set_record_unsigned(row, "master_flag", 1);
        for (std::size_t i = 0; i < count; ++i) {
            ipod::PlaylistEntryValues entry; entry.track_id = static_cast<std::uint32_t>(i + 1);
            entry.position = static_cast<std::uint32_t>(row.entries.size());
            row.entries.push_back(ipod::read_record(ipod::write_playlist_entry(entry)));
        }
        const auto bytes = ipod::write_record(row);
        lists.insert(lists.end(), bytes.begin(), bytes.end());
    }
    {
        ipod::RecordDocument row; row.header = header("mhyp", 108);
        ipod::set_record_unsigned(row, "playlist_id", 900);
        row.metadata = {ipod::write_mhod_text(1, "Road Trip")};
        for (const auto id : {1U, 2U}) {
            ipod::PlaylistEntryValues entry; entry.track_id = id;
            entry.position = static_cast<std::uint32_t>(row.entries.size());
            row.entries.push_back(ipod::read_record(ipod::write_playlist_entry(entry)));
        }
        const auto bytes = ipod::write_record(row);
        lists.insert(lists.end(), bytes.begin(), bytes.end());
    }
    auto playlist_ds = header("mhsd", 16); put(playlist_ds, 12, 2);
    playlist_ds.insert(playlist_ds.end(), lists.begin(), lists.end());
    put(playlist_ds, 8, static_cast<std::uint32_t>(playlist_ds.size()));

    auto albums = header("mhla", 12); put(albums, 8, 0);
    auto album_ds = header("mhsd", 16); put(album_ds, 12, 4);
    album_ds.insert(album_ds.end(), albums.begin(), albums.end());
    put(album_ds, 8, static_cast<std::uint32_t>(album_ds.size()));

    root.insert(root.end(), track_ds.begin(), track_ds.end());
    root.insert(root.end(), playlist_ds.begin(), playlist_ds.end());
    root.insert(root.end(), album_ds.begin(), album_ds.end());
    if (with_dataset3) {
        auto podcasts = header("mhlp", 12); put(podcasts, 8, 1);
        ipod::RecordDocument row; row.header = header("mhyp", 108);
        ipod::set_record_unsigned(row, "playlist_id", 101);
        ipod::set_record_unsigned(row, "master_flag", 1);
        for (std::size_t i = 0; i < count; ++i) {
            ipod::PlaylistEntryValues entry; entry.track_id = static_cast<std::uint32_t>(i + 1);
            entry.position = static_cast<std::uint32_t>(row.entries.size());
            row.entries.push_back(ipod::read_record(ipod::write_playlist_entry(entry)));
        }
        const auto bytes = ipod::write_record(row);
        podcasts.insert(podcasts.end(), bytes.begin(), bytes.end());
        auto podcast_ds = header("mhsd", 16); put(podcast_ds, 12, 3);
        podcast_ds.insert(podcast_ds.end(), podcasts.begin(), podcasts.end());
        put(podcast_ds, 8, static_cast<std::uint32_t>(podcast_ds.size()));
        root.insert(root.end(), podcast_ds.begin(), podcast_ds.end());
    }
    put(root, 8, static_cast<std::uint32_t>(root.size()));
    return root;
}

// build_sync_playlist_commit of sync_playlist_commit.cpp: a plan's removals,
// edits and additions land in one draft while masters and unrelated rows keep
// their bytes. Mirrors _apply_playlist_commit_actions (sync_executor.py:1820).
void commit_checks() {
    // --- removal and addition in dataset 2 --------------------------------
    const auto database = ipod::read_database(playlist_database(3));
    SyncPlaylistPlan plan;
    DevicePlaylistFacts gone;
    gone.playlistId = 900; gone.datasetType = 2; gone.title = "Road Trip";
    gone.trackIds = {1, 2};
    plan.toRemove.push_back(gone);
    PlannedPlaylist fresh;
    fresh.isNew = true;
    fresh.playlistId = 0xabcd0000ef01ULL;
    fresh.title = "New Mix";
    fresh.sourcePath = "c:\\music\\new mix.m3u";
    fresh.totalEntries = 2;
    fresh.items = {{"c:\\music\\a.mp3", 2}, {"c:\\music\\b.mp3", 3}};
    plan.toAdd.push_back(fresh);

    SyncPlaylistCommitInput input;
    input.database = &database;
    input.plan = &plan;
    input.databaseId = 3000;
    input.timestampUnix = 1700000000;
    const auto draft = build_sync_playlist_commit(input);
    require(draft.has_value(), "a plan with a removal and an addition must commit");
    require(draft->removed == std::vector<std::uint64_t>{900}, "the removed row is reported");
    require(draft->added == std::vector<std::uint64_t>{fresh.playlistId},
            "the added row is reported");
    require(draft->edited.empty(), "nothing was edited");
    require(draft->skipped == 0, "nothing was skipped");

    const auto rebuilt = ipod::read_database(draft->database);
    require(playlist_by_id(rebuilt, 900) == nullptr, "the removed playlist is gone");
    const auto* added = playlist_by_id(rebuilt, fresh.playlistId);
    require(added != nullptr, "the added playlist exists");
    require_equal(title_of(*added), "New Mix", "the added playlist keeps its title");
    require(entry_ids(rebuilt, *added) == std::vector<std::uint32_t>{2, 3},
            "the added membership keeps the plan order");
    const auto* master = playlist_by_id(rebuilt, 1);
    require(master != nullptr, "the master playlist survives");
    require(entry_ids(rebuilt, *master) == std::vector<std::uint32_t>{1, 2, 3},
            "the master stays untouched");

    // --- edit of an existing row ------------------------------------------
    SyncPlaylistPlan edit;
    PlannedPlaylist changed;
    changed.isNew = false;
    changed.playlistId = 900;
    changed.title = "Road Trip";
    changed.items = {{"c:\\music\\a.mp3", 1}, {"c:\\music\\c.mp3", 3}};
    edit.toEdit.push_back(changed);
    SyncPlaylistCommitInput editInput = input;
    editInput.plan = &edit;
    const auto edited = build_sync_playlist_commit(editInput);
    require(edited.has_value(), "an edit must commit");
    require(edited->edited == std::vector<std::uint64_t>{900}, "the edited row is reported");
    require(edited->added.empty() && edited->removed.empty(), "an edit adds and removes nothing");
    const auto editedDb = ipod::read_database(edited->database);
    const auto* editedRow = playlist_by_id(editedDb, 900);
    require(editedRow != nullptr, "the edited row survives");
    require(entry_ids(editedDb, *editedRow) == std::vector<std::uint32_t>{1, 3},
            "the edited membership changed");
    require_equal(title_of(*editedRow), "Road Trip", "the title survives the edit");

    // --- nothing to do ----------------------------------------------------
    SyncPlaylistPlan emptyPlan;
    SyncPlaylistCommitInput emptyInput = input;
    emptyInput.plan = &emptyPlan;
    require(!build_sync_playlist_commit(emptyInput).has_value(),
            "an empty plan commits nothing");

    // A master is never authorized by a plan row, so nothing changes.
    SyncPlaylistPlan masterOnly;
    DevicePlaylistFacts masterRow = gone;
    masterRow.playlistId = 1; masterRow.master = true;
    masterOnly.toRemove.push_back(masterRow);
    SyncPlaylistCommitInput masterInput = input;
    masterInput.plan = &masterOnly;
    require(!build_sync_playlist_commit(masterInput).has_value(),
            "removing a master produces no draft");

    // An edit whose row vanished must not author a replacement row.
    SyncPlaylistPlan vanished;
    PlannedPlaylist ghost = changed;
    ghost.playlistId = 1234;
    vanished.toEdit.push_back(ghost);
    SyncPlaylistCommitInput ghostInput = input;
    ghostInput.plan = &vanished;
    require(!build_sync_playlist_commit(ghostInput).has_value(),
            "a vanished edit target produces no draft");

    // An addition whose tracks all lack a device id is reported, not authored.
    SyncPlaylistPlan unusable;
    PlannedPlaylist pendingOnly = fresh;
    pendingOnly.items = {{"c:\\music\\x.mp3", 0}};
    unusable.toAdd.push_back(pendingOnly);
    SyncPlaylistCommitInput pendingInput = input;
    pendingInput.plan = &unusable;
    require(!build_sync_playlist_commit(pendingInput).has_value(),
            "an addition without device tracks produces no draft");

    // --- dataset-3 mirror -------------------------------------------------
    const auto mirroredDb = ipod::read_database(playlist_database(3, true));
    SyncPlaylistPlan mirrorPlan;
    PlannedPlaylist mirrorRow;
    mirrorRow.isNew = true;
    mirrorRow.playlistId = 0xabcd0000ef02ULL;
    mirrorRow.title = "Mirror Mix";
    mirrorRow.items = {{"c:\\music\\a.mp3", 1}};
    mirrorPlan.toAdd.push_back(mirrorRow);
    SyncPlaylistCommitInput mirrorInput;
    mirrorInput.database = &mirroredDb;
    mirrorInput.plan = &mirrorPlan;
    mirrorInput.mirrorIntoDataset3 = true;
    mirrorInput.databaseId = 3000;
    mirrorInput.timestampUnix = 1700000000;
    const auto mirrorDraft = build_sync_playlist_commit(mirrorInput);
    require(mirrorDraft.has_value(), "the mirrored plan commits");
    const auto mirrored = ipod::read_database(mirrorDraft->database);
    std::vector<std::uint32_t> mirroredDatasets;
    for (const auto& row : mirrored.playlists) {
        const auto value = mirrored.field(row.record.chunk, "playlist_id");
        if (value && std::holds_alternative<std::uint64_t>(*value) &&
            std::get<std::uint64_t>(*value) == mirrorRow.playlistId)
            mirroredDatasets.push_back(row.dataset_type);
    }
    require(mirroredDatasets == std::vector<std::uint32_t>{2, 3},
            "the mirrored playlist exists in dataset 2 and 3");
    require(mirrorDraft->added == std::vector<std::uint64_t>{mirrorRow.playlistId},
            "A mirrored playlist is counted more than once in the result");
}

// The scan reports its two steps to a progress sink and stops on request
// (planning_stages.py:159-205 reports the same steps to its panel).
void progress_checks() {
    TempFolder folder;
    const auto root = folder.path;
    write_file(root / "a.mp3", "audio-a");
    write_file(root / "b.m4a", "audio-b");
    write_file(root / "one.m3u", "a.mp3\nb.m4a\n");
    write_file(root / "two.m3u", "a.mp3\n");

    MediaFolderEntry entry;
    entry.directory = QString::fromStdString(utf8_of(root));
    entry.recurse = true;
    entry.mediaTypes = {QStringLiteral("playlists")};

    std::size_t scan_calls = 0, entry_calls = 0, scan_total = 0, entry_total = 0, last_entry = 0;
    const auto discovered = discover_sync_playlist_files(
        {entry}, false, {},
        [&](std::string_view stage, std::size_t done, std::size_t total) {
            if (stage == "scan") {
                ++scan_calls;
                scan_total = total;
                return;
            }
            ++entry_calls;
            entry_total = total;
            last_entry = done;
        });
    require_equal(discovered.playlists.size(), 2ULL, "the progress fixture has two playlists");
    require_equal(scan_calls, 2ULL, "every playlist file is reported once");
    require_equal(scan_total, 2ULL, "the scan total is the file count");
    require_equal(entry_calls, 3ULL, "every entry is reported once");
    require_equal(entry_total, 3ULL, "the entry total is added up before resolving");
    require_equal(last_entry, 3ULL, "the last entry reaches the total");

    // A cancelled scan keeps what it has and says so.
    std::stop_source stop;
    std::size_t calls = 0;
    const auto cancelled = discover_sync_playlist_files(
        {entry}, false, stop.get_token(),
        [&stop, &calls](std::string_view, std::size_t, std::size_t) {
            if (++calls == 1) stop.request_stop();
        });
    require(cancelled.incomplete, "a cancelled scan is marked incomplete");
    require(cancelled.playlists.empty(), "a cancelled scan keeps no parsed playlist");
}

} // namespace

int main() {
    try {
        blake2b_checks();
        title_checks();
        identity_checks();
        extension_checks();
        discovery_checks();
        progress_checks();
        planner_checks();
        commit_checks();
        std::cout << "Validated playlist-file sync: BLAKE2b vectors, managed ids, title "
                     "derivation, folder scan with its progress steps, add/edit/remove "
                     "planning and the database commit draft\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

