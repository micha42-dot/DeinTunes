// SPDX-License-Identifier: MIT
#pragma once
#include "record_codec.hpp"
#include "metadata.hpp"
#include "database_rewrite.hpp"
#include <stop_token>

namespace deintunes::ipod {
enum class LibrarySort : std::uint32_t {
    title = 3, album = 4, artist = 5, genre = 7, composer = 18,
    show = 29, season = 30, episode = 31, album_artist = 35
};
struct LibraryIndexTrack {
    std::string title, album, artist, genre, composer, album_artist, show_name;
    std::string sort_name, sort_album, sort_artist, sort_composer, sort_album_artist, sort_show;
    std::uint32_t track_number = 0, disc_number = 0, season_number = 0, episode_number = 0;
};
struct LibraryTextKey {
    std::u32string sort_key;
    std::uint16_t jump_letter;
};
// Pinned Unicode 15 behavior: strip leading English articles, NFKD, casefold.
// Jump letters follow the unnormalized input, as in the retained Python writer.
LibraryTextKey make_library_text_key(std::string_view utf8);
struct LibraryJump { std::uint16_t letter; std::uint32_t start, count; };
struct LibraryIndex {
    LibrarySort sort;
    std::vector<std::uint32_t> positions; // Original MHLT positions, NOT track IDs
    std::vector<LibraryJump> jumps;
};
struct LibraryIndexOptions { bool include_video = false, include_album_artist = false; };
// Bulk operations accept cooperative cancellation. A requested stop raises
// DatabaseErrorCode::cancelled and leaves input snapshots unchanged.
LibraryIndex build_library_index(std::span<const LibraryIndexTrack> tracks, LibrarySort sort, std::stop_token stop = {});
std::vector<std::uint8_t> write_library_index52(const LibraryIndex& index);
std::vector<std::uint8_t> write_library_index53(const LibraryIndex& index);
// Canonical MHOD 52/53 pairs. Prepare/intern text keys once for all categories.
std::vector<std::vector<std::uint8_t>> write_library_indices(std::span<const LibraryIndexTrack> tracks,
                                                           LibraryIndexOptions options = {}, std::stop_token stop = {});
// Preserve known sorts, optional jump tables, extended headers and trailers.
// A validated jump table alone gets a matching permutation. Unknown categories
// are dropped. Duplicate tables and invalid jump ranges or padding are rejected.
// Track count must match master entries. Input is unchanged, including on error.
// When membership grew/shrank, provide the actual OLD index track count to
// validate preserved templates before generating their new rows.
RecordDocument rebuild_master_library_indices(const RecordDocument& master,
                                              std::span<const LibraryIndexTrack> tracks,
                                              LibraryIndexOptions options = {}, std::stop_token stop = {},
                                              std::optional<std::size_t> source_index_track_count = {});
std::vector<LibraryIndexTrack> library_tracks_from_database(const DatabaseContent& database, std::stop_token stop = {});
// Rebuild ONLY the primary (dataset 2) master indices using parsed track data.
// Requires unambiguous master identity and exact track-ID membership. Other
// playlists/datasets stay untouched. The result remains an unsigned draft;
// smart/artwork dependencies and device activation are separate work.
DatabaseRecordRewrite rebuild_primary_library_indices(const DatabaseContent& database,
                                                       LibraryIndexOptions options = {}, std::stop_token stop = {});
} // namespace deintunes::ipod
