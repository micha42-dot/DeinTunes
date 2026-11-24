// SPDX-License-Identifier: MIT
#include "smart_rules.hpp"

#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonValue>
#include <QTimeZone>
#include <QtGlobal>
#include <algorithm>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <span>
#include <cmath>
#include <stdexcept>

namespace deintunes::desktop::qt {
namespace {

// Keys that carry derived display text. SmartRuleRow.get_rule_data adds them
// (playlistEditor.py:584-616); the writer and the evaluator never read them, so
// the port drops them instead of letting them go stale.
constexpr const char* k_presentation_keys[] = {
    "field", "action", "field_type", "units_name", "from_value_stars", "to_value_stars",
};

bool is_presentation_key(const QString& key) {
    for (const char* name : k_presentation_keys)
        if (key == QLatin1String(name)) return true;
    return false;
}

struct FieldRow {
    std::uint32_t id;
    const char* name;
    const char* label_de;   // nullptr: the English name serves as the German label
    SmartFieldType type;
    bool authorable;
    bool choice;
};

// playlistEditor.py:116-136 (_FIELD_OPTION_IDS + _FIELD_LABEL_OVERRIDES) with the
// type and host-evaluability of mhod_defs.py:534-675, in the same order.
constexpr FieldRow k_field_rows[] = {
    {0x02, "Song Name", "Name", SmartFieldType::string, true, false},
    {0x03, "Album", nullptr, SmartFieldType::string, true, false},
    {0x04, "Artist", "Künstler", SmartFieldType::string, true, false},
    {0x05, "Bit Rate", "Datenrate", SmartFieldType::integer, true, false},
    {0x06, "Sample Rate", "Abtastrate", SmartFieldType::integer, true, false},
    {0x07, "Year", "Jahr", SmartFieldType::integer, true, false},
    {0x08, "Genre", nullptr, SmartFieldType::string, true, false},
    {0x09, "Kind", "Art", SmartFieldType::string, true, false},
    {0x0A, "Date Modified", "Geändert", SmartFieldType::date, true, false},
    {0x0B, "Track Number", "Titelnummer", SmartFieldType::integer, true, false},
    {0x0C, "Size", "Größe", SmartFieldType::integer, true, false},
    {0x0D, "Time", "Dauer", SmartFieldType::integer, true, false},
    {0x0E, "Comment", "Kommentar", SmartFieldType::string, true, false},
    {0x10, "Date Added", "Hinzugefügt", SmartFieldType::date, true, false},
    {0x12, "Composer", "Komponist", SmartFieldType::string, true, false},
    {0x16, "Plays", "Wiedergaben", SmartFieldType::integer, true, false},
    {0x17, "Last Played", "Zuletzt gespielt", SmartFieldType::date, true, false},
    {0x18, "Disc Number", "Disc-Nummer", SmartFieldType::integer, true, false},
    {0x19, "Rating", "Wertung", SmartFieldType::integer, true, false},
    {0x1D, "Checked", "Markiert", SmartFieldType::boolean, true, false},
    {0x1F, "Compilation", nullptr, SmartFieldType::boolean, true, false},
    {0x23, "BPM", nullptr, SmartFieldType::integer, true, false},
    {0x25, "Album Artwork", "Cover vorhanden", SmartFieldType::boolean, true, false},
    {0x27, "Grouping", "Gruppierung", SmartFieldType::string, true, false},
    {0x28, "Playlist", nullptr, SmartFieldType::playlist, true, true},
    {0x29, "Purchased", "Gekauft", SmartFieldType::boolean, true, false},
    {0x36, "Description", "Beschreibung", SmartFieldType::string, true, false},
    {0x37, "Category", "Kategorie", SmartFieldType::string, true, false},
    // Podcast, TV Show and Season Number are host-evaluable but not authorable
    // (SPL_AUTHORABLE_FIELD_IDS removes them), so the editor greys them out.
    {0x39, "Podcast", nullptr, SmartFieldType::integer, false, false},
    {0x3C, "Media Kind", "Medienart", SmartFieldType::integer, true, true},
    {0x3E, "TV Show", "Sendung", SmartFieldType::string, false, false},
    {0x3F, "Season Number", "Staffel", SmartFieldType::integer, false, false},
    {0x44, "Skips", "\u00dcbersprungen", SmartFieldType::integer, true, false},
    {0x45, "Last Skipped", "Zuletzt \u00fcbersprungen", SmartFieldType::date, true, false},
    {0x47, "Album Artist", "Album-K\u00fcnstler", SmartFieldType::string, true, false},
    {0x4E, "Sort Song Name", "Name f\u00fcr Sortierung", SmartFieldType::string, true, false},
    {0x4F, "Sort Album", "Album f\u00fcr Sortierung", SmartFieldType::string, true, false},
    {0x50, "Sort Artist", "K\u00fcnstler f\u00fcr Sortierung", SmartFieldType::string, true, false},
    {0x51, "Sort Album Artist", "Album-K\u00fcnstler f\u00fcr Sortierung", SmartFieldType::string,
     true, false},
    {0x52, "Sort Composer", "Komponist f\u00fcr Sortierung", SmartFieldType::string, true, false},
    {0x53, "Sort TV Show", "Sendung f\u00fcr Sortierung", SmartFieldType::string, true, false},
    // Video Rating is a string field on disk (SPL_FIELD_TYPE_MAP:554) but has no
    // host key, so it stays unauthorable like Album Rating and Cloud Status.
    {0x59, "Video Rating", "Wertung f\u00fcr Inhalt", SmartFieldType::string, false, false},
    {0x5A, "Album Rating", "Albumwertung", SmartFieldType::integer, false, false},
    {0x85, "Location", "Ort", SmartFieldType::binary_and, true, true},
    {0x86, "Cloud Status", "iCloud-Status", SmartFieldType::integer, false, true},
    {0x9A, "Favorite / Suggest Less", nullptr, SmartFieldType::integer, false, true},
    {0x9C, "Album Favorite / Suggest Less", nullptr, SmartFieldType::integer, false, true},
    {0x9F, "Work", nullptr, SmartFieldType::string, false, false},
    {0xA0, "Movement Name", nullptr, SmartFieldType::string, false, false},
    {0xA1, "Movement Number", nullptr, SmartFieldType::integer, false, false},
};

} // namespace

const std::vector<SmartFieldInfo>& smart_fields() {
    static const std::vector<SmartFieldInfo> fields = [] {
        std::vector<SmartFieldInfo> table;
        table.reserve(std::size(k_field_rows));
        for (const auto& row : k_field_rows) {
            SmartFieldInfo info;
            info.id = row.id;
            info.name = QString::fromUtf8(row.name);
            info.label_de = row.label_de ? QString::fromUtf8(row.label_de) : info.name;
            info.type = row.type;
            info.authorable = row.authorable;
            info.choice = row.choice;
            table.push_back(std::move(info));
        }
        return table;
    }();
    return fields;
}

const SmartFieldInfo* smart_field(std::uint32_t id) {
    const auto& fields = smart_fields();
    const auto found = std::find_if(fields.begin(), fields.end(),
                                    [id](const SmartFieldInfo& info) { return info.id == id; });
    return found == fields.end() ? nullptr : &*found;
}

namespace {

struct ActionRow {
    std::uint32_t id;
    const char* label_de;
    const char* label_en;
};

// playlistEditor.py:148-198, in the reference's order per field type.
constexpr ActionRow k_string_actions[] = {
    {0x01000001, "ist", "is"},
    {0x03000001, "ist nicht", "is not"},
    {0x01000002, "enth\u00e4lt", "contains"},
    {0x03000002, "enth\u00e4lt nicht", "does not contain"},
    {0x01000004, "beginnt mit", "begins with"},
    {0x01000008, "endet mit", "ends with"},
};
constexpr ActionRow k_int_actions[] = {
    {0x00000001, "ist", "is"},
    {0x02000001, "ist nicht", "is not"},
    {0x00000010, "ist gr\u00f6\u00dfer als", "is greater than"},
    {0x00000040, "ist kleiner als", "is less than"},
    {0x00000100, "ist im Bereich", "is in the range"},
    // The negated range is a device action of its own (0x02000100) and iTunes offers
    // it ("is not in the range"); the evaluator already understands it.
    {0x02000100, "ist nicht im Bereich", "is not in the range"},
};
constexpr ActionRow k_date_actions[] = {
    {0x00000001, "ist", "is"},
    {0x02000001, "ist nicht", "is not"},
    {0x00000010, "ist nach", "is after"},
    {0x00000040, "ist vor", "is before"},
    {0x00000100, "ist im Bereich", "is in the range"},
    {0x02000100, "ist nicht im Bereich", "is not in the range"},
    {0x00000200, "in den letzten", "is in the last"},
    {0x02000200, "nicht in den letzten", "is not in the last"},
};
constexpr ActionRow k_boolean_actions[] = {
    {0x00000001, "ja", "yes"},
    {0x02000001, "nein", "no"},
};
constexpr ActionRow k_binary_and_actions[] = {
    {0x00000400, "enth\u00e4lt", "contains"},
    {0x02000400, "enth\u00e4lt nicht", "does not contain"},
};
constexpr ActionRow k_playlist_actions[] = {
    {0x00000001, "ist", "is"},
    {0x02000001, "ist nicht", "is not"},
};
// 0x85 uses the binary action ids on disk but still reads as is/is not
// (LOCATION_CHOICE_ACTIONS).
constexpr ActionRow k_location_actions[] = {
    {0x00000400, "ist", "is"},
    {0x02000400, "ist nicht", "is not"},
};

std::vector<SmartActionInfo> to_actions(std::span<const ActionRow> rows) {
    std::vector<SmartActionInfo> actions;
    actions.reserve(rows.size());
    for (const auto& row : rows)
        actions.push_back(SmartActionInfo{row.id, QString::fromUtf8(row.label_de),
                                          QString::fromUtf8(row.label_en)});
    return actions;
}

} // namespace

const std::vector<SmartActionInfo>& smart_actions(std::uint32_t field_id) {
    // The field decides between the type lists: the reference checks 0x85 and the
    // choice fields before the field type, so Location wins over binary AND.
    static std::vector<SmartActionInfo> location = to_actions(k_location_actions);
    static std::vector<SmartActionInfo> choice = to_actions(k_playlist_actions);
    static std::vector<SmartActionInfo> binary = to_actions(k_binary_and_actions);
    static std::vector<SmartActionInfo> text = to_actions(k_string_actions);
    static std::vector<SmartActionInfo> number = to_actions(k_int_actions);
    static std::vector<SmartActionInfo> flag = to_actions(k_boolean_actions);
    static std::vector<SmartActionInfo> date = to_actions(k_date_actions);
    static std::vector<SmartActionInfo> playlist = to_actions(k_playlist_actions);
    if (field_id == 0x85) return location;
    const auto* info = smart_field(field_id);
    if (info != nullptr && info->choice) return choice;
    const auto type = info != nullptr ? info->type : SmartFieldType::unknown;
    switch (type) {
    case SmartFieldType::string: return text;
    case SmartFieldType::boolean: return flag;
    case SmartFieldType::date: return date;
    case SmartFieldType::playlist: return playlist;
    case SmartFieldType::binary_and: return binary;
    case SmartFieldType::integer: return number;
    case SmartFieldType::unknown: break;
    }
    return number;  // the reference's `case _`
}

bool smart_action_is_range(std::uint32_t action_id) {
    return action_id == 0x00000100u || action_id == 0x02000100u;
}

bool smart_action_is_relative_date(std::uint32_t action_id) {
    return action_id == 0x00000200u || action_id == 0x02000200u;
}




namespace {

struct ChoiceRow {
    std::uint32_t field;
    std::int64_t value;
    const char* label;
};

// SPL_CHOICE_VALUE_MAP (mhod_defs.py:684-730), in table order. The labels follow
// iTunes' own German lists (de.lproj): Medienart, iCloud-Status, Ort and the
// favourite switches read exactly like the original. The playlist field (0x28)
// has no table — its choices are the stored playlists of the host.
constexpr ChoiceRow k_choice_rows[] = {
    {0x9A, 2, "Favorit"},
    {0x9A, 3, "Weniger vorschlagen"},
    {0x9A, 0, "Keine"},
    {0x9C, 2, "Favorit"},
    {0x9C, 3, "Weniger vorschlagen"},
    {0x9C, 0, "Keine"},
    {0x86, 2, "Übereinstimmend"},
    {0x86, 1, "Gekauft"},
    {0x86, 3, "Hochgeladen"},
    {0x86, 4, "Nicht berechtigt"},
    {0x86, 5, "Entfernt"},
    {0x86, 6, "Fehler"},
    {0x86, 7, "Duplikat"},
    {0x86, 8, "Apple Music"},
    {0x86, 9, "Nicht mehr verfügbar"},
    {0x86, 10, "Nicht hochgeladen"},
    {0x85, 1, "auf diesem Computer"},
    {0x85, 2, "iCloud"},
    // Media Kind 0x3C: only what this port really writes and evaluates.
    // MediaKind music/podcast/audiobook (media_addition.hpp) + Film/TV from
    // the device bits (sync_review.cpp). No Musikvideo (0x20), no Sprachmemo
    // (0x100000), no iTunes Extras (0x10000) — the port never writes them, a
    // rule with them would match nothing and the playlist stays empty.
    {0x3C, 0x00000001, "Musik"},
    {0x3C, 0x00000002, "Film"},
    {0x3C, 0x00000040, "TV-Sendung"},
    {0x3C, 0x00000004, "Podcast"},
    {0x3C, 0x00000008, "Hörbuch"},
};

} // namespace

const std::vector<SmartChoiceInfo>& smart_field_choices(std::uint32_t field_id) {
    static const std::vector<SmartChoiceInfo> none;
    static const auto tables = [] {
        std::map<std::uint32_t, std::vector<SmartChoiceInfo>> map;
        for (const auto& row : k_choice_rows)
            map[row.field].push_back(SmartChoiceInfo{row.value, QString::fromUtf8(row.label)});
        return map;
    }();
    const auto found = tables.find(field_id);
    return found == tables.end() ? none : found->second;
}

const std::vector<SmartLimitKind>& smart_limit_types() {
    // playlistEditor.py:205-217: items, minutes, hours, MB, GB.
    static const std::vector<SmartLimitKind> kinds = {
        {3, QStringLiteral("Objekte"), QStringLiteral("items")},
        {1, QStringLiteral("Minuten"), QStringLiteral("minutes")},
        {4, QStringLiteral("Stunden"), QStringLiteral("hours")},
        {2, QStringLiteral("MB"), QStringLiteral("MB")},
        {5, QStringLiteral("GB"), QStringLiteral("GB")},
    };
    return kinds;
}

const std::vector<SmartLimitSort>& smart_limit_sorts() {
    // playlistEditor.py:219-243 with the order of SPL_LIMIT_SORT_MAP.
    static const std::vector<SmartLimitSort> sorts = {
        {0x02u, QStringLiteral("Zufällig"), QStringLiteral("random")},
        {0x03u, QStringLiteral("Name"), QStringLiteral("song name")},
        {0x04u, QStringLiteral("Album"), QStringLiteral("album")},
        {0x05u, QStringLiteral("Künstler"), QStringLiteral("artist")},
        {0x07u, QStringLiteral("Genre"), QStringLiteral("genre")},
        {0x10u, QStringLiteral("Zuletzt hinzugefügt – neueste"),
         QStringLiteral("most recently added")},
        {0x80000010u, QStringLiteral("Zuletzt hinzugefügt – älteste"),
         QStringLiteral("least recently added")},
        {0x14u, QStringLiteral("Meistgespielt"), QStringLiteral("most often played")},
        {0x80000014u, QStringLiteral("Am wenigsten gespielt"),
         QStringLiteral("least often played")},
        {0x15u, QStringLiteral("Zuletzt gespielt – neueste"),
         QStringLiteral("most recently played")},
        {0x80000015u, QStringLiteral("Zuletzt gespielt – älteste"),
         QStringLiteral("least recently played")},
        {0x17u, QStringLiteral("Höchste Wertung"), QStringLiteral("highest rating")},
        {0x80000017u, QStringLiteral("Niedrigste Wertung"), QStringLiteral("lowest rating")},
    };
    return sorts;
}

const std::vector<SmartSortOrder>& smart_sort_orders() {
    // playlistEditor.py:1725-1735: the ids the reference offers as "Anzeigereihenfolge",
    // with its German labels. The English names are the on-device field names.
    static const std::vector<SmartSortOrder> orders = {
        {1, QStringLiteral("Manuell"), QStringLiteral("manual")},
        {3, QStringLiteral("Name"), QStringLiteral("song name")},
        {4, QStringLiteral("Album"), QStringLiteral("album")},
        {5, QStringLiteral("Künstler"), QStringLiteral("artist")},
        {6, QStringLiteral("Datenrate"), QStringLiteral("bitrate")},
        {7, QStringLiteral("Genre"), QStringLiteral("genre")},
        {8, QStringLiteral("Art"), QStringLiteral("kind")},
        {9, QStringLiteral("Geändert"), QStringLiteral("date modified")},
        {10, QStringLiteral("Titelnummer"), QStringLiteral("track number")},
        {11, QStringLiteral("Größe"), QStringLiteral("size")},
        {12, QStringLiteral("Dauer"), QStringLiteral("time")},
        {13, QStringLiteral("Jahr"), QStringLiteral("year")},
        {14, QStringLiteral("Abtastrate"), QStringLiteral("sample rate")},
        {15, QStringLiteral("Kommentar"), QStringLiteral("comment")},
        {16, QStringLiteral("Hinzugefügt"), QStringLiteral("date added")},
        {17, QStringLiteral("Equalizer"), QStringLiteral("equalizer")},
        {18, QStringLiteral("Wiedergaben"), QStringLiteral("play count")},
        {20, QStringLiteral("Zuletzt gespielt"), QStringLiteral("last played")},
        {21, QStringLiteral("Disc-Nummer"), QStringLiteral("disc number")},
        {22, QStringLiteral("Komponist"), QStringLiteral("composer")},
        {23, QStringLiteral("Wertung"), QStringLiteral("rating")},
        {24, QStringLiteral("Veröffentlicht"), QStringLiteral("release date")},
        {25, QStringLiteral("BPM"), QStringLiteral("BPM")},
        {26, QStringLiteral("Gruppierung"), QStringLiteral("grouping")},
    };
    return orders;
}

const std::vector<SmartDateUnit>& smart_date_units() {
    // DATE_UNITS of playlistEditor.py:200-203 — the three units the editor offers,
    // although a device may store seconds, minutes or hours as well.
    static const std::vector<SmartDateUnit> units = {
        {86400, QStringLiteral("Tagen"), QStringLiteral("days")},
        {604800, QStringLiteral("Wochen"), QStringLiteral("weeks")},
        {2628000, QStringLiteral("Monaten"), QStringLiteral("months")},
    };
    return units;
}

std::int64_t smart_signed_i64(std::uint64_t value) {
    // playlistEditor.py:246-250: a device may store the relative count as the
    // two's complement of a negative number in the unsigned slot.
    if (value >= (1ULL << 63)) return static_cast<std::int64_t>(value - (1ULL << 63)) -
                                     static_cast<std::int64_t>(1ULL << 63);
    return static_cast<std::int64_t>(value);
}

int smart_rating_stars(std::uint64_t raw) {
    // Ratings are stored in steps of 20 (5 stars = 100).
    const auto stars = static_cast<std::int64_t>(raw / 20);
    return static_cast<int>(std::clamp<std::int64_t>(stars, 0, 5));
}

std::uint64_t smart_rating_raw(int stars, bool upper_bound) {
    const auto clamped = std::clamp(stars, 0, 5);
    auto raw = static_cast<std::uint64_t>(clamped) * 20;
    // A range's upper bound includes the whole last star.
    return upper_bound ? raw + 9 : raw;
}

std::int64_t smart_size_megabytes(std::uint64_t bytes) {
    return static_cast<std::int64_t>(bytes / (1024ULL * 1024ULL));
}

std::uint64_t smart_size_bytes(std::int64_t megabytes) {
    if (megabytes <= 0) return 0;
    return static_cast<std::uint64_t>(megabytes) * 1024ULL * 1024ULL;
}

std::int64_t smart_display_number(std::uint32_t field_id, std::uint64_t raw) {
    if (field_id == 0x19 || field_id == 0x5A) return smart_rating_stars(raw);
    if (field_id == 0x0C) return smart_size_megabytes(raw);
    return static_cast<std::int64_t>(raw);
}

std::uint64_t smart_raw_number(std::uint32_t field_id, std::int64_t display, bool upper_bound) {
    if (field_id == 0x19 || field_id == 0x5A)
        return smart_rating_raw(static_cast<int>(display), upper_bound);
    if (field_id == 0x0C) return smart_size_bytes(display);
    return display < 0 ? 0 : static_cast<std::uint64_t>(display);
}

std::int64_t smart_relative_date_count(std::int64_t from_date, std::uint64_t from_value,
                                       std::uint64_t from_units) {
    // playlistEditor.py:253-263: from_date wins, otherwise the raw value carries
    // the number of units.
    if (from_date != 0) return std::abs(from_date);
    const auto count = std::abs(smart_signed_i64(from_value));
    if (from_units > 1 && count >= static_cast<std::int64_t>(from_units) &&
        count % static_cast<std::int64_t>(from_units) == 0)
        return count / static_cast<std::int64_t>(from_units);
    return count;
}

std::optional<std::int64_t> smart_unix_from_mac(std::uint64_t mac_seconds) {
    if (mac_seconds == 0) return std::nullopt;
    if (mac_seconds <= static_cast<std::uint64_t>(k_mac_epoch_offset)) return 0;
    return static_cast<std::int64_t>(mac_seconds) - k_mac_epoch_offset;
}

std::uint64_t smart_mac_start(std::int64_t unix_seconds) {
    return static_cast<std::uint64_t>(unix_seconds + k_mac_epoch_offset);
}

std::uint64_t smart_mac_end(std::int64_t unix_seconds) {
    // The reference ends a day at 23:59:59 (playlistEditor.py:284-285).
    return smart_mac_start(unix_seconds) + 86399ULL;
}



namespace {

// The payload is JSON text the reference writes, so a value may arrive as a
// number, a numeric string or a bool. Everything below accepts all three.
std::uint64_t json_unsigned(const QJsonValue& value) {
    if (value.isBool()) return value.toBool() ? 1U : 0U;
    if (value.isString()) return value.toString().toULongLong();
    if (value.isDouble()) return static_cast<std::uint64_t>(value.toInteger(0));
    return 0;
}

std::int64_t json_signed(const QJsonValue& value) {
    if (value.isBool()) return value.toBool() ? 1 : 0;
    if (value.isString()) return value.toString().toLongLong();
    if (value.isDouble()) return value.toInteger(0);
    return 0;
}

std::uint32_t json_u32(const QJsonValue& value, std::uint32_t fallback) {
    if (!value.isBool() && !value.isString() && !value.isDouble()) return fallback;
    return static_cast<std::uint32_t>(json_unsigned(value));
}

bool json_flag(const QJsonValue& value, bool fallback) {
    if (value.isBool()) return value.toBool();
    if (value.isDouble()) return value.toInteger(0) != 0;
    if (value.isString())
        return value.toString().compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
    return fallback;
}

// Everything the port does not read stays verbatim, so a save never drops
// evidence such as unk052 or a key a newer writer added.
QJsonObject unknown_keys(const QJsonObject& value, const char* const* known,
                         std::size_t known_count) {
    QJsonObject extra;
    for (auto it = value.begin(); it != value.end(); ++it) {
        const auto key = it.key();
        if (is_presentation_key(key)) continue;
        bool skip = false;
        for (std::size_t index = 0; index < known_count && !skip; ++index)
            skip = key == QLatin1String(known[index]);
        if (!skip) extra.insert(key, it.value());
    }
    return extra;
}

constexpr const char* k_rule_keys[] = {
    "field_id", "action_id", "string_value", "from_value", "to_value",
    "from_units", "to_units", "from_date", "to_date",
};
constexpr const char* k_group_keys[] = {"conjunction", "rules"};
constexpr const char* k_group_wrapper_keys[] = {"group"};
constexpr const char* k_pref_keys[] = {
    "live_update", "check_rules", "check_limits", "limit_type",
    "limit_sort", "limit_value", "match_checked_only",
    // Derived labels the reference's summary formatter consumes.
    "limit_type_name", "limit_sort_name",
};

// A hostile payload must not recurse without bound (smart_playlist.cpp:13).
constexpr int k_max_depth = 32;

SmartRule parse_rule(const QJsonObject& value) {
    SmartRule rule;
    rule.field_id = json_u32(value.value(QLatin1String("field_id")), rule.field_id);
    rule.action_id = json_u32(value.value(QLatin1String("action_id")), rule.action_id);
    rule.string_value = value.value(QLatin1String("string_value")).toString();
    rule.from_value = json_unsigned(value.value(QLatin1String("from_value")));
    rule.to_value = json_unsigned(value.value(QLatin1String("to_value")));
    rule.from_units = json_unsigned(value.value(QLatin1String("from_units")));
    rule.to_units = json_unsigned(value.value(QLatin1String("to_units")));
    rule.from_date = json_signed(value.value(QLatin1String("from_date")));
    rule.to_date = json_signed(value.value(QLatin1String("to_date")));
    rule.extra = unknown_keys(value, k_rule_keys, std::size(k_rule_keys));
    return rule;
}

SmartRuleGroup parse_group(const QJsonObject& value, int depth);

SmartRuleEntry parse_entry(const QJsonObject& value, int depth) {
    SmartRuleEntry entry;
    const auto nested = value.value(QLatin1String("group"));
    if (nested.isObject()) {
        entry.is_group = true;
        entry.group = std::make_shared<SmartRuleGroup>(
            parse_group(nested.toObject(), depth + 1));
        // The wrapper carries the group's identity (field_id 0, action_id 1,
        // group_marker, header_bytes) and belongs to the group, not to its body.
        entry.group->extra =
            unknown_keys(value, k_group_wrapper_keys, std::size(k_group_wrapper_keys));
    } else {
        entry.rule = parse_rule(value);
    }
    return entry;
}
SmartRuleGroup parse_group(const QJsonObject& value, int depth) {
    SmartRuleGroup group;
    const auto conjunction = value.value(QLatin1String("conjunction"));
    if (conjunction.isString()) {
        const auto text = conjunction.toString().trimmed().toUpper();
        if (!text.isEmpty())
            group.conjunction = text == QLatin1String("OR") ? QStringLiteral("OR")
                                                            : QStringLiteral("AND");
    } else if (conjunction.isDouble()) {
        // mhod_slst_conjunction: 0 = AND, everything else = OR.
        group.conjunction = conjunction.toInteger(0) == 0 ? QStringLiteral("AND")
                                                          : QStringLiteral("OR");
    }
    const auto rules = value.value(QLatin1String("rules"));
    if (rules.isArray() && depth < k_max_depth) {
        const auto array = rules.toArray();
        group.entries.reserve(static_cast<std::size_t>(array.size()));
        for (const auto& item : array) {
            if (!item.isObject()) continue;
            group.entries.push_back(parse_entry(item.toObject(), depth));
        }
    }
    group.extra = unknown_keys(value, k_group_keys, std::size(k_group_keys));
    return group;
}

QJsonObject group_body(const SmartRuleGroup& group, int depth);

QJsonObject rule_json(const SmartRule& rule) {
    QJsonObject object = rule.extra;
    object.insert(QLatin1String("field_id"), static_cast<int>(rule.field_id));
    object.insert(QLatin1String("action_id"), static_cast<qint64>(rule.action_id));
    object.insert(QLatin1String("string_value"), rule.string_value);
    object.insert(QLatin1String("from_value"), static_cast<qint64>(rule.from_value));
    object.insert(QLatin1String("to_value"), static_cast<qint64>(rule.to_value));
    object.insert(QLatin1String("from_units"), static_cast<qint64>(rule.from_units));
    object.insert(QLatin1String("to_units"), static_cast<qint64>(rule.to_units));
    object.insert(QLatin1String("from_date"), static_cast<qint64>(rule.from_date));
    object.insert(QLatin1String("to_date"), static_cast<qint64>(rule.to_date));
    return object;
}

// conjunction + rules only. The identity fields of a nested group stay in the
// wrapper that holds it, exactly where rules_from_parsed reads them.
QJsonObject group_body(const SmartRuleGroup& group, int depth) {
    QJsonObject object;
    QJsonArray rules;
    if (depth < k_max_depth) {
        for (const auto& entry : group.entries) {
            if (entry.is_group && entry.group) {
                QJsonObject wrapper = entry.group->extra;
                wrapper.insert(QLatin1String("group"), group_body(*entry.group, depth + 1));
                rules.append(wrapper);
            } else {
                rules.append(rule_json(entry.rule));
            }
        }
    }
    object.insert(QLatin1String("conjunction"), group.conjunction);
    object.insert(QLatin1String("rules"), rules);
    return object;
}

} // namespace

SmartRuleGroup parse_smart_rules(const QJsonObject& value) { return parse_group(value, 0); }

void validate_smart_rules_shape(const QJsonObject& value) {
    std::size_t nodes = 0;
    const auto numeric = [](const QJsonValue& item) {
        if (item.isUndefined() || item.isBool()) return true;
        if (item.isDouble()) return std::isfinite(item.toDouble()) && std::floor(item.toDouble()) == item.toDouble();
        if (!item.isString()) return false;
        bool signed_ok = false, unsigned_ok = false;
        (void)item.toString().toLongLong(&signed_ok); (void)item.toString().toULongLong(&unsigned_ok);
        return signed_ok || unsigned_ok;
    };
    std::function<void(const QJsonObject&, int)> check = [&](const QJsonObject& group, int depth) {
        if (depth > 32 || ++nodes > 100000) throw std::invalid_argument("Smart playlist rule budget exceeded");
        const auto conjunction = group.value("conjunction");
        if ((!conjunction.isUndefined() && !conjunction.isString() && !conjunction.isDouble()) ||
            (conjunction.isString() && conjunction.toString().trimmed().compare("AND", Qt::CaseInsensitive) != 0 && conjunction.toString().trimmed().compare("OR", Qt::CaseInsensitive) != 0))
            throw std::invalid_argument("Invalid smart playlist conjunction");
        if (!group.value("rules").isArray()) throw std::invalid_argument("Smart playlist criteria are not an array");
        for (const auto& item : group.value("rules").toArray()) {
            if (!item.isObject() || ++nodes > 100000) throw std::invalid_argument("Invalid smart playlist criterion");
            const auto row = item.toObject();
            if (row.contains("group")) { if (!row.value("group").isObject()) throw std::invalid_argument("Invalid nested rule group"); check(row.value("group").toObject(), depth + 1); continue; }
            for (const auto* key : {"field_id", "action_id"}) {
                const auto entry = row.value(QLatin1String(key));
                if (entry.isUndefined() || entry.isBool() || !numeric(entry) || json_signed(entry) < 0 || json_unsigned(entry) > 0xffffffffu)
                    throw std::invalid_argument("Invalid smart playlist field or operator");
            }
            if (row.contains("string_value") && !row.value("string_value").isString()) throw std::invalid_argument("Invalid smart playlist text criterion");
            for (const auto* key : {"from_value", "to_value", "from_units", "to_units", "from_date", "to_date"})
                if (!numeric(row.value(QLatin1String(key)))) throw std::invalid_argument("Invalid numeric smart playlist criterion");
        }
    };
    check(value, 0);
}

QJsonObject smart_rules_json(const SmartRuleGroup& value) {
    // The root keeps its own unknown keys; conjunction and rules are written last
    // so a stale copy can never win.
    QJsonObject object = value.extra;
    const auto body = group_body(value, 0);
    object.insert(QLatin1String("conjunction"), body.value(QLatin1String("conjunction")));
    object.insert(QLatin1String("rules"), body.value(QLatin1String("rules")));
    return object;
}

SmartPreferences parse_smart_preferences(const QJsonObject& value) {
    SmartPreferences prefs;
    prefs.live_update = json_flag(value.value(QLatin1String("live_update")), prefs.live_update);
    prefs.check_rules = json_flag(value.value(QLatin1String("check_rules")), prefs.check_rules);
    prefs.check_limits = json_flag(value.value(QLatin1String("check_limits")),
                                   prefs.check_limits);
    prefs.match_checked_only = json_flag(value.value(QLatin1String("match_checked_only")),
                                        prefs.match_checked_only);
    prefs.limit_type = static_cast<int>(
        json_u32(value.value(QLatin1String("limit_type")), static_cast<std::uint32_t>(
                                                              prefs.limit_type)));
    prefs.limit_sort = json_u32(value.value(QLatin1String("limit_sort")), prefs.limit_sort);
    prefs.limit_value = json_signed(value.value(QLatin1String("limit_value")));
    if (prefs.limit_value <= 0) prefs.limit_value = 25;
    prefs.extra = unknown_keys(value, k_pref_keys, std::size(k_pref_keys));
    return prefs;
}

QJsonObject smart_preferences_json(const SmartPreferences& value) {
    QJsonObject object = value.extra;
    object.insert(QLatin1String("live_update"), value.live_update);
    object.insert(QLatin1String("check_rules"), value.check_rules);
    object.insert(QLatin1String("check_limits"), value.check_limits);
    object.insert(QLatin1String("limit_type"), value.limit_type);
    object.insert(QLatin1String("limit_sort"), static_cast<qint64>(value.limit_sort));
    object.insert(QLatin1String("limit_value"), value.limit_value);
    object.insert(QLatin1String("match_checked_only"), value.match_checked_only);
    return object;
}





std::vector<const SmartRule*> smart_rule_nodes(const SmartRuleGroup& root) {
    std::vector<const SmartRule*> nodes;
    std::function<void(const SmartRuleGroup&, int)> walk = [&](const SmartRuleGroup& group,
                                                               int depth) {
        if (depth > k_max_depth) return;
        for (const auto& entry : group.entries) {
            if (entry.is_group && entry.group)
                walk(*entry.group, depth + 1);
            else
                nodes.push_back(&entry.rule);
        }
    };
    walk(root, 0);
    return nodes;
}

std::vector<std::int64_t> smart_playlist_dependencies(const SmartRuleGroup& root) {
    std::vector<std::int64_t> ids;
    for (const auto* rule : smart_rule_nodes(root)) {
        if (rule->field_id != 0x28) continue;
        const auto id = smart_signed_i64(rule->from_value);
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    return ids;
}

std::optional<std::int64_t> smart_playlist_cycle(const SmartRuleGroup& root,
                                                 const QJsonObject& playlists_by_id) {
    std::set<std::int64_t> done, active;
    std::optional<std::int64_t> culprit;
    std::function<bool(const SmartRuleGroup&, int)> visit = [&](const SmartRuleGroup& group,
                                                                int depth) -> bool {
        if (depth > k_max_depth) return false;
        for (const auto id : smart_playlist_dependencies(group)) {
            if (active.count(id) != 0) {
                culprit = id;
                return true;
            }
            if (done.count(id) != 0) continue;
            const auto entry = playlists_by_id.value(QString::number(id));
            QJsonObject payload;
            if (entry.isObject()) {
                const auto object = entry.toObject();
                const auto nested = object.value(QLatin1String("smart_playlist_rules"));
                // A whole playlist payload works as well as its rules object.
                payload = nested.isObject() ? nested.toObject() : object;
            }
            if (!payload.contains(QLatin1String("rules"))) {
                done.insert(id);
                continue;
            }
            active.insert(id);
            if (visit(parse_smart_rules(payload), depth + 1)) return true;
            active.erase(id);
            done.insert(id);
        }
        return false;
    };
    if (visit(root, 0)) return culprit;
    return std::nullopt;
}

QStringList smart_playlist_preset_names() {
    // localPlaylists.py:366 keeps these names German in both languages.
    return {QStringLiteral("Meistgehörte Titel"), QStringLiteral("Zuletzt geladene Podcasts"),
            QStringLiteral("Längste Titel")};
}

QJsonObject smart_playlist_preset(const QString& name) {
    // local_playlists.py:220-232.
    QJsonObject prefs{{QStringLiteral("live_update"), true},
                      {QStringLiteral("check_rules"), false},
                      {QStringLiteral("check_limits"), true},
                      {QStringLiteral("limit_type"), 3},
                      {QStringLiteral("limit_sort"), 0x14},
                      {QStringLiteral("limit_value"), 25},
                      {QStringLiteral("match_checked_only"), false}};
    QJsonArray rules;
    QJsonObject payload{{QStringLiteral("Title"), name},
                        {QStringLiteral("sort_order"), 1}};
    if (name == QStringLiteral("Meistgehörte Titel")) {
        prefs.insert(QStringLiteral("check_rules"), true);
        rules.append(QJsonObject{{QStringLiteral("field_id"), 0x16},
                                 {QStringLiteral("action_id"), 0x10},
                                 {QStringLiteral("from_value"), 0},
                                 {QStringLiteral("to_value"), 0}});
    } else if (name == QLatin1String("Zuletzt geladene Podcasts")) {
        prefs.insert(QStringLiteral("check_rules"), true);
        prefs.insert(QStringLiteral("limit_sort"), 0x10);
        rules.append(QJsonObject{{QStringLiteral("field_id"), 0x3C},
                                 {QStringLiteral("action_id"), 1},
                                 {QStringLiteral("from_value"), 4},
                                 {QStringLiteral("to_value"), 4}});
    } else if (name == QStringLiteral("Längste Titel")) {
        prefs.insert(QStringLiteral("check_limits"), false);
        // Duration ordering is membership order, not a rule (local_playlists.py:163).
        payload.insert(QStringLiteral("local_order"), QStringLiteral("longest"));
    }
    payload.insert(QStringLiteral("smart_playlist_data"), prefs);
    payload.insert(QStringLiteral("smart_playlist_rules"),
                   QJsonObject{{QStringLiteral("conjunction"), QStringLiteral("AND")},
                               {QStringLiteral("rules"), rules}});
    return payload;
}
namespace {

QString field_name(std::uint32_t field_id) {
    const auto* info = smart_field(field_id);
    if (info != nullptr) return info->name;
    return QStringLiteral("Field 0x") + QString::number(field_id, 16).toUpper();
}

QString action_label(std::uint32_t field_id, std::uint32_t action_id) {
    for (const auto& action : smart_actions(field_id))
        if (action.id == action_id) return action.label_en;
    return QStringLiteral("action 0x") + QString::number(action_id, 16).toUpper();
}

QString choice_label(std::uint32_t field_id, std::uint64_t value) {
    for (const auto& choice : smart_field_choices(field_id))
        if (static_cast<std::uint64_t>(choice.value) == value) return choice.label;
    return QStringLiteral("raw value %1").arg(static_cast<qint64>(value));
}

QString date_text(std::uint64_t mac_seconds) {
    const auto unix_seconds = smart_unix_from_mac(mac_seconds);
    if (!unix_seconds) return QStringLiteral("-");
    return QDateTime::fromSecsSinceEpoch(*unix_seconds, QTimeZone::UTC).toString(Qt::ISODate);
}

QString unit_label(std::uint64_t seconds) {
    for (const auto& unit : smart_date_units())
        if (static_cast<std::uint64_t>(unit.seconds) == seconds) return unit.label_en;
    return QStringLiteral("%1 s").arg(static_cast<qint64>(seconds));
}

void append_group_lines(const SmartRuleGroup& group, QStringList& lines, const QString& indent,
                        int depth) {
    if (depth > k_max_depth) return;
    for (const auto& entry : group.entries) {
        if (entry.is_group && entry.group) {
            lines << indent + QStringLiteral("%1:").arg(entry.group->conjunction);
            append_group_lines(*entry.group, lines, indent + QStringLiteral("  "), depth + 1);
        } else {
            lines << indent + smart_rule_text(entry.rule);
        }
    }
}

} // namespace




QString smart_rule_text(const SmartRule& rule) {
    // formatters.py format_smart_rule in the reference's order: choice fields
    // first, then the field type.
    const auto field = field_name(rule.field_id);
    const auto action = action_label(rule.field_id, rule.action_id);
    const auto* info = smart_field(rule.field_id);
    const auto type = info != nullptr ? info->type : SmartFieldType::unknown;

    if (info != nullptr && info->choice) {
        if (rule.field_id == 0x28) {
            // The stored playlists are not in the choice table; the value is the id.
            return QStringLiteral("%1 %2 (Playlist ID: %3)")
                .arg(field, action, QString::number(smart_signed_i64(rule.from_value)));
        }
        return QStringLiteral("%1 %2 %3").arg(field, action,
                                              choice_label(rule.field_id, rule.from_value));
    }

    switch (type) {
    case SmartFieldType::string:
        return QStringLiteral("%1 %2 \"%3\"").arg(field, action, rule.string_value);
    case SmartFieldType::date:
        if (smart_action_is_relative_date(rule.action_id)) {
            const auto count =
                smart_relative_date_count(rule.from_date, rule.from_value, rule.from_units);
            if (count == 0) return QStringLiteral("%1 %2").arg(field, action);
            if (rule.from_units != 0)
                return QStringLiteral("%1 %2 %3 %4")
                    .arg(field, action, QString::number(count), unit_label(rule.from_units));
            return QStringLiteral("%1 %2 %3").arg(field, action, QString::number(count));
        }
        if (smart_action_is_range(rule.action_id))
            return QStringLiteral("%1 %2 %3 - %4")
                .arg(field, action, date_text(rule.from_value), date_text(rule.to_value));
        if (rule.from_value != 0)
            return QStringLiteral("%1 %2 %3").arg(field, action, date_text(rule.from_value));
        return QStringLiteral("%1 %2").arg(field, action);
    case SmartFieldType::boolean:
        return QStringLiteral("%1 %2").arg(field, action);
    case SmartFieldType::binary_and:
        return QStringLiteral("%1 %2 %3").arg(field, action,
                                              choice_label(rule.field_id, rule.from_value));
    case SmartFieldType::integer:
    case SmartFieldType::playlist:
    case SmartFieldType::unknown:
        break;
    }
    if (smart_action_is_range(rule.action_id))
        return QStringLiteral("%1 is in the range %2 - %3")
            .arg(field, QString::number(smart_display_number(rule.field_id, rule.from_value)),
                 QString::number(smart_display_number(rule.field_id, rule.to_value)));
    return QStringLiteral("%1 %2 %3")
        .arg(field, action,
             QString::number(smart_display_number(rule.field_id, rule.from_value)));
}

QStringList smart_rules_summary(const SmartRuleGroup& rules, const SmartPreferences& prefs) {
    // formatters.py format_smart_rules_summary.
    QStringList lines;
    QStringList parts;
    if (prefs.live_update) parts << QStringLiteral("Live updating");
    if (prefs.match_checked_only) parts << QStringLiteral("Checked items only");
    if (!parts.isEmpty()) lines << parts.join(QStringLiteral(" \u00b7 "));
    if (prefs.check_limits) {
        auto type = QStringLiteral("items");
        for (const auto& kind : smart_limit_types())
            if (kind.id == prefs.limit_type) type = kind.label_en;
        auto sort = QStringLiteral("random");
        for (const auto& value : smart_limit_sorts())
            if (value.id == prefs.limit_sort) sort = value.label_en;
        lines << QStringLiteral("Limit to %1 %2, selected by %3")
                     .arg(prefs.limit_value)
                     .arg(type, sort);
    }
    if (!rules.entries.empty()) {
        lines << QStringLiteral("Match %1 of the following:").arg(rules.conjunction);
        append_group_lines(rules, lines, QStringLiteral("  "), 0);
    }
    return lines;
}

} // namespace deintunes::desktop::qt


