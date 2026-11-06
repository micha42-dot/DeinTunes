// SPDX-License-Identifier: MIT
#include "track_editor.hpp"
#include "deintunes/ipod/database_rewrite.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <QStringList>
#include <algorithm>
#include <array>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace deintunes::desktop::qt {
namespace {

struct StringField {
    const char* key;
    std::uint32_t mhod_type;
    const char* group;
    bool long_text;
};

// trackEditorDialog.py:114-143 (_STRING_FIELDS with their groups and
// _LONG_TEXT_FIELDS).
constexpr StringField k_string_fields[] = {
    {"Title", 1, "Metadata", false},
    {"Artist", 4, "Metadata", false},
    {"Album", 3, "Metadata", false},
    {"Album Artist", 22, "Metadata", false},
    {"Genre", 5, "Metadata", false},
    {"Composer", 12, "Metadata", false},
    {"Grouping", 13, "Metadata", false},
    {"Comment", 8, "Metadata", true},
    {"Lyrics", 10, "Metadata", true},
    {"eq_setting", 7, "Playback", false},
    {"Sort Title", 27, "Sorting", false},
    {"Sort Artist", 23, "Sorting", false},
    {"Sort Album", 28, "Sorting", false},
    {"Sort Album Artist", 29, "Sorting", false},
    {"Sort Composer", 30, "Sorting", false},
    {"Sort Show", 31, "Sorting", false},
    {"Show", 19, "Video", false},
    {"Episode", 20, "Video", false},
    {"Subtitle", 18, "Video", false},
    {"TV Network", 21, "Video", false},
    {"Description Text", 14, "Video", true},
    {"Track Keywords", 24, "Video", false},
    {"Show Locale", 25, "Video", false},
    {"Category", 9, "Podcast", false},
    {"Podcast Enclosure URL", 15, "Podcast", true},
    {"Podcast RSS URL", 16, "Podcast", true},
    {"Location", 2, "File", true},
    {"filetype", 6, "File", false},
};

// The reference's _BOOL_FIELDS: a flag is a switch, not a number.
bool is_flag_key(std::string_view key) {
    static const std::set<std::string_view> flags = {
        "compilation_flag", "skip_when_shuffling", "remember_position", "movie_flag",
        "gapless_track_flag", "gapless_album_flag", "visible", "vbr_flag", "mp3_flag",
        "lyrics_flag", "purchased_aac_flag", "podcast_flag", "checked_flag",
        "explicit_flag", "not_played_flag", "use_podcast_now_playing_flag",
    };
    return flags.count(key) != 0;
}

// The reference's _SAFE_EDITABLE_FIELDS; everything else is shown but not
// written (trackEditorDialog.py:184-297).
bool is_safe_editable(std::string_view key) {
    static const std::set<std::string_view> safe = {
        "Title", "Artist", "Album", "Album Artist", "Genre", "Composer", "Grouping",
        "Comment", "eq_setting", "Sort Title", "Sort Artist", "Sort Album",
        "Sort Album Artist", "Sort Composer", "Sort Show", "Show", "Episode", "Subtitle",
        "TV Network", "Description Text", "Category", "Podcast Enclosure URL",
        "Podcast RSS URL", "Track Keywords", "Show Locale", "Lyrics", "year",
        "track_number", "total_tracks", "disc_number", "total_discs", "bpm", "rating",
        "play_count_1", "skip_count", "volume", "sound_check", "start_time", "stop_time",
        "bookmark_time", "last_played", "last_skipped", "date_added", "last_modified",
        "date_released", "date_added_to_itunes", "checked_flag", "explicit_flag",
        "not_played_flag", "compilation_flag", "skip_when_shuffling", "remember_position",
        "gapless_track_flag", "gapless_album_flag", "movie_flag",
        "use_podcast_now_playing_flag", "media_type", "season_number", "episode_number",
        "chapter_data",
    };
    return safe.count(key) != 0;
}

// _READ_ONLY_FIELDS (trackEditorDialog.py:147-186): values the writer must not
// touch, because they are derived from the file, ArtworkDB or the Store.
bool is_read_only_field(std::string_view key) {
    static const std::set<std::string_view> locked = {
        "Location", "filetype", "child_count", "track_id", "db_track_id", "db_track_id_2",
        "db_id_2_ref", "album_id", "artist_id_ref", "composer_id", "user_id", "visible",
        "vbr_flag", "mp3_flag", "lyrics_flag", "purchased_aac_flag", "length", "size",
        "size_2", "bitrate", "sample_rate_1", "sample_rate_2", "audio_format_flag",
        "mpeg_audio_type", "pregap", "postgap", "sample_count", "encoder",
        "gapless_audio_payload_size", "play_count_2", "app_rating", "artwork_count",
        "artwork_size", "artwork_id_ref", "has_artwork", "store_track_id",
        "store_encoder_version", "store_artist_id", "store_album_id", "store_content_flag",
        "source_path", "source_relative_path", "Source Path", "Source Relative Path",
        "podcast_flag",
    };
    return locked.count(key) != 0;
}

// _is_structural_key: raw or unknown record bytes, never editable.
bool is_structural_key(std::string_view key) {
    return key.starts_with("unk") || key.starts_with("hash_") || key == "sort_mhod_indicators";
}

// _is_field_editable.
bool is_editable_field(std::string_view key) {
    return is_safe_editable(key) && !is_read_only_field(key) && !is_structural_key(key);
}

// trackEditorDialog.py:299-406 (_GROUP_OVERRIDES), complete. Everything else is
// Advanced.
QString group_of(std::string_view key) {
    static const std::map<std::string_view, const char*> groups = {
        {"child_count", "Advanced"},
        {"source_path", "File"}, {"source_relative_path", "File"}, {"Source Path", "File"},
        {"Source Relative Path", "File"},
        {"track_id", "Identifiers"}, {"db_track_id", "Identifiers"},
        {"db_track_id_2", "Identifiers"}, {"db_id_2_ref", "Identifiers"},
        {"album_id", "Identifiers"}, {"artist_id_ref", "Identifiers"},
        {"composer_id", "Identifiers"}, {"user_id", "Identifiers"},
        {"filetype", "File"},
        {"visible", "Options"}, {"compilation_flag", "Options"}, {"checked_flag", "Options"},
        {"explicit_flag", "Options"}, {"skip_when_shuffling", "Options"},
        {"remember_position", "Options"}, {"lyrics_flag", "Options"},
        {"gapless_track_flag", "Options"}, {"gapless_album_flag", "Options"},
        {"podcast_flag", "Podcast"}, {"use_podcast_now_playing_flag", "Podcast"},
        {"not_played_flag", "Podcast"},
        {"chapter_data", "Chapters"},
        {"movie_flag", "Video"},
        {"rating", "Playback"}, {"length", "Playback"}, {"start_time", "Playback"},
        {"stop_time", "Playback"}, {"bookmark_time", "Playback"}, {"volume", "Playback"},
        {"bitrate", "File"}, {"sample_rate_1", "File"}, {"sample_rate_2", "File"},
        {"audio_format_flag", "File"}, {"mpeg_audio_type", "File"}, {"size_2", "File"},
        {"pregap", "File"}, {"postgap", "File"}, {"sample_count", "File"},
        {"encoder", "File"}, {"media_type", "File"}, {"gapless_audio_payload_size", "File"},
        {"artwork_count", "Artwork"}, {"artwork_size", "Artwork"},
        {"artwork_id_ref", "Artwork"}, {"has_artwork", "Artwork"},
        {"date_added", "Dates"}, {"last_modified", "Dates"}, {"date_released", "Dates"},
        {"last_played", "Dates"}, {"last_skipped", "Dates"},
        {"date_added_to_itunes", "Dates"},
        {"app_rating", "Playback"},
        {"year", "Metadata"}, {"track_number", "Metadata"}, {"total_tracks", "Metadata"},
        {"disc_number", "Metadata"}, {"total_discs", "Metadata"}, {"bpm", "Metadata"},
        {"season_number", "Video"}, {"episode_number", "Video"},
        {"store_track_id", "Store"}, {"store_encoder_version", "Store"},
        {"store_artist_id", "Store"}, {"store_album_id", "Store"},
        {"store_content_flag", "Store"},
    };
    const auto found = groups.find(key);
    if (found != groups.end()) return QString::fromLatin1(found->second);
    return QStringLiteral("Advanced");
}

// _humanize_key: the reference's label overrides first, then underscores to
// spaces, every word capitalised and the acronyms in capitals.
QString humanize(std::string_view key) {
    // trackEditorDialog.py:567-594 (_LABEL_OVERRIDES), verbatim. One entry is
    // German in the reference and stays so.
    static const std::map<std::string_view, const char*> overrides = {
        {"db_track_id", "Database Track ID"},
        {"db_track_id_2", "Database Track ID 2"},
        {"db_id_2_ref", "Database ID 2 Ref"},
        {"checked_flag", "Checked"},
        {"explicit_flag", "Content Advisory"},
        {"not_played_flag", "Played Status"},
        {"use_podcast_now_playing_flag", "Podcast Display"},
        {"sample_rate_1", "Sample Rate"},
        {"sample_rate_2", "Sample Rate Float"},
        {"gapless_audio_payload_size", "Gapless Payload"},
        {"artwork_id_ref", "Artwork Ref"},
        {"has_artwork", "Artwork Presence"},
        {"media_type", "Media Kind"},
        {"filetype", "File Format"},
        {"vbr_flag", "VBR"},
        {"mp3_flag", "MP3 Marker"},
        {"purchased_aac_flag", "Purchased AAC"},
        {"audio_format_flag", "Audio Format"},
        {"mpeg_audio_type", "MPEG Audio Type"},
        {"app_rating", "Application Rating"},
        {"play_count_1", "Play Count"},
        {"play_count_2", "Zusätzlicher Gerätezähler"},
        {"skip_count", "Skip Count"},
        {"eq_setting", "Equalizer"},
        {"date_added_to_itunes", "iTunes Date Added"},
        {"chapter_data", "Chapter Timeline"},
    };
    const auto overridden = overrides.find(key);
    if (overridden != overrides.end()) return QString::fromUtf8(overridden->second);

    static const std::set<QString> acronyms = {QStringLiteral("id"), QStringLiteral("db"),
                                               QStringLiteral("eq"), QStringLiteral("bpm")};
    const auto raw = QString::fromLatin1(key.data(), static_cast<int>(key.size()));
    auto parts = raw.split(QLatin1Char('_'), Qt::SkipEmptyParts);
    for (auto& part : parts) {
        if (part.isEmpty()) continue;
        if (acronyms.count(part)) {
            part = part.toUpper();
            continue;
        }
        part[0] = part[0].toUpper();
    }
    return parts.join(QLatin1Char(' '));
}

const TrackFieldSpec* find_spec(const std::vector<TrackFieldSpec>& specs, const QString& key) {
    for (const auto& spec : specs)
        if (spec.key == key) return &spec;
    return nullptr;
}

QString header_text(const ipod::HeaderValue& value) {
    if (const auto* number = std::get_if<std::uint64_t>(&value)) return QString::number(*number);
    if (const auto* number = std::get_if<std::int64_t>(&value)) return QString::number(*number);
    if (const auto* number = std::get_if<float>(&value))
        return QString::number(static_cast<double>(*number), 'g', 10);
    const auto& range = std::get<ipod::ByteRange>(value);
    return QStringLiteral("%1 B").arg(static_cast<qulonglong>(range.length));
}

std::uint32_t object_type(const std::vector<std::uint8_t>& object) {
    if (object.size() < 16) return 0;
    return static_cast<std::uint32_t>(object[12]) |
           (static_cast<std::uint32_t>(object[13]) << 8) |
           (static_cast<std::uint32_t>(object[14]) << 16) |
           (static_cast<std::uint32_t>(object[15]) << 24);
}

QString mhod_text_of(const ipod::MediaRecord& track, std::uint32_t mhod_type) {
    for (const auto& object : track.metadata)
        if (object.type && *object.type == mhod_type && object.text)
            return QString::fromStdString(*object.text);
    return {};
}

// The chapter timeline of a track, if it has one (MHOD type 17). The object's
// bytes live in the database, behind its chunk index.
const ipod::MetadataObject* chapter_object(const ipod::MediaRecord& track) {
    for (const auto& object : track.metadata)
        if (object.type && *object.type == 17u) return &object;
    return nullptr;
}


// A header field is written with the setter whose kind accepts its name: the
// setters validate against the schema, so the first one that does not throw wins.
bool set_header_field(ipod::RecordDocument& document, std::string_view name, const QString& text) {
    const auto trimmed = text.trimmed();
    bool parsed = false;
    const auto unsigned_value = trimmed.toULongLong(&parsed);
    if (parsed) {
        try {
            ipod::set_record_unsigned(document, name, unsigned_value);
            return true;
        } catch (const std::exception&) {
        }
    }
    const auto signed_value = trimmed.toLongLong(&parsed);
    if (parsed) {
        try {
            ipod::set_record_signed(document, name, signed_value);
            return true;
        } catch (const std::exception&) {
        }
    }
    const auto real_value = trimmed.toDouble(&parsed);
    if (parsed) {
        try {
            ipod::set_record_float(document, name, static_cast<float>(real_value));
            return true;
        } catch (const std::exception&) {
        }
    }
    return false;
}

QString header_value_of(const std::vector<ipod::HeaderField>& fields, const QString& key) {
    for (const auto& field : fields)
        if (QString::fromLatin1(field.name.data(), static_cast<int>(field.name.size())) == key)
            return header_text(field.value);
    return {};
}

} // namespace

