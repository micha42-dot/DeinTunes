// SPDX-License-Identifier: MIT
// Authoring vocabulary and the portable rule payload of a smart playlist.
//
// Reference: itunesdb_shared/mhod_defs.py:422-750 (SPL_FIELD_MAP, SPL_ACTION_MAP,
// SPL_FIELD_TYPE_MAP, SPL_HOST_*_FIELD_KEYS, SPL_AUTHORABLE_FIELD_IDS,
// SPL_CHOICE_*, SPL_DATE_UNITS_MAP) and gui/widgets/playlistEditor.py:116-302
// (the dropdown tables, the label overrides and the value conversions).
//
// The payload itself is the one application/local_playlists.py writes:
//   {"smart_playlist_rules": {"conjunction": "AND", "rules": [ {..}, {"group": {..}} ]},
//    "smart_playlist_data":  {"live_update": true, "check_rules": true, ...}}
// This unit only reads and writes that payload; the editor dialog and the
// evaluation of a stored playlist are separate.
#pragma once
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace deintunes::desktop::qt {

// field_base.py MAC_EPOCH_OFFSET: device timestamps count from 1904-01-01 UTC.
inline constexpr std::int64_t k_mac_epoch_offset = 2082844800LL;
// mhod_defs.py:521 — both value slots of a relative-date rule carry this marker.
inline constexpr std::uint64_t k_spl_date_identifier = 0x2DAE2DAE2DAE2DAEULL;

// libgpod ItdbSPLFieldType (mhod_defs.py:524-530); the values are the on-disk
// type numbers, so they are kept as-is.
enum class SmartFieldType : std::uint8_t {
    string = 1, integer = 2, boolean = 3, date = 4, playlist = 5, unknown = 6, binary_and = 7,
};

// One entry of the editor's field dropdown, in the reference's order
// (playlistEditor.py:116-123). `label_de` is the localized override; fields
// without one fall back to the English name, like FIELD_DEFS does.
struct SmartFieldInfo {
    std::uint32_t id = 0;
    QString name;
    QString label_de;
    SmartFieldType type = SmartFieldType::string;
    // SPL_AUTHORABLE_FIELD_IDS: the port can compute this field's membership.
    bool authorable = false;
    // SPL_CHOICE_FIELD_IDS: the value is picked from a menu, not typed.
    bool choice = false;
};
const std::vector<SmartFieldInfo>& smart_fields();
// Nothing when the field is not in the editor's dropdown of a known database.
const SmartFieldInfo* smart_field(std::uint32_t id);

struct SmartActionInfo {
    std::uint32_t id = 0;
    QString label_de;
    QString label_en;
};
// The actions playlistEditor.py:886-905 offers for this field's type. An unknown
// field yields the integer list, exactly like the reference's `case _`.
const std::vector<SmartActionInfo>& smart_actions(std::uint32_t field_id);
// "is in the range" (0x00000100 / 0x02000100): a second value is shown.
bool smart_action_is_range(std::uint32_t action_id);
// "is in the last" / "not in the last": count + unit instead of a date.
bool smart_action_is_relative_date(std::uint32_t action_id);

struct SmartChoiceInfo {
    std::int64_t value = 0;
    QString label;
};
// SPL_CHOICE_VALUE_MAP for this field; empty for a free-text field. The playlist
// field (0x28) has no table — its choices are the stored playlists.
const std::vector<SmartChoiceInfo>& smart_field_choices(std::uint32_t field_id);

struct SmartLimitKind {
    int id = 0;
    QString label_de;
    QString label_en;
};
const std::vector<SmartLimitKind>& smart_limit_types();
struct SmartLimitSort {
    std::uint32_t id = 0;
    QString label_de;
    QString label_en;
};
const std::vector<SmartLimitSort>& smart_limit_sorts();

// The "Anzeigereihenfolge" of a playlist: how its members are ordered on the
// device and in the list. Reference: playlistEditor.py:1725-1746
// (_PLAYLIST_SORT_OPTION_IDS with _PLAYLIST_SORT_LABEL_OVERRIDES). The chosen id
// is stored as the payload's "sort_order"; 1 ("Manuell") is the default a stored
// playlist usually carries.
struct SmartSortOrder {
    int id = 1;
    QString label_de;
    QString label_en;
};
const std::vector<SmartSortOrder>& smart_sort_orders();
struct SmartDateUnit {
    std::int64_t seconds = 0;
    QString label_de;
    QString label_en;
};
const std::vector<SmartDateUnit>& smart_date_units();

// playlistEditor.py:246-302 in the same order and with the same rounding.
std::int64_t smart_signed_i64(std::uint64_t value);
int smart_rating_stars(std::uint64_t raw);
std::uint64_t smart_rating_raw(int stars, bool upper_bound = false);
std::int64_t smart_size_megabytes(std::uint64_t bytes);
std::uint64_t smart_size_bytes(std::int64_t megabytes);
// Rating and size are edited in a different unit than they are stored in; the
// other integer fields are shown 1:1.
std::int64_t smart_display_number(std::uint32_t field_id, std::uint64_t raw);
std::uint64_t smart_raw_number(std::uint32_t field_id, std::int64_t display,
                               bool upper_bound = false);
// The count a relative-date row shows, from both representations the reference
// accepts (from_date, or from_value divided by from_units).
std::int64_t smart_relative_date_count(std::int64_t from_date, std::uint64_t from_value,
                                       std::uint64_t from_units);
// Date <-> device timestamp. nullopt means "not set" (0), which the reference
// only papers over for display.
std::optional<std::int64_t> smart_unix_from_mac(std::uint64_t mac_seconds);
std::uint64_t smart_mac_start(std::int64_t unix_seconds);
std::uint64_t smart_mac_end(std::int64_t unix_seconds);

// One editable rule. The numeric slots are unsigned because a relative-date rule
// stores k_spl_date_identifier in them, while the date slots are signed because
// the reference writes the count as a negative from_date.
struct SmartRule {
    std::uint32_t field_id = 0x02;
    std::uint32_t action_id = 0x01000002;
    QString string_value;
    std::uint64_t from_value = 0, to_value = 0, from_units = 0, to_units = 0;
    std::int64_t from_date = 0, to_date = 0;
    // Keys the port does not interpret (unk052 … unk068 and anything newer),
    // kept verbatim so an edit never drops device evidence.
    QJsonObject extra;
};

struct SmartRuleGroup;
struct SmartRuleEntry {
    bool is_group = false;
    SmartRule rule;
    std::shared_ptr<SmartRuleGroup> group;
};
// A conjunction with its entries in document order: a nested group keeps its
// position instead of being sorted to the end, like the reference's _items list.
struct SmartRuleGroup {
    QString conjunction = QStringLiteral("AND");
    std::vector<SmartRuleEntry> entries;
    QJsonObject extra;
};

// smart_playlist_data (playlistEditor.py:1000-1060, local_playlists.py:220-232).
struct SmartPreferences {
    bool live_update = true, check_rules = true, check_limits = false, match_checked_only = false;
    int limit_type = 3;
    std::uint32_t limit_sort = 2;
    std::int64_t limit_value = 25;
    QJsonObject extra;
};

// local_playlists.py:38/47 JSON <-> model. A missing or malformed payload yields
// an empty group instead of throwing: the store may hold text the port does not
// understand, and an editor must not fall over it.
SmartRuleGroup parse_smart_rules(const QJsonObject& value);
// Evaluation/editor entry points reject malformed documents instead of letting
// the permissive legacy parser turn broken criteria into an empty match-all.
void validate_smart_rules_shape(const QJsonObject& value);
QJsonObject smart_rules_json(const SmartRuleGroup& value);
SmartPreferences parse_smart_preferences(const QJsonObject& value);
QJsonObject smart_preferences_json(const SmartPreferences& value);

// Every rule of the document in read order, groups flattened. Depth is capped so
// a hostile payload cannot recurse without bound.
std::vector<const SmartRule*> smart_rule_nodes(const SmartRuleGroup& root);
// Playlist ids the rules reference (field 0x28, from_value), for the dependency
// check of local_playlists.py:135-146.
std::vector<std::int64_t> smart_playlist_dependencies(const SmartRuleGroup& root);
// The first playlist id that closes a cycle, if any, given a lookup from playlist
// id (as text) to that playlist's rules. The editor refuses such a document.
std::optional<std::int64_t> smart_playlist_cycle(const SmartRuleGroup& root,
                                                 const QJsonObject& playlists_by_id);
// The three presets of local_playlists.py:220-232.
QStringList smart_playlist_preset_names();
QJsonObject smart_playlist_preset(const QString& name);

// formatters.py format_smart_rule / format_smart_rules_summary: the sentence a
// stored rule is shown as.
QString smart_rule_text(const SmartRule& rule);
QStringList smart_rules_summary(const SmartRuleGroup& rules, const SmartPreferences& prefs);

} // namespace deintunes::desktop::qt


