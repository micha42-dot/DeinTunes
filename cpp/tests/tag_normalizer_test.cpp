// SPDX-License-Identifier: MIT
// iPod library tag normalization: the text-cleanup rule, the field mapping to
// MHOD types, the device profile and the suggestion rules of
// gui/widgets/ipodTagNormalizer.py (compilation, featured artists, album artist
// unification, unique album titles and sort consistency).
#include "deintunes/ipod/metadata.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include "tag_normalizer.hpp"
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop::qt;
namespace ipod = deintunes::ipod;

namespace {

using Bytes = std::vector<std::uint8_t>;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void require_equal(const std::string& actual, const std::string& expected, const char* message) {
    if (actual != expected)
        throw std::runtime_error(std::string(message) + ": got \"" + actual + "\", expected \"" + expected + "\"");
}

void require_equal(std::uint32_t actual, std::uint32_t expected, const char* message) {
    if (actual != expected)
        throw std::runtime_error(std::string(message) + ": got " + std::to_string(actual) + ", expected " +
                                 std::to_string(expected));
}

void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (i * 8));
}

Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size);
    std::copy_n(magic, 4, bytes.begin());
    put(bytes, 4, static_cast<std::uint32_t>(size));
    return bytes;
}

// A minimal database with one track list. Each track carries the given metadata
// objects plus the mandatory identity fields the reader expects.
struct TrackSpec {
    std::uint32_t id = 0;
    bool compilation_flag = false;
    std::vector<Bytes> metadata;
};

Bytes scan_database(const std::vector<TrackSpec>& specs) {
    auto root = header("mhbd", 244);
    put(root, 12, 1);
    put(root, 16, 79);
    put(root, 20, 2);
    put(root, 36, 4242);
    put(root, 40, 0);
    auto tracks = header("mhlt", 12);
    put(tracks, 8, static_cast<std::uint32_t>(specs.size()));
    for (const auto& spec : specs) {
        ipod::RecordDocument row;
        row.header = header("mhit", 212);
        ipod::set_record_unsigned(row, "track_id", spec.id);
        ipod::set_record_unsigned(row, "db_track_id", 0xfedcba9800000000ULL + spec.id);
        ipod::set_record_unsigned(row, "length", 1000);
        ipod::set_record_unsigned(row, "media_type", 1);
        if (spec.compilation_flag) ipod::set_record_unsigned(row, "compilation_flag", 1);
        row.metadata = spec.metadata;
        row.metadata.push_back(ipod::write_mhod_text(
            2, ":iPod_Control:Music:F00:Track " + std::to_string(spec.id) + ".mp3"));
        const auto bytes = ipod::write_record(row);
        tracks.insert(tracks.end(), bytes.begin(), bytes.end());
    }
    auto track_ds = header("mhsd", 16);
    put(track_ds, 12, 1);
    track_ds.insert(track_ds.end(), tracks.begin(), tracks.end());
    put(track_ds, 8, static_cast<std::uint32_t>(track_ds.size()));
    auto lists = header("mhlp", 12);
    put(lists, 8, 0);
    auto playlist_ds = header("mhsd", 16);
    put(playlist_ds, 12, 2);
    playlist_ds.insert(playlist_ds.end(), lists.begin(), lists.end());
    put(playlist_ds, 8, static_cast<std::uint32_t>(playlist_ds.size()));
    root.insert(root.end(), track_ds.begin(), track_ds.end());
    root.insert(root.end(), playlist_ds.begin(), playlist_ds.end());
    put(root, 8, static_cast<std::uint32_t>(root.size()));
    return root;
}

// Builds one scan track without touching a database; the tests of the rules only
// need the scanned field strings.
TagScanTrack track_of(std::string title, std::string artist, std::string album) {
    TagScanTrack track;
    track.title = std::move(title);
    track.artist = std::move(artist);
    track.album = std::move(album);
    return track;
}

TagProfile legacy_profile() {
    TagProfile profile;
    profile.label = "iPod Classic";
    profile.supports_album_artist_reliably = false;
    return profile;
}

const TagChanges* changes_at(const TagFixSuggestion& suggestion, std::size_t index) {
    const auto found = suggestion.changes_by_index.find(index);
    return found == suggestion.changes_by_index.end() ? nullptr : &found->second;
}

std::string change_text(const TagFixSuggestion& suggestion, std::size_t index, TagField field) {
    const auto* changes = changes_at(suggestion, index);
    if (!changes) return {};
    const auto found = changes->text.find(field);
    return found == changes->text.end() ? std::string{} : found->second;
}

} // namespace

