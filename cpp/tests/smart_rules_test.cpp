// SPDX-License-Identifier: MIT
// The authoring vocabulary and the rule payload of a smart playlist
// (itunesdb_shared/mhod_defs.py:422-750, gui/widgets/playlistEditor.py:116-302,
// application/local_playlists.py:135-232).
#include "smart_rules.hpp"

#include <algorithm>
#include <QJsonArray>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void vocabulary() {
    // playlistEditor.py:116-123 — the dropdown the editor fills.
    const auto& fields = smart_fields();
    require(fields.size() == 50, "the field dropdown lost entries");
    require(fields.front().id == 0x02 && fields.back().id == 0xA1,
            "the dropdown order does not match _FIELD_OPTION_IDS");
    const auto* title = smart_field(0x02);
    require(title != nullptr && title->name == QLatin1String("Song Name") &&
                title->label_de == QLatin1String("Name"),
            "the song name field or its German label is wrong");
    require(smart_field(0x03)->label_de == QLatin1String("Album"),
            "a field without an override must fall back to the English name");
    require(smart_field(0x22) == nullptr, "an unknown field was reported as known");

    // SPL_AUTHORABLE_FIELD_IDS removes Podcast, TV Show and Season Number; the
    // remaining host keys are authorable.
    for (const auto id : {0x39u, 0x3Eu, 0x3Fu, 0x59u, 0x5Au, 0x86u, 0x9Au, 0x9Cu})
        require(!smart_field(id)->authorable, "a non-evaluable field is offered");
    for (const auto id : {0x02u, 0x19u, 0x28u, 0x3Cu, 0x45u, 0x85u})
        require(smart_field(id)->authorable, "an evaluable field is refused");
    for (const auto id : {0x28u, 0x3Cu, 0x85u, 0x86u, 0x9Au, 0x9Cu})
        require(smart_field(id)->choice, "a choice field is offered as free text");
    require(!smart_field(0x02)->choice, "a free-text field became a choice field");

    require(smart_actions(0x02).size() == 6, "the string actions are incomplete");
    require(smart_actions(0x19).size() == 6, "the integer actions are incomplete");
    require(smart_actions(0x10).size() == 8, "the date actions are incomplete");
    require(smart_actions(0x1D).size() == 2, "the boolean actions are incomplete");
    // iTunes offers the negated range for numbers and dates ("is not in the range"),
    // and the device has an action of its own for it (0x02000100).
    for (const auto id : {0x19u, 0x10u}) {
        const auto& actions = smart_actions(id);
        const auto negated = std::find_if(actions.begin(), actions.end(), [](const auto& action) {
            return action.id == 0x02000100u;
        });
        require(negated != actions.end() &&
                    negated->label_en == QLatin1String("is not in the range") &&
                    negated->label_de == QStringLiteral("ist nicht im Bereich"),
                "the negated range action is missing");
    }
    require(smart_actions(0x28).size() == 2 && smart_actions(0x28)[0].id == 0x00000001u,
            "the playlist field must offer is / is not");
    // An unauthorable text field still offers its string actions; an unknown
    // field falls back to the integer list like the reference's `case _`.
    require(smart_actions(0x9F).size() == 6, "an unauthorable text field lost its actions");
    require(smart_actions(0x77).size() == 6, "an unknown field must fall back to the integers");
    // Location uses the binary action ids but reads as is / is not.
    require(smart_actions(0x85)[0].id == 0x00000400u &&
                smart_actions(0x85)[0].label_de == QStringLiteral("ist"),
            "the location actions are wrong");
    require(smart_action_is_range(0x00000100u) && smart_action_is_range(0x02000100u) &&
                !smart_action_is_range(0x00000010u),
            "the range actions are wrong");
    require(smart_action_is_relative_date(0x00000200u) &&
                smart_action_is_relative_date(0x02000200u) &&
                !smart_action_is_relative_date(0x00000100u),
            "the relative date actions are wrong");

    // Media Kind 0x3C: only what the port writes and evaluates (no Musikvideo,
    // no Sprachmemo, no iTunes Extras — those would match nothing).
    require(smart_field_choices(0x3C).size() == 5 &&
                smart_field_choices(0x3C)[0].value == 1 &&
                smart_field_choices(0x3C)[0].label == QLatin1String("Musik") &&
                smart_field_choices(0x3C)[1].value == 2 &&
                smart_field_choices(0x3C)[1].label == QLatin1String("Film") &&
                smart_field_choices(0x3C)[2].value == 0x40 &&
                smart_field_choices(0x3C)[3].value == 4 &&
                smart_field_choices(0x3C)[4].value == 8,
            "the media kind choices are wrong");
    require(smart_field_choices(0x02).empty(), "a text field must not offer choices");
    require(smart_limit_types().size() == 5 && smart_limit_types()[0].id == 3,
            "the limit types are wrong");
    require(smart_limit_sorts().size() == 13 && smart_limit_sorts()[0].id == 0x02u,
            "the limit sorts are wrong");
    require(smart_date_units().size() == 3 && smart_date_units()[0].seconds == 86400,
            "the date units are wrong");
    std::cout << "vocabulary ok: " << fields.size() << " fields\n";
}

