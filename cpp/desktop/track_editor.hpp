// SPDX-License-Identifier: MIT
// The editable fields of one track: the reference's track editor reads every
// string MHOD and every MHIT header field and writes the changed ones back.
// Reference: gui/widgets/trackEditorDialog.py:104-143 (_STRING_FIELDS,
// _LONG_TEXT_FIELDS, the groups) and :946-983 (build_track_field_specs).
//
// This unit is the data side: it lists the fields, reads their values and writes
// the changed ones as one database draft. The dialog and the file-tag writer
// (application/jobs.py:1656-1760) are not part of it.
#pragma once
#include "deintunes/ipod/metadata.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <QString>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// How a field is edited. "literal" marks a value the port does not write (a raw
// byte range), which the reference shows read-only as well. "chapters" is the
// chapter timeline of an MHOD 17 (trackEditorDialog.py:1046-1360), which is a
// table, not a text field.
enum class TrackFieldKind { text, number, flag, literal, chapters };

struct TrackFieldSpec {
    QString key;    // "Title", "compilation_flag", ...
    QString label;  // humanized key, the reference's _humanize_key
    QString group;  // "Metadata", "Sorting", "Playback", "Video", "Podcast", "File", "Advanced"
    TrackFieldKind kind = TrackFieldKind::text;
    bool long_text = false;
    bool editable = true;
    // Set for the string fields, empty for a header field.
    std::optional<std::uint32_t> mhod_type;
};

// trackEditorDialog.py:114-143 in order: the string fields first, then the MHIT
// header fields of the record. A name that is both a string field and a header
// field keeps its string entry, exactly like the reference's `seen` guard.
// An out-of-range row yields only the string fields.
std::vector<TrackFieldSpec> track_field_specs(const ipod::DatabaseContent& database,
                                              std::size_t track_row);

// The current value of one field, plus whether the track really carries it.
struct TrackFieldValue {
    QString key;
    QString text;
    bool present = false;
    bool editable = true;
};

// Every field of one track in spec order. An out-of-range row yields nothing.
std::vector<TrackFieldValue> read_track_fields(const ipod::DatabaseContent& database,
                                               std::size_t track_row);

// The catalogue row that carries `track_id`, so a view row never has to be
// mapped by hand. Nothing when the database has no such track.
std::optional<std::size_t> find_track_row(const ipod::DatabaseContent& database,
                                          std::uint32_t track_id);

// trackEditorDialog.py:299-406 (_GROUP_OVERRIDES): the group a field is listed
// under, "Advanced" for everything the reference does not assign.
QString track_field_group(std::string_view key);
// _READ_ONLY_FIELDS: values the writer must not touch because they are derived
// from the media file, the ArtworkDB or the Store.
bool track_field_read_only(std::string_view key);
// _is_structural_key: raw or unknown record bytes (unk*, hash_*).
bool track_field_structural(std::string_view key);
// _is_field_editable: safe to write, not read-only and not structural.
bool track_field_editable(std::string_view key);

struct TrackEditDraft {
    std::vector<std::uint8_t> bytes;
    bool content_changed = false;
    std::size_t changed_fields = 0;
    // True when the draft carried a new media-file size.
    bool media_size_updated = false;
    // Fields the port could not write, with the reason. Empty on success.
    std::vector<QString> warnings;
};

struct TrackEditOptions {
    // The media file's size after a file-tag write. When set, the draft updates
    // `size` as well: the database and the file have to agree, because
    // device_integrity compares them.
    std::optional<std::uint64_t> media_size;
    // Replaces the chapter timeline when set; an empty list removes the MHOD.
    // The raw preamble of an existing timeline is preserved
    // (trackEditorDialog.py:676).
    std::optional<std::vector<ipod::Chapter>> chapters;
};

// The chapters of one track in start order, empty when it carries no MHOD 17.
std::vector<ipod::Chapter> read_track_chapters(const ipod::DatabaseContent& database,
                                               std::size_t track_row);

// _format_chapter_time_for_editor / _parse_chapter_time_text:
// "0:00", "1:23.5", "1:02:03.500", "83s" or raw milliseconds.
QString format_chapter_time(std::uint32_t start_ms);
std::optional<std::uint32_t> parse_chapter_time(const QString& text,
                                                QString* error = nullptr);

// Writes the given values onto the track as one database draft. A string field
// replaces or appends its MHOD; an empty value removes it. A header field is
// written with the setter that accepts its name. The source stays untouched.
TrackEditDraft apply_track_fields(const ipod::DatabaseContent& database, std::size_t track_row,
                                  const std::map<QString, QString>& values,
                                  const TrackEditOptions& options = {});

} // namespace deintunes::desktop::qt