namespace {

// _clean_text: control characters vanish, runs of whitespace collapse, the edges
// trim. An absent value stays empty.
void clean_text_checks() {
    require_equal(clean_tag_text(""), "", "an empty value stays empty");
    require_equal(clean_tag_text("  Hello  World  "), "Hello World", "whitespace collapses and trims");
    require_equal(clean_tag_text("A\t\tB\n\nC"), "A B C", "tabs and newlines collapse to one space");
    require_equal(clean_tag_text(std::string("Bell\x07Here")), "BellHere", "control characters are removed");
    require_equal(clean_tag_text("  \x01  "), "", "control-only values clean to empty");
    require_equal(clean_tag_text("Sigur R\u00f3s"), "Sigur R\u00f3s", "Unicode text survives cleaning");
}

// The dictionary keys of the reference and the MHOD types of generated_fields.hpp.
void field_mapping_checks() {
    require_equal(std::string(tag_field_key(TagField::title)), "Title", "title key");
    require_equal(std::string(tag_field_key(TagField::album_artist)), "Album Artist", "album artist key");
    require_equal(std::string(tag_field_key(TagField::sort_show)), "Sort Show", "sort show key");
    require_equal(std::string(tag_field_key(TagField::compilation_flag)), "compilation_flag",
                  "compilation flag key");
    require_equal(tag_field_mhod_type(TagField::title), 1U, "title MHOD type");
    require_equal(tag_field_mhod_type(TagField::album), 3U, "album MHOD type");
    require_equal(tag_field_mhod_type(TagField::artist), 4U, "artist MHOD type");
    require_equal(tag_field_mhod_type(TagField::composer), 12U, "composer MHOD type");
    require_equal(tag_field_mhod_type(TagField::album_artist), 22U, "album artist MHOD type");
    require_equal(tag_field_mhod_type(TagField::sort_artist), 23U, "sort artist MHOD type");
    require_equal(tag_field_mhod_type(TagField::sort_title), 27U, "sort title MHOD type");
    require_equal(tag_field_mhod_type(TagField::sort_album), 28U, "sort album MHOD type");
    require_equal(tag_field_mhod_type(TagField::sort_album_artist), 29U, "sort album artist MHOD type");
    require_equal(tag_field_mhod_type(TagField::sort_composer), 30U, "sort composer MHOD type");
    require_equal(tag_field_mhod_type(TagField::sort_show), 31U, "sort show MHOD type");
    require_equal(tag_field_mhod_type(TagField::compilation_flag), 0U, "the flag has no MHOD type");
}

// ipod_tag_profile: Cover Flow detection and the reliable album-artist decision.
void profile_checks() {
    const auto classic = ipod_tag_profile("iPod Classic", "6th Generation");
    require(classic.has_cover_flow, "a classic has Cover Flow");
    require(!classic.supports_album_artist_reliably, "a classic groups by Artist");
    require_equal(classic.label, "iPod Classic 6th Generation", "the label joins family and generation");
    require(classic.detail.find("Cover Flow") != std::string::npos, "the classic detail names Cover Flow");

    const auto nano3 = ipod_tag_profile("iPod nano", "3rd Generation");
    require(nano3.has_cover_flow, "a 3rd generation nano has Cover Flow");
    const auto nano7 = ipod_tag_profile("iPod nano", "7th Generation");
    require(!nano7.has_cover_flow, "a 7th generation nano has no Cover Flow");

    const auto touch = ipod_tag_profile("iPod touch", "5th Generation");
    require(touch.supports_album_artist_reliably, "a touch groups by Album Artist");
    require(touch.has_cover_flow, "a touch has Cover Flow");

    const auto sqlite = ipod_tag_profile("iPod nano", "6th Generation", true);
    require(sqlite.supports_album_artist_reliably, "an SQLite device groups by Album Artist");
    require(sqlite.detail.find("SQLite") != std::string::npos, "the SQLite detail is used");

    const auto shuffle = ipod_tag_profile("iPod shuffle", "4th Generation", false, true);
    require(shuffle.is_shuffle, "the shuffle flag survives");
    require(shuffle.detail.find("Shuffle") != std::string::npos, "the shuffle detail is used");

    const auto unknown = ipod_tag_profile("", "");
    require_equal(unknown.label, "Generic iPod", "an empty profile falls back to Generic iPod");
}

bool has_text_change(const TagFixSuggestion& suggestion, std::size_t index, TagField field) {
    const auto* changes = changes_at(suggestion, index);
    return changes && changes->text.find(field) != changes->text.end();
}

// The rules of suggest_ipod_library_tag_fixes over scanned tracks.
void suggestion_checks() {
    // --- text cleanup runs for every profile --------------------------------
    {
        std::vector<TagScanTrack> tracks;
        tracks.push_back(track_of("  Title  ", " Artist ", "Album"));
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require_equal(change_text(suggestion, 0, TagField::title), "Title", "the title is cleaned");
        require_equal(change_text(suggestion, 0, TagField::artist), "Artist", "the artist is cleaned");
    }

    // --- inferred compilation marking ---------------------------------------
    {
        std::vector<TagScanTrack> tracks;
        tracks.push_back(track_of("Song A", "Artist One", "Hits"));
        tracks.push_back(track_of("Song B", "Artist Two", "Hits"));
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require_equal(change_text(suggestion, 0, TagField::album_artist), "Various Artists",
                      "the first track gets a stable album artist");
        require_equal(change_text(suggestion, 1, TagField::album_artist), "Various Artists",
                      "the second track gets a stable album artist");
        require(changes_at(suggestion, 0)->compilation_flag.has_value(),
                "the first track is marked as a compilation");
        require(changes_at(suggestion, 1)->compilation_flag.has_value(),
                "the second track is marked as a compilation");
        require(suggestion.changed_track_count() == 2, "both tracks change");
    }

    // --- no compilation when the album carries an explicit album artist ------
    {
        std::vector<TagScanTrack> tracks;
        auto first = track_of("Song A", "Band Member A", "Live");
        first.album_artist = "The Band";
        auto second = track_of("Song B", "Band Member B", "Live");
        second.album_artist = "The Band";
        tracks.push_back(first);
        tracks.push_back(second);
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require(!changes_at(suggestion, 0)->compilation_flag.has_value(),
                "an explicit album artist suppresses the inferred flag");
    }

    // --- explicit compilation normalization ---------------------------------
    {
        std::vector<TagScanTrack> tracks;
        auto row = track_of("Song A", "Artist One", "Hits");
        row.compilation_flag = true;
        tracks.push_back(row);
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require_equal(change_text(suggestion, 0, TagField::album_artist), "Various Artists",
                      "an already flagged compilation gets the stable album artist");
        require(!changes_at(suggestion, 0)->compilation_flag.has_value(),
                "the flag is already set and stays untouched");
    }

    // --- featured artist cleanup --------------------------------------------
    {
        std::vector<TagScanTrack> tracks;
        auto first = track_of("Song A", "The Band feat. Guest", "Live");
        first.album_artist = "The Band";
        auto second = track_of("Song B", "The Band", "Live");
        second.album_artist = "The Band";
        tracks.push_back(first);
        tracks.push_back(second);
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require_equal(change_text(suggestion, 0, TagField::artist), "The Band",
                      "the featured artist leaves the Artist field");
        require_equal(change_text(suggestion, 0, TagField::title), "Song A (feat. Guest)",
                      "the feature moves into the Title");
        require(!has_text_change(suggestion, 1, TagField::artist),
                "the canonical track keeps its artist");
    }

    // --- featured cleanup leaves an already featured title alone ------------
    {
        std::vector<TagScanTrack> tracks;
        auto row = track_of("Song A (feat. Guest)", "The Band feat. Guest", "Live");
        row.album_artist = "The Band";
        tracks.push_back(row);
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require(!has_text_change(suggestion, 0, TagField::title),
                "a title that already names the feature is not rewritten");
    }

    // --- album artist unification -------------------------------------------
    {
        std::vector<TagScanTrack> tracks;
        auto first = track_of("Song A", "Band Member A", "Live");
        first.album_artist = "The Band";
        auto second = track_of("Song B", "Band Member B", "Live");
        second.album_artist = "The Band";
        tracks.push_back(first);
        tracks.push_back(second);
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require_equal(change_text(suggestion, 0, TagField::artist), "The Band",
                      "the first artist becomes the album artist");
        require_equal(change_text(suggestion, 1, TagField::artist), "The Band",
                      "the second artist becomes the album artist");
    }

    // --- unique album edits for collisions ----------------------------------
    {
        std::vector<TagScanTrack> tracks;
        auto first = track_of("Song A", "Artist One", "Hits");
        first.album_artist = "Artist One";
        auto second = track_of("Song B", "Artist Two", "Hits");
        second.album_artist = "Artist Two";
        tracks.push_back(first);
        tracks.push_back(second);
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require_equal(change_text(suggestion, 0, TagField::album), "Hits (Artist One)",
                      "the first colliding album gains its artist");
        require_equal(change_text(suggestion, 1, TagField::album), "Hits (Artist Two)",
                      "the second colliding album gains its artist");
    }

    // --- sort consistency ---------------------------------------------------
    {
        std::vector<TagScanTrack> tracks;
        auto row = track_of("Song A", "The Beatles", "Abbey Road");
        row.album_artist = "The Beatles";
        tracks.push_back(row);
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require_equal(change_text(suggestion, 0, TagField::sort_artist), "Beatles, The",
                      "the leading article moves behind the comma");
        require_equal(change_text(suggestion, 0, TagField::sort_album_artist), "Beatles, The",
                      "the album artist sort follows the same rule");
    }

    // --- shuffle skips every structural rule --------------------------------
    {
        std::vector<TagScanTrack> tracks;
        tracks.push_back(track_of("  Song A  ", "The Band feat. Guest", "Hits"));
        const auto shuffle = ipod_tag_profile("iPod shuffle", "4th Generation", false, true);
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, shuffle);
        require_equal(change_text(suggestion, 0, TagField::title), "Song A",
                      "text cleanup still runs on a shuffle");
        require(!has_text_change(suggestion, 0, TagField::sort_artist), "no sort edits on a shuffle");
        require(!changes_at(suggestion, 0) || !changes_at(suggestion, 0)->compilation_flag.has_value(),
                "no compilation flag on a shuffle");
    }