void conversions() {
    // The rating is stored in steps of 20 and shown as stars.
    require(smart_rating_stars(0) == 0 && smart_rating_stars(100) == 5 &&
                smart_rating_stars(140) == 5 && smart_rating_stars(39) == 1,
            "the rating conversion is wrong");
    require(smart_rating_raw(3) == 60 && smart_rating_raw(3, true) == 69 &&
                smart_rating_raw(9) == 100,
            "the raw rating conversion is wrong");
    require(smart_size_megabytes(5 * 1024 * 1024 + 512) == 5 &&
                smart_size_bytes(7) == 7ULL * 1024 * 1024 && smart_size_bytes(-3) == 0,
            "the size conversion is wrong");
    require(smart_display_number(0x19, 80) == 4 && smart_display_number(0x0C, 2 * 1024 * 1024) == 2 &&
                smart_display_number(0x16, 42) == 42,
            "the field-specific display value is wrong");
    require(smart_raw_number(0x19, 4) == 80 && smart_raw_number(0x0C, 2) == 2ULL * 1024 * 1024 &&
                smart_raw_number(0x16, 42) == 42,
            "the field-specific raw value is wrong");
    // A relative date keeps its count either in from_date or in from_value/units.
    require(smart_relative_date_count(-7, 0, 86400) == 7, "from_date must win");
    require(smart_relative_date_count(0, 14 * 86400, 86400) == 14,
            "from_value must be reduced by the unit");
    require(smart_relative_date_count(0, 5, 0) == 5, "a bare count must stay a count");
    const auto signed_value = smart_signed_i64(0xFFFFFFFFFFFFFFFFULL);
    require(signed_value == -1, "a two's complement value must be signed");
    require(smart_unix_from_mac(0) == std::nullopt, "an unset date must stay unset");
    require(*smart_unix_from_mac(smart_mac_start(1700000000)) == 1700000000,
            "the device timestamp does not round-trip");
    require(smart_mac_end(1700000000) == smart_mac_start(1700000000) + 86399,
            "the end of day is wrong");
    std::cout << "conversions ok\n";
}

