// SPDX-License-Identifier: MIT
// The editable fields of one track: the reference's field list, its values and
// one database draft per edit (gui/widgets/trackEditorDialog.py:104-143, :946-983).
#include "track_editor.hpp"
#include "track_field_help.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <array>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop::qt;
namespace ipod = deintunes::ipod;

namespace {

using Bytes = std::vector<std::uint8_t>;

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index)
        bytes.at(at + index) = static_cast<std::uint8_t>(value >> (index * 8));
}

Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size, 0);
    for (unsigned index = 0; index < 4; ++index)
        bytes[index] = static_cast<std::uint8_t>(magic[index]);
    put(bytes, 4, static_cast<std::uint32_t>(size));
    return bytes;
}

// One track with the fields the editor is expected to find. `extra_mhod` is an
// optional further object, used by the chapter timeline check.
Bytes fixture(Bytes extra_mhod = {}) {
    ipod::RecordDocument row;
    row.header = header("mhit", 212);
    ipod::set_record_unsigned(row, "track_id", 7);
    ipod::set_record_unsigned(row, "year", 2001);
    ipod::set_record_unsigned(row, "rating", 60);
    ipod::set_record_unsigned(row, "compilation_flag", 1);
    ipod::set_record_signed(row, "volume", -100);
    row.metadata = {ipod::write_mhod_text(1, "Song A"), ipod::write_mhod_text(4, "Artist A"),
                    ipod::write_mhod_text(3, "Album A"), ipod::write_mhod_text(8, "a comment"),
                    ipod::write_mhod_text(2, ":iPod_Control:Music:F00:Track 7.mp3")};
    if (!extra_mhod.empty()) row.metadata.push_back(extra_mhod);
    const auto track = ipod::write_record(row);

    auto tracks = header("mhlt", 12);
    put(tracks, 8, 1);
    tracks.insert(tracks.end(), track.begin(), track.end());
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

    auto root = header("mhbd", 244);
    put(root, 12, 1);
    put(root, 16, 79);
    put(root, 20, 2);
    put(root, 36, 4242);
    put(root, 40, 0);
    root.insert(root.end(), track_ds.begin(), track_ds.end());
    root.insert(root.end(), playlist_ds.begin(), playlist_ds.end());
    put(root, 8, static_cast<std::uint32_t>(root.size()));
    return root;
}

const TrackFieldSpec* spec_of(const std::vector<TrackFieldSpec>& specs, const QString& key) {
    for (const auto& spec : specs)
        if (spec.key == key) return &spec;
    return nullptr;
}