    // --- reliable album artist profiles skip the Artist-only rules ----------
    {
        std::vector<TagScanTrack> tracks;
        auto first = track_of("Song A", "Artist One", "Hits");
        first.album_artist = "Artist One";
        auto second = track_of("Song B", "Artist Two", "Hits");
        second.album_artist = "Artist Two";
        tracks.push_back(first);
        tracks.push_back(second);
        const auto touch = ipod_tag_profile("iPod touch", "5th Generation");
        const auto suggestion = suggest_ipod_library_tag_fixes(tracks, touch);
        require(!has_text_change(suggestion, 0, TagField::album),
                "a reliable profile leaves colliding album titles alone");
        require(!has_text_change(suggestion, 0, TagField::album_artist),
                "a reliable profile leaves the album artist alone");
    }

    // --- warnings follow the profile ----------------------------------------
    {
        std::vector<TagScanTrack> tracks;
        tracks.push_back(track_of("Song A", "Artist", "Album"));
        const auto legacy = suggest_ipod_library_tag_fixes(tracks, legacy_profile());
        require(!legacy.warnings.empty(), "a legacy profile warns about the grouping field");
        const auto classic =
            suggest_ipod_library_tag_fixes(tracks, ipod_tag_profile("iPod Classic", "6th Generation"));
        require(classic.warnings.size() == 2, "a Cover Flow profile warns twice");
        const auto touch =
            suggest_ipod_library_tag_fixes(tracks, ipod_tag_profile("iPod touch", "5th Generation"));
        require(touch.warnings.size() == 1, "a touch only warns about Cover Flow");
    }
}