void payload_round_trip() {
    // A rating range with a key the port does not interpret, and a nested OR
    // group that carries its own identity in the wrapper.
    QJsonObject rating{{QStringLiteral("field_id"), 0x19},
                       {QStringLiteral("action_id"), 0x100},
                       {QStringLiteral("from_value"), 20},
                       {QStringLiteral("to_value"), 49},
                       {QStringLiteral("unk052"), 7},
                       {QStringLiteral("field"), QStringLiteral("Rating")},
                       {QStringLiteral("field_type"), 2}};
    QJsonObject nested_rules{{QStringLiteral("conjunction"), QStringLiteral("OR")},
                             {QStringLiteral("rules"),
                              QJsonArray{QJsonObject{
                                  {QStringLiteral("field_id"), 0x02},
                                  {QStringLiteral("action_id"), 0x01000002},
                                  {QStringLiteral("string_value"), QStringLiteral("Live")}}}}};
    QJsonObject wrapper{{QStringLiteral("field_id"), 0},
                        {QStringLiteral("action_id"), 1},
                        {QStringLiteral("group_marker"), 0x01000000},
                        {QStringLiteral("group"), nested_rules}};
    QJsonObject payload{{QStringLiteral("conjunction"), QStringLiteral("AND")},
                        {QStringLiteral("rules"), QJsonArray{rating, wrapper}},
                        {QStringLiteral("version_word"), 0x00010001}};

    const auto document = parse_smart_rules(payload);
    require(document.conjunction == QLatin1String("AND") && document.entries.size() == 2,
            "the document was not read");
    require(!document.entries[0].is_group && document.entries[0].rule.field_id == 0x19 &&
                document.entries[0].rule.from_value == 20 &&
                document.entries[0].rule.to_value == 49,
            "the rating rule was not read");
    require(document.entries[0].rule.extra.value(QLatin1String("unk052")).toInteger() == 7,
            "an uninterpreted key was dropped");
    require(!document.entries[0].rule.extra.contains(QLatin1String("field_type")),
            "the derived display keys must not be kept");
    require(document.entries[1].is_group && document.entries[1].group &&
                document.entries[1].group->conjunction == QLatin1String("OR") &&
                document.entries[1].group->entries.size() == 1 &&
                document.entries[1].group->extra.value(QLatin1String("group_marker"))
                        .toInteger() == 0x01000000,
            "the nested group or its identity was lost");
    require(document.extra.value(QLatin1String("version_word")).toInteger() == 0x00010001,
            "a root key was dropped");

    const auto written = smart_rules_json(document);
    require(written.value(QLatin1String("conjunction")).toString() == QLatin1String("AND"),
            "the conjunction was not written");
    const auto rules = written.value(QLatin1String("rules")).toArray();
    require(rules.size() == 2 && rules.at(1).toObject().contains(QLatin1String("group")),
            "the nested group was not written as a wrapper");
    const auto again = parse_smart_rules(written);
    require(again.entries.size() == 2 && again.entries[1].group &&
                again.entries[1].group->entries.size() == 1 &&
                again.entries[1].group->entries[0].rule.string_value == QLatin1String("Live"),
            "the document does not survive a round trip");
    require(again.entries[0].rule.extra.value(QLatin1String("unk052")).toInteger() == 7,
            "unk052 did not survive the round trip");

    // A malformed payload yields an empty group instead of throwing.
    const auto broken = parse_smart_rules(QJsonObject{{QStringLiteral("rules"), 5}});
    require(broken.entries.empty() && broken.conjunction == QLatin1String("AND"),
            "a malformed payload must yield an empty document");
    std::cout << "payload ok: " << smart_rule_nodes(document).size() << " rules\n";
}