QString track_field_group(std::string_view key) { return group_of(key); }
bool track_field_read_only(std::string_view key) { return is_read_only_field(key); }
bool track_field_structural(std::string_view key) { return is_structural_key(key); }
bool track_field_editable(std::string_view key) { return is_editable_field(key); }

std::vector<TrackFieldSpec> track_field_specs(const ipod::DatabaseContent& database,
                                              std::size_t track_row) {
    // build_track_field_specs: the string fields, then the header fields the
    // record really carries (trackEditorDialog.py:946-983).
    std::vector<TrackFieldSpec> specs;
    std::set<QString> seen;
    for (const auto& field : k_string_fields) {
        TrackFieldSpec spec;
        spec.key = QString::fromLatin1(field.key);
        spec.label = humanize(field.key);
        spec.group = QString::fromLatin1(field.group);
        spec.kind = TrackFieldKind::text;
        spec.long_text = field.long_text;
        // Location and filetype are listed but stay read-only, like the reference.
        spec.editable = is_editable_field(field.key);
        spec.mhod_type = field.mhod_type;
        seen.insert(spec.key);
        specs.push_back(std::move(spec));
    }
    if (track_row >= database.tracks.size()) return specs;
    for (const auto& field : database.fields(database.tracks[track_row].chunk)) {
        const auto key =
            QString::fromLatin1(field.name.data(), static_cast<int>(field.name.size()));
        if (!seen.insert(key).second) continue;
        TrackFieldSpec spec;
        spec.key = key;
        spec.label = humanize(field.name);
        spec.group = group_of(field.name);
        if (std::holds_alternative<ipod::ByteRange>(field.value)) {
            // A raw range is shown, never written.
            spec.kind = TrackFieldKind::literal;
            spec.editable = false;
        } else {
            spec.kind = is_flag_key(field.name) ? TrackFieldKind::flag : TrackFieldKind::number;
            spec.editable = is_editable_field(field.name);
        }
        specs.push_back(std::move(spec));
    }
    // trackEditorDialog.py: chapter_data is editable when the track carries an
    // MHOD 17, and the port shows it under the same "Chapters" group. It has no
    // MHOD type of its own: the timeline replaces the whole object.
    if (chapter_object(database.tracks[track_row]) != nullptr) {
        TrackFieldSpec spec;
        spec.key = QStringLiteral("chapter_data");
        spec.label = humanize("chapter_data");
        spec.group = QStringLiteral("Chapters");
        spec.kind = TrackFieldKind::chapters;
        spec.editable = true;
        specs.push_back(std::move(spec));
    }
    return specs;
}