// read_tag_scan_tracks: the 12 scanned fields of every track in source order.
void scan_checks() {
    std::vector<TrackSpec> specs;
    {
        TrackSpec spec;
        spec.id = 1;
        spec.metadata = {ipod::write_mhod_text(1, "Title One"), ipod::write_mhod_text(4, "Artist One"),
                         ipod::write_mhod_text(3, "Album One"), ipod::write_mhod_text(22, "Album Artist One"),
                         ipod::write_mhod_text(12, "Composer One"), ipod::write_mhod_text(23, "Sort Artist One"),
                         ipod::write_mhod_text(27, "Sort Title One"), ipod::write_mhod_text(28, "Sort Album One"),
                         ipod::write_mhod_text(29, "Sort Album Artist One"),
                         ipod::write_mhod_text(30, "Sort Composer One"),
                         ipod::write_mhod_text(31, "Sort Show One")};
        specs.push_back(spec);
    }
    {
        TrackSpec spec;
        spec.id = 2;
        spec.compilation_flag = true;
        spec.metadata = {ipod::write_mhod_text(1, "Title Two"), ipod::write_mhod_text(4, "Artist Two"),
                         ipod::write_mhod_text(3, "Album Two")};
        specs.push_back(spec);
    }
    const auto database = ipod::read_database(scan_database(specs));
    const auto scanned = read_tag_scan_tracks(database);
    require(scanned.size() == 2, "both tracks are scanned");
    require_equal(scanned[0].title, "Title One", "title of the first track");
    require_equal(scanned[0].artist, "Artist One", "artist of the first track");
    require_equal(scanned[0].album, "Album One", "album of the first track");
    require_equal(scanned[0].album_artist, "Album Artist One", "album artist of the first track");
    require_equal(scanned[0].composer, "Composer One", "composer of the first track");
    require_equal(scanned[0].sort_artist, "Sort Artist One", "sort artist of the first track");
    require_equal(scanned[0].sort_title, "Sort Title One", "sort title of the first track");
    require_equal(scanned[0].sort_album, "Sort Album One", "sort album of the first track");
    require_equal(scanned[0].sort_album_artist, "Sort Album Artist One",
                  "sort album artist of the first track");
    require_equal(scanned[0].sort_composer, "Sort Composer One", "sort composer of the first track");
    require_equal(scanned[0].sort_show, "Sort Show One", "sort show of the first track");
    require(!scanned[0].compilation_flag, "the first track is not a compilation");
    require_equal(scanned[1].title, "Title Two", "title of the second track");
    require_equal(scanned[1].album_artist, "", "an absent album artist stays empty");
    require(scanned[1].compilation_flag, "the second track carries the compilation flag");

    // Two objects of one type are ambiguous and stay empty instead of guessing.
    std::vector<TrackSpec> ambiguous;
    {
        TrackSpec spec;
        spec.id = 3;
        spec.metadata = {ipod::write_mhod_text(1, "First Title"), ipod::write_mhod_text(1, "Second Title"),
                         ipod::write_mhod_text(4, "Artist")};
        ambiguous.push_back(spec);
    }
    const auto ambiguous_database = ipod::read_database(scan_database(ambiguous));
    const auto ambiguous_scanned = read_tag_scan_tracks(ambiguous_database);
    require_equal(ambiguous_scanned[0].title, "", "two title objects are ambiguous and stay empty");
    require_equal(ambiguous_scanned[0].artist, "Artist", "the unambiguous field is still read");
}