void preferences() {
    const auto defaults = parse_smart_preferences(QJsonObject{});
    require(defaults.live_update && defaults.check_rules && !defaults.check_limits &&
                defaults.limit_type == 3 && defaults.limit_sort == 2 &&
                defaults.limit_value == 25,
            "the preference defaults differ from SmartPreferences");
    const auto stored = parse_smart_preferences(QJsonObject{
        {QStringLiteral("live_update"), false},
        {QStringLiteral("check_limits"), true},
        {QStringLiteral("limit_type"), 2},
        {QStringLiteral("limit_sort"), static_cast<qint64>(0x80000014)},
        {QStringLiteral("limit_value"), 500},
        {QStringLiteral("match_checked_only"), true},
        {QStringLiteral("limit_sort_name"), QStringLiteral("least often played")}});
    require(!stored.live_update && stored.check_limits && stored.limit_type == 2 &&
                stored.limit_sort == 0x80000014u && stored.limit_value == 500 &&
                stored.match_checked_only,
            "the stored preferences were not read");
    require(stored.extra.isEmpty(), "the derived limit labels must not be kept");
    const auto written = smart_preferences_json(stored);
    require(written.value(QLatin1String("limit_sort")).toInteger() == 0x80000014LL &&
                written.value(QLatin1String("limit_value")).toInteger() == 500,
            "the preferences were not written back");
    std::cout << "preferences ok\n";
}
void dependencies() {
    // A rule that references another playlist, once inside a nested group.
    const auto make = [](std::int64_t id) {
        return QJsonObject{{QStringLiteral("field_id"), 0x28},
                           {QStringLiteral("action_id"), 1},
                           {QStringLiteral("from_value"), id},
                           {QStringLiteral("to_value"), id}};
    };
    QJsonArray inner_rules;
    inner_rules.append(make(12));
    inner_rules.append(make(11));
    QJsonObject inner{{QStringLiteral("conjunction"), QStringLiteral("OR")},
                      {QStringLiteral("rules"), inner_rules}};
    QJsonObject wrapper{{QStringLiteral("group"), inner}};
    QJsonArray root_rules;
    root_rules.append(make(11));
    root_rules.append(wrapper);
    QJsonObject group{{QStringLiteral("conjunction"), QStringLiteral("AND")},
                      {QStringLiteral("rules"), root_rules}};
    const auto document = parse_smart_rules(group);
    const auto ids = smart_playlist_dependencies(document);
    require(ids.size() == 2 && ids[0] == 11 && ids[1] == 12,
            "the playlist dependencies are wrong");
    require(smart_rule_nodes(document).size() == 3, "the rule walk lost a nested rule");

    // No cycle: 11 and 12 are leaves.
    QJsonObject leaves;
    leaves.insert(QStringLiteral("11"),
                  QJsonObject{{QStringLiteral("rules"), QJsonArray{}}});
    leaves.insert(QStringLiteral("12"),
                  QJsonObject{{QStringLiteral("smart_playlist_rules"),
                               QJsonObject{{QStringLiteral("rules"), QJsonArray{}}}}});
    require(!smart_playlist_cycle(document, leaves), "a plain reference was read as a cycle");

    // 11 refers to 13, and 13 refers back to 11.
    QJsonObject loop;
    loop.insert(QStringLiteral("11"),
                QJsonObject{{QStringLiteral("rules"), QJsonArray{make(13)}}});
    loop.insert(QStringLiteral("13"),
                QJsonObject{{QStringLiteral("rules"), QJsonArray{make(11)}}});
    const auto culprit = smart_playlist_cycle(document, loop);
    require(culprit.has_value() && *culprit == 11, "the cycle was not detected");
    // A missing dependency is not a cycle; the caller reports that separately.
    require(!smart_playlist_cycle(document, QJsonObject{}), "a missing playlist is not a cycle");
    std::cout << "dependencies ok\n";
}

void presets() {
    const auto names = smart_playlist_preset_names();
    require(names.size() == 3 && names[0] == QStringLiteral("Meistgehörte Titel"),
            "the preset names changed");
    const auto played = smart_playlist_preset(names[0]);
    require(played.value(QStringLiteral("Title")).toString() == names[0],
            "the preset carries no title");
    require(played.value(QStringLiteral("sort_order")).toInteger() == 1,
            "the preset sort order is wrong");
    const auto played_rules =
        played.value(QStringLiteral("smart_playlist_rules")).toObject().value(
            QStringLiteral("rules")).toArray();
    require(played_rules.size() == 1 &&
                played_rules.at(0).toObject().value(QStringLiteral("field_id")).toInteger() == 0x16 &&
                played_rules.at(0).toObject().value(QStringLiteral("action_id")).toInteger() == 0x10,
            "the most played preset lost its rule");
    require(played.value(QStringLiteral("smart_playlist_data"))
                .toObject()
                .value(QStringLiteral("check_rules"))
                .toBool(),
            "the most played preset must check its rules");
    const auto podcasts = smart_playlist_preset(names[1]);
    require(podcasts.value(QStringLiteral("smart_playlist_data"))
                .toObject()
                .value(QStringLiteral("limit_sort"))
                .toInteger() == 0x10,
            "the podcast preset must sort by date added");
    const auto longest = smart_playlist_preset(names[2]);
    require(longest.value(QStringLiteral("local_order")).toString() == QStringLiteral("longest"),
            "the longest preset must order by duration");
    require(!longest.value(QStringLiteral("smart_playlist_data"))
                 .toObject()
                 .value(QStringLiteral("check_limits"))
                 .toBool(),
            "the longest preset must not limit");
    require(longest.value(QStringLiteral("smart_playlist_rules"))
                .toObject()
                .value(QStringLiteral("rules"))
                .toArray()
                .isEmpty(),
            "the longest preset must carry no rule");
    std::cout << "presets ok: " << names.size() << " templates\n";
}