std::vector<TrackFieldValue> read_track_fields(const ipod::DatabaseContent& database,
                                               std::size_t track_row) {
    std::vector<TrackFieldValue> values;
    if (track_row >= database.tracks.size()) return values;
    const auto& track = database.tracks[track_row];
    const auto header = database.fields(track.chunk);
    for (const auto& spec : track_field_specs(database, track_row)) {
        TrackFieldValue value;
        value.key = spec.key;
        value.editable = spec.editable;
        if (spec.kind == TrackFieldKind::chapters) {
            // The dialog reads the timeline through read_track_chapters; the
            // row itself carries no text.
            value.present = true;
        } else if (spec.mhod_type) {
            value.text = mhod_text_of(track, *spec.mhod_type);
            value.present = !value.text.isEmpty();
        } else {
            value.text = header_value_of(header, spec.key);
            value.present = !value.text.isEmpty();
        }
        values.push_back(std::move(value));
    }
    return values;
}

std::optional<std::size_t> find_track_row(const ipod::DatabaseContent& database,
                                          std::uint32_t track_id) {
    for (std::size_t row = 0; row < database.tracks.size(); ++row) {
        const auto value = database.field(database.tracks[row].chunk, "track_id");
        if (!value || !std::holds_alternative<std::uint64_t>(*value)) continue;
        if (static_cast<std::uint32_t>(std::get<std::uint64_t>(*value)) == track_id) return row;
    }
    return std::nullopt;
}