// apply_ipod_tag_fixes: the draft writes the cleaned text back into the record.
void apply_checks() {
    std::vector<TrackSpec> specs;
    {
        TrackSpec spec;
        spec.id = 1;
        spec.metadata = {ipod::write_mhod_text(1, "  Clean Me  "), ipod::write_mhod_text(4, "Artist")};
        specs.push_back(spec);
    }
    {
        TrackSpec spec;
        spec.id = 2;
        spec.metadata = {ipod::write_mhod_text(1, "Kept"), ipod::write_mhod_text(4, "Other")};
        specs.push_back(spec);
    }
    const auto source = scan_database(specs);
    const auto database = ipod::read_database(source);
    const auto scanned = read_tag_scan_tracks(database);
    const auto suggestion = suggest_ipod_library_tag_fixes(scanned, legacy_profile());
    require(suggestion.changed_track_count() >= 1, "the dirty track must produce an edit");
    const auto applied = apply_ipod_tag_fixes(database, scanned, suggestion);
    require(applied.rewritten_records == suggestion.changed_track_count(),
            "every changed track is rewritten");
    require(applied.draft.content_changed, "the draft reports its change");
    require(applied.draft.bytes != source, "the draft differs from the source");
    const auto draft = ipod::read_database(applied.draft.bytes);
    const auto rescanned = read_tag_scan_tracks(draft);
    require_equal(rescanned[0].title, "Clean Me", "the title is written back");
    require_equal(rescanned[0].artist, "Artist", "an unchanged field stays");

    // An empty suggestion rewrites nothing.
    const auto clean = apply_ipod_tag_fixes(database, scanned, TagFixSuggestion{});
    require(!clean.draft.content_changed && clean.rewritten_records == 0,
            "an empty suggestion rewrites nothing");
}

} // namespace

int main() {
    try {
        clean_text_checks();
        field_mapping_checks();
        profile_checks();
        suggestion_checks();
        scan_checks();
        apply_checks();
        std::cout << "Validated iPod tag normalization: text cleanup, field mapping, device profiles, "
                     "compilation/featured/album-artist rules, the database scan and the commit draft\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