void texts() {
    // formatters.py format_smart_rule.
    SmartRule text;
    text.field_id = 0x02;
    text.action_id = 0x01000002;
    text.string_value = QStringLiteral("Live");
    require(smart_rule_text(text) == QStringLiteral("Song Name contains \"Live\""),
            "the string rule reads wrong: " + smart_rule_text(text).toStdString());

    SmartRule range;
    range.field_id = 0x19;
    range.action_id = 0x00000100;
    range.from_value = 20;
    range.to_value = 49;
    require(smart_rule_text(range) == QStringLiteral("Rating is in the range 1 - 2"),
            "the rating range reads wrong: " + smart_rule_text(range).toStdString());

    SmartRule relative;
    relative.field_id = 0x10;
    relative.action_id = 0x00000200;
    relative.from_date = -7;
    relative.from_units = 86400;
    relative.from_value = k_spl_date_identifier;
    relative.to_value = k_spl_date_identifier;
    require(smart_rule_text(relative) == QStringLiteral("Date Added is in the last 7 days"),
            "the relative date reads wrong: " + smart_rule_text(relative).toStdString());

    SmartRule media;
    media.field_id = 0x3C;
    media.action_id = 0x00000001;
    media.from_value = 1;
    require(smart_rule_text(media) == QStringLiteral("Media Kind is Musik"),
            "the media kind rule reads wrong: " + smart_rule_text(media).toStdString());

    SmartRule playlist;
    playlist.field_id = 0x28;
    playlist.action_id = 0x00000001;
    playlist.from_value = 123;
    require(smart_rule_text(playlist) == QStringLiteral("Playlist is (Playlist ID: 123)"),
            "the playlist rule reads wrong: " + smart_rule_text(playlist).toStdString());

    SmartRule flag;
    flag.field_id = 0x1D;
    flag.action_id = 0x02000001;
    require(smart_rule_text(flag) == QStringLiteral("Checked no"),
            "the boolean rule reads wrong: " + smart_rule_text(flag).toStdString());

    // formatters.py format_smart_rules_summary.
    SmartPreferences prefs;
    prefs.check_limits = true;
    SmartRuleGroup group;
    group.entries.push_back(SmartRuleEntry{false, text, nullptr});
    const auto lines = smart_rules_summary(group, prefs);
    require(lines.size() == 4 && lines[0] == QStringLiteral("Live updating") &&
                lines[1] == QStringLiteral("Limit to 25 items, selected by random") &&
                lines[2] == QStringLiteral("Match AND of the following:"),
            "the summary header is wrong");
    require(lines.value(3) == QStringLiteral("  Song Name contains \"Live\""),
            "the summary does not list the rule: " + lines.value(3).toStdString());

    SmartRuleEntry nested;
    nested.is_group = true;
    nested.group = std::make_shared<SmartRuleGroup>();
    nested.group->conjunction = QStringLiteral("OR");
    nested.group->entries.push_back(SmartRuleEntry{false, media, nullptr});
    SmartRuleGroup outer;
    outer.entries.push_back(nested);
    const auto nested_lines = smart_rules_summary(outer, SmartPreferences{});
    require(nested_lines.value(2) == QStringLiteral("  OR:") &&
                nested_lines.value(3) == QStringLiteral("    Media Kind is Musik"),
            "a nested group is not indented");
    std::cout << "texts ok\n";
}

} // namespace

int main() {
    try {
        vocabulary();
        conversions();
        payload_round_trip();
        preferences();
        dependencies();
        presets();
        texts();
    } catch (const std::exception& failure) {
        std::cerr << "smart-rules: " << failure.what() << "\n";
        return 1;
    }
    return 0;
}