std::vector<ipod::Chapter> read_track_chapters(const ipod::DatabaseContent& database,
                                               std::size_t track_row) {
    std::vector<ipod::Chapter> chapters;
    if (track_row >= database.tracks.size()) return chapters;
    const auto* object = chapter_object(database.tracks[track_row]);
    if (object == nullptr) return chapters;
    ipod::ChapterDocument document;
    try {
        document = ipod::read_chapter_data(
            database.bytes({object->chunk.offset, object->chunk.total_length}));
    } catch (const std::exception&) {
        // A timeline the codec cannot read stays invisible instead of throwing
        // out of a field list; the MHOD itself is left untouched.
        return chapters;
    }
    // A chap atom is one chapter: its start time and the name text below it.
    std::vector<const ipod::ChapterAtom*> pending;
    pending.push_back(&document.root);
    while (!pending.empty()) {
        const auto* atom = pending.back();
        pending.pop_back();
        if (atom->type == "chap" && atom->start_ms) {
            std::string title;
            for (const auto& child : atom->children)
                if (child.type == "name" && child.text) {
                    title = *child.text;
                    break;
                }
            chapters.push_back(ipod::Chapter{*atom->start_ms, title});
        }
        for (const auto& child : atom->children) pending.push_back(&child);
    }
    std::stable_sort(chapters.begin(), chapters.end(),
                     [](const ipod::Chapter& left, const ipod::Chapter& right) {
                         return left.start_ms < right.start_ms;
                     });
    return chapters;
}