QString value_of(const std::vector<TrackFieldValue>& values, const QString& key) {
    for (const auto& value : values)
        if (value.key == key) return value.text;
    return QStringLiteral("<missing>");
}

} // namespace
namespace {

void checks() {
    const auto database = ipod::read_database(fixture());
    require(database.tracks.size() == 1, "the fixture has one track");

    // ── The field list: string fields first, then the record's header fields. ──
    const auto specs = track_field_specs(database, 0);
    require(!specs.empty() && specs[0].key == "Title", "the list starts with the title");
    require(specs[0].mhod_type && *specs[0].mhod_type == 1, "the title is an MHOD field");
    require(specs[0].group == "Metadata", "the title belongs to the metadata group");
    const auto* location = spec_of(specs, "Location");
    require(location && location->mhod_type && *location->mhod_type == 2, "the location is listed");
    require(!location->editable, "the location stays read-only");
    const auto* compilation = spec_of(specs, "compilation_flag");
    require(compilation && compilation->kind == TrackFieldKind::flag, "a flag is a switch");
    require(compilation->editable, "a flag is editable");
    require(compilation->label == QStringLiteral("Compilation Flag"),
            "a label is humanized, got: " + compilation->label.toStdString());
    const auto* track_id = spec_of(specs, "track_id");
    require(track_id && !track_id->editable, "the identity stays read-only");
    require(track_id->kind == TrackFieldKind::number, "an identity is a number");
    require(track_id->label == QStringLiteral("Track ID"),
            "an acronym is spelled out, got: " + track_id->label.toStdString());
    const auto* filetype = spec_of(specs, "filetype");
    require(filetype && filetype->label == QStringLiteral("File Format"),
            "a label override wins, got: "
                + (filetype ? filetype->label.toStdString() : std::string("<missing>")));
    const auto* volume = spec_of(specs, "volume");
    require(volume && volume->editable, "the volume is editable");
    require(volume->group == QStringLiteral("Playback"), "the volume belongs to playback");
    // "filetype" is a string field and a header field: the string entry wins.
    std::size_t filetype_count = 0;
    for (const auto& spec : specs)
        if (spec.key == QStringLiteral("filetype")) ++filetype_count;
    require(filetype_count == 1, "a duplicated name keeps one entry");

    // ── The current values. ──
    const auto values = read_track_fields(database, 0);
    require(value_of(values, "Title") == QStringLiteral("Song A"), "the title is read");
    require(value_of(values, "Artist") == QStringLiteral("Artist A"), "the artist is read");
    require(value_of(values, "Comment") == QStringLiteral("a comment"), "the comment is read");
    require(value_of(values, "year") == QStringLiteral("2001"), "the year is read");
    require(value_of(values, "compilation_flag") == QStringLiteral("1"), "the flag is read");
    require(value_of(values, "volume") == QStringLiteral("-100"), "a signed value is read");

    // ── One edit, one draft; the source stays untouched. ──
    const auto draft = apply_track_fields(database, 0,
                                          {{QStringLiteral("Title"), QStringLiteral("Song B")},
                                           {QStringLiteral("Album"), QStringLiteral("Album B")}});
    require(draft.content_changed, "the edit changes the database");
    require(draft.changed_fields == 2, "both fields are counted");
    require(draft.warnings.empty(), "a valid edit warns about nothing");
    const auto edited = ipod::read_database(draft.bytes);
    require(value_of(read_track_fields(edited, 0), "Title") == QStringLiteral("Song B"),
            "the title is written");
    require(value_of(read_track_fields(edited, 0), "Artist") == QStringLiteral("Artist A"),
            "the artist stays");
    require(value_of(read_track_fields(database, 0), "Title") == QStringLiteral("Song A"),
            "the source database stays untouched");
}

void more_checks() {
    const auto database = ipod::read_database(fixture());

    // ── Header fields follow their own setter, signed values too. ──
    const auto numbers = apply_track_fields(
        database, 0, {{QStringLiteral("year"), QStringLiteral("2002")},
                      {QStringLiteral("compilation_flag"), QStringLiteral("0")},
                      {QStringLiteral("volume"), QStringLiteral("-200")}});
    require(numbers.changed_fields == 3, "all three numbers are written");
    const auto numbered = read_track_fields(ipod::read_database(numbers.bytes), 0);
    require(value_of(numbered, "year") == QStringLiteral("2002"), "the year is written");
    require(value_of(numbered, "compilation_flag") == QStringLiteral("0"), "the flag is written");
    require(value_of(numbered, "volume") == QStringLiteral("-200"), "a signed value is written");

    // ── Emptying a string field removes its MHOD. ──
    const auto cleared =
        apply_track_fields(database, 0, {{QStringLiteral("Comment"), QString()}});
    require(cleared.changed_fields == 1, "the cleared comment is counted");
    const auto without = read_track_fields(ipod::read_database(cleared.bytes), 0);
    require(value_of(without, "Comment").isEmpty(), "the comment is gone");
    require(value_of(without, "Title") == QStringLiteral("Song A"), "the title survives");

    // ── Unknown, read-only and unchanged values cost nothing. ──
    const auto unknown =
        apply_track_fields(database, 0, {{QStringLiteral("Nonsense"), QStringLiteral("x")}});
    require(!unknown.warnings.empty(), "an unknown field is reported");
    require(!unknown.content_changed && unknown.changed_fields == 0,
            "an unknown field writes nothing");
    const auto readonly =
        apply_track_fields(database, 0, {{QStringLiteral("track_id"), QStringLiteral("9")}});
    require(!readonly.warnings.empty(), "a read-only field is reported");
    require(!readonly.content_changed, "a read-only field writes nothing");
    const auto same =
        apply_track_fields(database, 0, {{QStringLiteral("Title"), QStringLiteral("Song A")}});
    require(!same.content_changed && same.changed_fields == 0,
            "an unchanged value writes nothing");

    // ── A file-tag write hands the new file size to the same draft. ──
    TrackEditOptions options;
    options.media_size = 4242;
    const auto sized = apply_track_fields(
        database, 0, {{QStringLiteral("Title"), QStringLiteral("Song C")}}, options);
    require(sized.media_size_updated, "the draft reports the size update");
    require(sized.changed_fields == 1, "the title is still counted");
    require(value_of(read_track_fields(ipod::read_database(sized.bytes), 0), "size") ==
                QStringLiteral("4242"),
            "the size is written");
    const auto only_size = apply_track_fields(database, 0, {}, options);
    require(only_size.content_changed, "a size update alone changes the database");
    require(only_size.changed_fields == 0, "a size update is not a field edit");
}

void chapter_checks() {
    // The timeline the fixture carries, and the one the editor writes back.
    const std::vector<ipod::Chapter> original{{0, "Intro"}, {62500, "Kapitel Zwei"}};
    const std::array<std::uint32_t, 3> preamble{7, 8, 9};
    const auto mhod = ipod::write_chapter_data(std::span<const ipod::Chapter>(original), preamble);
    const auto database = ipod::read_database(fixture(mhod));

    const auto chapters = read_track_chapters(database, 0);
    require(chapters.size() == 2, "the fixture's timeline has two chapters");
    require(chapters[0].start_ms == 0 && chapters[0].title == "Intro",
            "the first chapter was not read");
    require(chapters[1].start_ms == 62500 && chapters[1].title == "Kapitel Zwei",
            "the second chapter was not read");

    const auto specs = track_field_specs(database, 0);
    const auto* spec = spec_of(specs, "chapter_data");
    require(spec != nullptr, "a track with a timeline must list it");
    require(spec->kind == TrackFieldKind::chapters && spec->editable,
            "the timeline must be an editable chapter row");
    require(spec->group == "Chapters", "the timeline belongs to the chapters group");
    require(!spec->mhod_type.has_value(), "the timeline has no MHOD type of its own");

    // A text value for the timeline is refused: it is a list, not a string.
    const auto refused = apply_track_fields(database, 0, {{QStringLiteral("chapter_data"),
                                                           QStringLiteral("0:00 Intro")}});
    require(!refused.content_changed && !refused.warnings.empty(),
            "a text edit of the timeline must be refused");

    // An unchanged list is no change at all.
    TrackEditOptions same_options;
    same_options.chapters = original;
    require(!apply_track_fields(database, 0, {}, same_options).content_changed,
            "an unchanged timeline must not rewrite the database");

    const std::vector<ipod::Chapter> edited{{0, "Auftakt"}, {30000, "Mitte"}, {61000, "Ende"}};
    TrackEditOptions options;
    options.chapters = edited;
    const auto applied = apply_track_fields(database, 0, {}, options);
    require(applied.content_changed && applied.changed_fields == 1,
            "the timeline edit did not change the database");
    const auto after = ipod::read_database(applied.bytes);
    const auto written = read_track_chapters(after, 0);
    require(written.size() == 3, "the written timeline has three chapters");
    require(written[1].start_ms == 30000 && written[1].title == "Mitte",
            "the written chapter is wrong");
    // The preamble of the timeline that was there survives the edit.
    bool found = false;
    for (const auto& object : after.tracks[0].metadata) {
        if (!object.type || *object.type != 17u) continue;
        found = true;
        const auto document = ipod::read_chapter_data(
            after.bytes({object.chunk.offset, object.chunk.total_length}));
        require(document.preamble == preamble, "the timeline preamble was lost");
    }
    require(found, "the timeline MHOD is gone");

    // An empty list removes the timeline entirely.
    TrackEditOptions cleared;
    cleared.chapters = std::vector<ipod::Chapter>{};
    const auto emptied = apply_track_fields(database, 0, {}, cleared);
    require(emptied.content_changed, "clearing the timeline must change the database");
    require(read_track_chapters(ipod::read_database(emptied.bytes), 0).empty(),
            "the timeline was not removed");
    require(spec_of(track_field_specs(ipod::read_database(emptied.bytes), 0), "chapter_data") ==
                nullptr,
            "a track without a timeline must not list one");
    std::cout << "chapters ok\n";
}

void chapter_time_text() {
    // _format_chapter_time_for_editor.
    require(format_chapter_time(0) == QStringLiteral("0:00"), "0 ms is 0:00");
    require(format_chapter_time(62500) == QStringLiteral("1:02.5"), "62.5 s is 1:02.5");
    require(format_chapter_time(83500) == QStringLiteral("1:23.5"), "83.5 s is 1:23.5");
    require(format_chapter_time(3723500) == QStringLiteral("1:02:03.5"),
            "an hour keeps its hours");
    require(format_chapter_time(60000) == QStringLiteral("1:00"), "a whole minute has no fraction");
    // _parse_chapter_time_text in both directions.
    require(parse_chapter_time(QStringLiteral("0:00")) == 0u, "0:00 parses to zero");
    require(parse_chapter_time(QStringLiteral("1:23.5")) == 83500u, "m:ss.f parses");
    require(parse_chapter_time(QStringLiteral("1:02:03.500")) == 3723500u, "h:mm:ss.fff parses");
    require(parse_chapter_time(QStringLiteral("83s")) == 83000u, "seconds parse");
    require(parse_chapter_time(QStringLiteral("62500")) == 62500u, "bare milliseconds parse");
    require(parse_chapter_time(QStringLiteral("62500ms")) == 62500u, "milliseconds parse");
    require(parse_chapter_time(QStringLiteral("0x1000")) == 4096u, "hexadecimal parses");
    QString error;
    require(!parse_chapter_time(QStringLiteral("1:60"), &error) && !error.isEmpty(),
            "a minute above 59 must be refused");
    require(!parse_chapter_time(QStringLiteral("-5"), &error), "a negative start is refused");
    require(!parse_chapter_time(QString(), &error), "an empty value is refused");
    require(!parse_chapter_time(QStringLiteral("abc"), &error), "text is refused");
    std::cout << "chapter time text ok\n";
}

void groups_and_help() {
    // _GROUP_OVERRIDES: the groups the reference assigns, including the ones the
    // port used to fold into Advanced.
    require(track_field_group("track_id") == QStringLiteral("Identifiers"),
            "identifier fields belong to Identifiers");
    require(track_field_group("bitrate") == QStringLiteral("File"), "bitrate belongs to File");
    require(track_field_group("artwork_id_ref") == QStringLiteral("Artwork"),
            "artwork fields belong to Artwork");
    require(track_field_group("date_added") == QStringLiteral("Dates"),
            "timestamps belong to Dates");
    require(track_field_group("store_track_id") == QStringLiteral("Store"),
            "store fields belong to Store");
    require(track_field_group("bpm") == QStringLiteral("Metadata"),
            "bpm belongs to Metadata, as the reference's last entry says");
    require(track_field_group("chapter_data") == QStringLiteral("Chapters"),
            "the timeline has its own group");
    require(track_field_group("sort_mhod_indicators") == QStringLiteral("Advanced"),
            "an unassigned field belongs to Advanced");

    // _READ_ONLY_FIELDS, the structural keys and _is_field_editable.
    require(track_field_read_only("size") && track_field_read_only("podcast_flag"),
            "size and podcast_flag are read-only");
    require(track_field_structural("unk052") && track_field_structural("hash_58"),
            "raw and hash keys are structural");
    require(!track_field_structural("Title"), "a plain field is not structural");
    require(track_field_editable("Title") && track_field_editable("chapter_data"),
            "the editable fields stay editable");
    require(!track_field_editable("Location") && !track_field_editable("size") &&
                !track_field_editable("unk052"),
            "a locked, derived or raw field must not be editable");

    // _FIELD_HELP and _help_for_key.
    require(track_field_help("Title").contains(QStringLiteral("MHOD type 1")),
            "the title help is missing");
    require(track_field_help("nonsense").isEmpty(), "an unknown field has no help");
    require(track_field_tooltip("Title", true) == track_field_help("Title"),
            "an editable field shows its help alone");
    const auto locked = track_field_tooltip("size", false);
    require(locked.contains(QStringLiteral("computed from the media file")) &&
                locked.contains(QStringLiteral("Read-only: ")),
            "a locked field must explain why: " + locked.toStdString());
    require(track_field_tooltip("Location", false).contains(
                QStringLiteral("must match the actual file")),
            "the Location reason is its own text");
    require(track_field_tooltip("store_track_id", false).contains(
                QStringLiteral("generated or preserved by the database writer")),
            "a store field is explained by the writer");
    require(track_field_tooltip("unk052", false).contains(
                QStringLiteral("unknown or raw structural")),
            "a raw key is explained as structural");
    require(track_field_tooltip("nonsense", false).startsWith(QStringLiteral("Read-only: ")),
            "a field without help still explains itself");
    std::cout << "groups and help ok\n";
}

} // namespace

int main() {
    try {
        checks();
        more_checks();
        chapter_checks();
        chapter_time_text();
        groups_and_help();
        std::cout << "Validated the track editor fields: the reference's field list and "
                     "groups, the read values, one draft per edit, the header setters, the "
                     "read-only and unknown refusals, the chapter timeline with its time "
                     "text and the untouched source\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

