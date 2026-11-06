// SPDX-License-Identifier: MIT
// The editable fields of one track: the reference's field list, its values and
// one database draft per edit (gui/widgets/trackEditorDialog.py:104-143, :946-983).
#include "track_editor.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <iostream>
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

// One track with the fields the editor is expected to find.
Bytes fixture() {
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

} // namespace

int main() {
    try {
        checks();
        more_checks();
        std::cout << "Validated the track editor fields: the reference's field list and "
                     "groups, the read values, one draft per edit, the header setters, the "
                     "read-only and unknown refusals and the untouched source\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