QString format_chapter_time(std::uint32_t start_ms) {
    // _format_chapter_time_for_editor: hours only when they are there, and the
    // milliseconds trimmed of trailing zeros.
    const auto total_seconds = static_cast<std::uint64_t>(start_ms) / 1000;
    const auto milliseconds = static_cast<std::uint64_t>(start_ms) % 1000;
    const auto hours = total_seconds / 3600;
    const auto minutes = (total_seconds % 3600) / 60;
    const auto seconds = total_seconds % 60;
    QString second_text = QStringLiteral("%1").arg(seconds, 2, 10, QLatin1Char('0'));
    if (milliseconds != 0) {
        auto fraction = QStringLiteral("%1").arg(milliseconds, 3, 10, QLatin1Char('0'));
        while (fraction.endsWith(QLatin1Char('0'))) fraction.chop(1);
        second_text += QLatin1Char('.') + fraction;
    }
    if (hours != 0)
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(second_text);
    return QStringLiteral("%1:%2").arg(minutes).arg(second_text);
}

std::optional<std::uint32_t> parse_chapter_time(const QString& text, QString* error) {
    // _parse_chapter_time_text accepts "0:00", "1:23.5", "1:02:03.500", "83s"
    // and raw milliseconds; everything else is refused with one message.
    const auto stripped = text.trimmed().toLower();
    const auto fail = [error](const QString& message) -> std::optional<std::uint32_t> {
        if (error != nullptr) *error = message;
        return std::nullopt;
    };
    if (stripped.isEmpty()) return fail(QStringLiteral("A chapter needs a start time."));
    double milliseconds = 0.0;
    if (stripped.endsWith(QLatin1String("ms"))) {
        bool ok = false;
        const auto value = stripped.left(stripped.size() - 2).trimmed().toDouble(&ok);
        if (!ok) return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        milliseconds = value;
    } else if (stripped.endsWith(QLatin1Char('s')) && !stripped.contains(QLatin1Char(':'))) {
        bool ok = false;
        const auto value = stripped.left(stripped.size() - 1).trimmed().toDouble(&ok);
        if (!ok) return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        milliseconds = value * 1000.0;
    } else if (stripped.contains(QLatin1Char(':'))) {
        const auto parts = stripped.split(QLatin1Char(':'));
        if (parts.size() != 2 && parts.size() != 3)
            return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        bool ok = false;
        const auto seconds = parts.constLast().toDouble(&ok);
        if (!ok) return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        const auto minutes = parts.at(parts.size() - 2).toInt(&ok);
        if (!ok) return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        auto hours = 0;
        if (parts.size() == 3) {
            hours = parts.at(0).toInt(&ok);
            if (!ok) return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        }
        if (minutes < 0 || minutes >= 60 || seconds < 0 || seconds >= 60)
            return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        milliseconds = (hours * 3600.0 + minutes * 60.0 + seconds) * 1000.0;
    } else if (stripped.contains(QLatin1Char('.'))) {
        bool ok = false;
        const auto value = stripped.toDouble(&ok);
        if (!ok) return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        milliseconds = value * 1000.0;
    } else {
        bool ok = false;
        // int(text, 0): a bare number is milliseconds, and 0x… is hexadecimal.
        const auto value = stripped.startsWith(QLatin1String("0x"))
                               ? stripped.mid(2).toLongLong(&ok, 16)
                               : stripped.toLongLong(&ok, 10);
        if (!ok) return fail(QStringLiteral("\"%1\" is not a time.").arg(text));
        milliseconds = static_cast<double>(value);
    }
    if (milliseconds < 0)
        return fail(QStringLiteral("A chapter start cannot be negative."));
    if (milliseconds > 4294967295.0)
        return fail(QStringLiteral("A chapter start is too large."));
    if (error != nullptr) error->clear();
    return static_cast<std::uint32_t>(milliseconds + 0.5);
}

TrackEditDraft apply_track_fields(const ipod::DatabaseContent& database, std::size_t track_row,
                                  const std::map<QString, QString>& values,
                                  const TrackEditOptions& options) {
    TrackEditDraft result;
    if (track_row >= database.tracks.size()) return result;
    const auto& chunk = database.tracks[track_row].chunk;
    if (chunk.magic != "mhit" || chunk.total_length == 0) return result;

    const auto specs = track_field_specs(database, track_row);
    // Only a value that really differs is written.
    std::map<QString, QString> current;
    for (const auto& value : read_track_fields(database, track_row)) current[value.key] = value.text;

    ipod::RecordDocument document =
        ipod::read_record(database.bytes({chunk.offset, chunk.total_length}));
    std::size_t changed = 0;
    for (const auto& [key, text] : values) {
        const auto* spec = find_spec(specs, key);
        if (!spec) {
            result.warnings.push_back(QStringLiteral("%1: unknown field").arg(key));
            continue;
        }
        if (!spec->editable) {
            result.warnings.push_back(QStringLiteral("%1: read-only").arg(key));
            continue;
        }
        if (spec->kind == TrackFieldKind::chapters) {
            // The timeline is a list, not a text value.
            result.warnings.push_back(QStringLiteral("%1: edited as a timeline").arg(key));
            continue;
        }
        const auto before = current.find(key);
        if (before != current.end() && before->second == text) continue;
        if (spec->mhod_type) {
            // A string field replaces its MHOD; empty text removes it.
            const auto bytes = ipod::write_mhod_text(*spec->mhod_type, text.toStdString());
            bool replaced = false;
            for (auto& object : document.metadata) {
                if (object_type(object) != *spec->mhod_type) continue;
                object = bytes;
                replaced = true;
                break;
            }
            if (!replaced && !bytes.empty()) document.metadata.push_back(bytes);
            ++changed;
            continue;
        }
        if (set_header_field(document, key.toStdString(), text)) {
            ++changed;
            continue;
        }
        result.warnings.push_back(
            QStringLiteral("%1: \"%2\" is not a value this field accepts").arg(key, text));
    }

    // A chapter timeline replaces the whole MHOD 17; the preamble of an existing
    // timeline survives, so unknown device bytes are not invented (a new one gets
    // zeros, exactly like the reference writer).
    if (options.chapters) {
        const auto before = read_track_chapters(database, track_row);
        const auto same = before.size() == options.chapters->size() &&
                          std::equal(before.begin(), before.end(), options.chapters->begin(),
                                     [](const ipod::Chapter& left, const ipod::Chapter& right) {
                                         return left.start_ms == right.start_ms &&
                                                left.title == right.title;
                                     });
        if (!same) {
            std::array<std::uint32_t, 3> preamble{};
            if (const auto* existing = chapter_object(database.tracks[track_row]);
                existing != nullptr) {
                try {
                    preamble = ipod::read_chapter_data(
                                   database.bytes({existing->chunk.offset,
                                                   existing->chunk.total_length}))
                                   .preamble;
                } catch (const std::exception&) {
                }
            }
            std::vector<std::uint8_t> bytes;
            bool writable = true;
            try {
                if (!options.chapters->empty())
                    bytes = ipod::write_chapter_data(
                        std::span<const ipod::Chapter>(*options.chapters), preamble);
            } catch (const std::exception& failure) {
                writable = false;
                result.warnings.push_back(QStringLiteral("chapter_data: %1")
                                              .arg(QString::fromUtf8(failure.what())));
            }
            if (writable) {
                bool replaced = false;
                for (auto& object : document.metadata) {
                    if (object_type(object) != 17u) continue;
                    object = bytes;
                    replaced = true;
                    break;
                }
                if (!replaced && !bytes.empty()) document.metadata.push_back(bytes);
                ++changed;
            }
        }
    }

    // A file-tag write changes the file size; the draft carries it so the
    // database keeps matching the media file.
    if (options.media_size) {
        try {
            ipod::set_record_unsigned(document, "size", *options.media_size);
            result.media_size_updated = true;
        } catch (const std::exception&) {
            result.warnings.push_back(
                QStringLiteral("size: the new file size was rejected"));
        }
    }
    if (changed == 0 && !result.media_size_updated) return result;

    // A field emptied by the edit leaves no MHOD behind.
    document.metadata.erase(
        std::remove_if(document.metadata.begin(), document.metadata.end(),
                       [](const std::vector<std::uint8_t>& object) { return object.empty(); }),
        document.metadata.end());

    std::vector<ipod::RecordReplacement> replacements{
        {chunk.offset, ipod::write_record(document)}};
    auto rewrite = ipod::rewrite_database_records(database.bytes(), replacements);
    result.bytes = std::move(rewrite.bytes);
    result.content_changed = rewrite.content_changed;
    result.changed_fields = changed;
    return result;
}

} // namespace deintunes::desktop::qt

