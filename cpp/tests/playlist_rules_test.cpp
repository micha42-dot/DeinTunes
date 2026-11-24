// SPDX-License-Identifier: MIT
// The smart playlist editor: rows, groups, limits and the payload it produces
// (gui/widgets/playlistEditor.py:440-1719).
#include "playlist_rules_dialog.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFrame>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QThread>
#include <QToolButton>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void settle() { QApplication::processEvents(QEventLoop::AllEvents, 50); }

// The editor recomputes its preview on a 200 ms timer, so a test that reads the
// line right after an edit has to let the event loop run for that long.
void settle_for(int milliseconds) {
    QElapsedTimer timer;
    timer.start();
    do {
        QApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    } while (timer.elapsed() < milliseconds);
}

TextPair german() {
    return [](const char* de, const char*) { return QString::fromUtf8(de); };
}

std::vector<PlaylistOption> options() {
    return {PlaylistOption{11, QStringLiteral("Favoriten")},
            PlaylistOption{12, QStringLiteral("Neu")}};
}

QJsonObject stored() {
    // Root always matches ALL (AND); OR only lives in nested groups.
    return QJsonObject{
        {QStringLiteral("Title"), QStringLiteral("Favoriten")},
        {QStringLiteral("playlist_id"), static_cast<qint64>(42)},
        {QStringLiteral("sort_order"), 3},
        {QStringLiteral("smart_playlist_rules"),
         QJsonObject{{QStringLiteral("conjunction"), QStringLiteral("AND")},
                     {QStringLiteral("rules"),
                      QJsonArray{QJsonObject{
                          {QStringLiteral("field_id"), 0x02},
                          {QStringLiteral("action_id"), 0x01000002},
                          {QStringLiteral("string_value"), QStringLiteral("Live")}}}}}},
        {QStringLiteral("smart_playlist_data"),
         QJsonObject{{QStringLiteral("live_update"), false},
                     {QStringLiteral("check_limits"), true},
                     {QStringLiteral("limit_type"), 4},
                     {QStringLiteral("limit_sort"), static_cast<qint64>(0x14)},
                     {QStringLiteral("limit_value"), 10}}}};
}

void stored_payload() {
    SmartPlaylistDialog dialog(options(), german());
    dialog.set_payload(stored());
    settle();

    require(dialog.findChild<QLineEdit*>(QStringLiteral("smartPlaylistTitle"))->text() ==
                QStringLiteral("Favoriten"),
            "the stored title was not loaded");
    // Head line: "Entspricht [Alle Medien|Musik|..] für die folgenden Kriterien:".
    require(dialog.findChild<QCheckBox*>(QStringLiteral("smartMatchRules")) != nullptr &&
                dialog.findChild<QComboBox*>(QStringLiteral("smartMediaKind")) != nullptr &&
                dialog.findChild<QLabel*>(QStringLiteral("smartRulesMatchTail")) != nullptr,
            "the rules panel has no iTunes match sentence");
    require(dialog.findChild<QSpinBox*>(QStringLiteral("smartLimitValue"))->value() == 10,
            "the limit value was not loaded");
    require(!dialog.findChild<QCheckBox*>(QStringLiteral("smartLiveUpdate"))->isChecked(),
            "the live update flag was not loaded");

    const auto back = dialog.payload();
    require(back.value(QStringLiteral("playlist_id")).toInteger() == 42,
            "a stored playlist_id must survive the editor");
    require(back.value(QStringLiteral("sort_order")).toInteger() == 3,
            "a stored sort_order must survive the editor");
    const auto rules =
        parse_smart_rules(back.value(QStringLiteral("smart_playlist_rules")).toObject());
    require(rules.conjunction == QLatin1String("AND") && rules.entries.size() == 1,
            "the stored rules were not kept");
    require(rules.entries[0].rule.string_value == QStringLiteral("Live"),
            "the stored rule value was lost");
    const auto prefs =
        parse_smart_preferences(back.value(QStringLiteral("smart_playlist_data")).toObject());
    require(prefs.check_limits && prefs.limit_type == 4 && prefs.limit_sort == 0x14u &&
                prefs.limit_value == 10 && !prefs.live_update,
            "the stored preferences were not kept");
    std::cout << "stored payload ok\n";
}

void editing_rows() {
    SmartPlaylistDialog dialog(options(), german());
    dialog.set_payload(QJsonObject{});
    dialog.add_rule(SmartRule{});
    settle();
    auto* title = dialog.findChild<QLineEdit*>(QStringLiteral("smartPlaylistTitle"));
    auto* buttons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("smartPlaylistButtons"));
    require(buttons != nullptr && !buttons->button(QDialogButtonBox::Ok)->isEnabled(),
            "a playlist without a title must not be storable");
    title->setText(QStringLiteral("Neu"));
    settle();
    require(buttons->button(QDialogButtonBox::Ok)->isEnabled(),
            "the dialog stays blocked after a title");

    // The first row starts as a string rule; typing into it reaches the payload.
    auto* row = dialog.findChild<QLineEdit*>(QStringLiteral("smartRuleValue"));
    require(row != nullptr, "a string rule must offer a text value");
    row->setText(QStringLiteral("Jazz"));
    settle();
    auto payload = dialog.payload();
    auto rules =
        parse_smart_rules(payload.value(QStringLiteral("smart_playlist_rules")).toObject());
    require(rules.entries.size() == 1 && rules.entries[0].rule.field_id == 0x02 &&
                rules.entries[0].rule.action_id == 0x01000002 &&
                rules.entries[0].rule.string_value == QStringLiteral("Jazz"),
            "the typed rule did not reach the payload");
    auto* operation = dialog.findChild<QComboBox*>("smartRuleAction");
    operation->setCurrentIndex(operation->findData(0x01000001u));
    require(parse_smart_rules(dialog.payload().value("smart_playlist_rules").toObject()).entries[0].rule.string_value == "Jazz",
            "Changing the operator discarded the value typed into the rule");
    require(payload.value(QStringLiteral("sort_order")).toInteger() == 1,
            "a new playlist must get the reference's sort order");
    require(!payload.contains(QStringLiteral("playlist_id")),
            "a new playlist must not invent an id");

    // "Add rule" adds a second row to the open group: iTunes' round "+" adds a
    // criterion, the "…" button groups them.
    auto* add = dialog.findChild<QToolButton*>(QStringLiteral("smartRuleAdd"));
    require(add != nullptr, "the editor has no add-rule button");
    add->click();
    settle();
    rules = parse_smart_rules(
        dialog.payload().value(QStringLiteral("smart_playlist_rules")).toObject());
    require(rules.entries.size() == 2, "the second rule did not appear");

    // "Add group" adds a nested OR group.
    auto* add_group = dialog.findChild<QToolButton*>(QStringLiteral("smartRuleAddGroup"));
    require(add_group != nullptr, "the editor has no add-group button");
    add_group->click();
    settle();
    rules = parse_smart_rules(
        dialog.payload().value(QStringLiteral("smart_playlist_rules")).toObject());
    require(rules.entries.size() == 3 && rules.entries[2].is_group &&
                rules.entries[2].group != nullptr &&
                rules.entries[2].group->conjunction == QLatin1String("OR"),
            "the nested group did not appear");
    std::cout << "rows ok\n";
}

void field_conversion() {
    // A rating range is edited in stars and stored in steps of 20.
    SmartPlaylistDialog dialog(options(), german());
    QJsonObject payload{
        {QStringLiteral("Title"), QStringLiteral("Wertung")},
        {QStringLiteral("smart_playlist_rules"),
         QJsonObject{{QStringLiteral("conjunction"), QStringLiteral("AND")},
                     {QStringLiteral("rules"),
                      QJsonArray{QJsonObject{{QStringLiteral("field_id"), 0x19},
                                             {QStringLiteral("action_id"), 0x100},
                                             {QStringLiteral("from_value"), 20},
                                             {QStringLiteral("to_value"), 49}}}}}}};
    dialog.set_payload(payload);
    settle();
    const auto rules = parse_smart_rules(
        dialog.payload().value(QStringLiteral("smart_playlist_rules")).toObject());
    require(rules.entries.size() == 1 && rules.entries[0].rule.from_value == 20 &&
                rules.entries[0].rule.to_value == 49,
            "the rating range does not survive the editor");
    const auto spins = dialog.findChildren<QSpinBox*>(QStringLiteral("smartRuleValue"));
    require(spins.size() == 2 && spins[0]->value() == 1 && spins[1]->value() == 2,
            "the rating range is not shown in stars");
    std::cout << "conversion ok\n";
}

void single_column_dialog() {
    // The dialog reads like iTunes: one column with the match sentence over the
    // criteria, the limit block, two switches, OK/Cancel. No rail, no summary,
    // no preview, no display order.
    SmartPlaylistDialog dialog(options(), german());
    dialog.set_payload(QJsonObject{{QStringLiteral("Title"), QStringLiteral("Neu")}});
    settle();
    // iTunes has no column captions: one row = field/operator/value, named by
    // the match sentence above the list, not by a caption row.
    require(dialog.findChildren<QLabel*>(QStringLiteral("smartRuleColumn")).isEmpty(),
            "the criteria rows still carry column captions");
    // Head line: "Entspricht [Alle Medien|Musik|..] für die folgenden Kriterien:"
    // directly above the criteria list.
    require(dialog.findChild<QCheckBox*>(QStringLiteral("smartMatchRules")) != nullptr &&
                dialog.findChild<QComboBox*>(QStringLiteral("smartMediaKind")) !=
                    nullptr &&
                dialog.findChild<QLabel*>(QStringLiteral("smartRulesMatchTail")) != nullptr,
            "the rules panel has no iTunes match sentence");
    // No rail, no summary, no preview, no display order: iTunes shows none.
    require(dialog.findChild<QFrame*>(QStringLiteral("smartOptionsRail")) == nullptr,
            "the options rail should be gone (iTunes is single-column)");
    require(dialog.findChild<QLabel*>(QStringLiteral("smartPlaylistSummary")) == nullptr,
            "the summary line should be gone (iTunes has none)");
    require(dialog.findChild<QLabel*>(QStringLiteral("smartPlaylistPreview")) == nullptr,
            "the preview line should be gone (iTunes has none)");
    require(dialog.findChild<QComboBox*>(QStringLiteral("smartSortOrder")) == nullptr,
            "the display order should be gone (iTunes has none)");
    // The limit block sits below the criteria: switch + value + unit, then sort.
    require(dialog.findChild<QCheckBox*>(QStringLiteral("smartLimitCheck")) != nullptr &&
                dialog.findChild<QSpinBox*>(QStringLiteral("smartLimitValue")) != nullptr &&
                dialog.findChild<QComboBox*>(QStringLiteral("smartLimitType")) != nullptr &&
                dialog.findChild<QComboBox*>(QStringLiteral("smartLimitSort")) != nullptr,
            "the limit block is incomplete");
    require(dialog.findChild<QCheckBox*>(QStringLiteral("smartLiveUpdate")) != nullptr &&
                dialog.findChild<QCheckBox*>(QStringLiteral("smartCheckedOnly")) != nullptr,
            "the two switches are missing");
    require(dialog.findChild<QDialogButtonBox*>(QStringLiteral("smartPlaylistButtons")) !=
                    nullptr,
            "the dialog has no OK/Cancel buttons");
    // OK stays disabled without a title; typing enables it.
    {
        SmartPlaylistDialog empty(options(), german());
        empty.set_payload(QJsonObject{});
        settle();
        auto* empty_buttons =
            empty.findChild<QDialogButtonBox*>(QStringLiteral("smartPlaylistButtons"));
        require(empty_buttons != nullptr &&
                    !empty_buttons->button(QDialogButtonBox::Ok)->isEnabled(),
                "a playlist without a title must not be storable");
        auto* empty_title = empty.findChild<QLineEdit*>(QStringLiteral("smartPlaylistTitle"));
        require(empty_title != nullptr, "the dialog has no title field");
        empty_title->setText(QStringLiteral("Neu"));
        settle();
        require(empty_buttons->button(QDialogButtonBox::Ok)->isEnabled(),
                "the dialog stays blocked after a title");
    }
    auto* title = dialog.findChild<QLineEdit*>(QStringLiteral("smartPlaylistTitle"));
    require(title != nullptr, "the dialog has no title field");
    require(title->text() == QStringLiteral("Neu"), "the title did not survive");

    // One criterion: typing into its value reaches the payload.
    dialog.add_rule(SmartRule{});
    settle();
    auto* row = dialog.findChild<QLineEdit*>(QStringLiteral("smartRuleValue"));
    require(row != nullptr, "a string rule must offer a text value");
    row->setText(QStringLiteral("Jazz"));
    settle();
    const auto stored = dialog.payload();
    require(stored.value(QStringLiteral("Title")).toString() == QStringLiteral("Neu"),
            "the title did not reach the payload: " +
                stored.value(QStringLiteral("Title")).toString().toStdString());
    require(stored.value(QStringLiteral("smart_playlist_rules"))
                    .toObject()[QStringLiteral("conjunction")] == QStringLiteral("AND"),
            "the default conjunction should be AND");
    // sort_order stays 1 ("Manuell") like a stored regular playlist.
    require(stored.value(QStringLiteral("sort_order")).toInteger() == 1,
            "the sort order should stay 1 (no display order)");

    // "Add rule" adds a second row to the open group: iTunes' round "+" adds a
    // criterion, the group button nests them.
    auto* add = dialog.findChild<QToolButton*>(QStringLiteral("smartRuleAdd"));
    require(add != nullptr, "the editor has no add-rule button");
    add->click();
    settle();
    require(dialog.findChildren<QLineEdit*>(QStringLiteral("smartRuleValue")).size() >= 1,
            "the second rule did not appear");

    // "Add group" adds a nested OR group.
    auto* add_group = dialog.findChild<QToolButton*>(QStringLiteral("smartRuleAddGroup"));
    require(add_group != nullptr, "the editor has no add-group button");
    add_group->click();
    settle();
    const auto grouped = dialog.payload()
                             .value(QStringLiteral("smart_playlist_rules"))
                             .toObject()[QStringLiteral("rules")]
                             .toArray();
    require(grouped.size() >= 2 && grouped.last().toObject().contains(QStringLiteral("group")) &&
                grouped.last().toObject()[QStringLiteral("group")].toObject().contains(
                    QStringLiteral("conjunction")),
            "nesting a group did not reach the payload");
    std::cout << "single column ok\n";
}

void loaded_rule_controls_and_preferences() {
    auto payload = stored();
    auto prefs = payload.value("smart_playlist_data").toObject();
    prefs.insert("check_rules", false); prefs.insert("future_preference", 47);
    payload.insert("smart_playlist_data", prefs);
    auto rules = payload.value("smart_playlist_rules").toObject();
    rules.insert("future_group", 29); payload.insert("smart_playlist_rules", rules);
    SmartPlaylistDialog dialog(options(), german()); dialog.set_payload(payload); dialog.show(); settle();
    auto* match = dialog.findChild<QCheckBox*>("smartMatchRules");
    require(match && !match->isChecked() && !dialog.findChild<QComboBox*>("smartMediaKind")->isEnabled(),
            "Stored Match policy is invisible or ignored by the controls");
    require(!dialog.payload().value("smart_playlist_data").toObject().value("check_rules").toBool(),
            "Opening the editor changed the stored Match policy");
    match->setChecked(true);
    auto* add = dialog.findChild<QToolButton*>("smartRuleAddRow");
    require(add != nullptr, "A loaded rule has no + control"); add->click(); settle();
    const auto result = dialog.payload();
    require(parse_smart_rules(result.value("smart_playlist_rules").toObject()).entries.size() == 2,
            "The + on a stored rule does not insert a rule");
    require(result.value("smart_playlist_data").toObject().value("check_rules").toBool() &&
            result.value("smart_playlist_data").toObject().value("future_preference").toInt() == 47 &&
            result.value("smart_playlist_rules").toObject().value("future_group").toInt() == 29,
            "Editing discarded stored rule policy or future fields");
    auto* limited = dialog.findChild<QCheckBox*>("smartLimitCheck"); limited->setChecked(false);
    require(dialog.findChild<QCheckBox*>("smartCheckedOnly")->isEnabled(),
            "Checked-only must remain independent of the Limit option");
    require(!dialog.findChild<QComboBox*>("smartLimitSort")->isEnabled(), "Unlimited playlists keep their limit sorting enabled");
    limited->setChecked(true);
    require(dialog.findChild<QComboBox*>("smartLimitSort")->isEnabled(), "Limit sorting does not follow its checkbox");
    const auto* number_editor = dialog.findChild<QSpinBox*>("smartLimitValue")->findChild<QLineEdit*>();
    require(number_editor && number_editor->textMargins().left() == 8,
            "Numeric input text does not share the ordinary input inset");
}

void media_header_roundtrip() {
    auto payload = stored();
    auto group = parse_smart_rules(payload.value("smart_playlist_rules").toObject());
    SmartRuleEntry media; media.rule.field_id = 0x3c; media.rule.action_id = 1;
    media.rule.from_value = media.rule.to_value = 4; media.rule.from_units = media.rule.to_units = 1;
    group.entries.insert(group.entries.begin(), media);
    payload.insert("smart_playlist_rules", smart_rules_json(group));
    SmartPlaylistDialog dialog(options(), german()); dialog.set_payload(payload); dialog.show(); settle();
    auto* header = dialog.findChild<QComboBox*>("smartMediaKind");
    require(header && header->currentData().toULongLong() == 4 && header->count() == 6,
            "The media header has missing or unsupported kinds");
    require(dialog.findChildren<QComboBox*>("smartRuleField").size() == 1,
            "The media filter is redundantly shown as a criterion");
    auto restored = parse_smart_rules(dialog.payload().value("smart_playlist_rules").toObject());
    require(restored.conjunction == "AND" && restored.entries.size() == 2 && restored.entries.front().rule.from_value == 4,
            "The media header lost its actual device criterion");
    header->setCurrentIndex(0); settle();
    restored = parse_smart_rules(dialog.payload().value("smart_playlist_rules").toObject());
    require(restored.entries.size() == 1 && restored.entries.front().rule.string_value == "Live", "All media removed an unrelated criterion");
    // Imported OR remains logically OR inside the required AND root.
    group.conjunction = "OR"; payload.insert("smart_playlist_rules", smart_rules_json(group));
    dialog.set_payload(payload); settle();
    restored = parse_smart_rules(dialog.payload().value("smart_playlist_rules").toObject());
    require(restored.conjunction == "AND" && restored.entries.size() == 1 && restored.entries.front().is_group &&
        restored.entries.front().group->conjunction == "OR", "Imported OR rules changed their matching semantics");
}

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        stored_payload();
        editing_rows();
        field_conversion();
        single_column_dialog();
        loaded_rule_controls_and_preferences();
        media_header_roundtrip();
        std::cout << "Validated the smart playlist editor: stored payloads, rule rows, a nested "
                     "group, the limits, the star conversion and the single-column dialog\n";
        return 0;
    } catch (const std::exception& failure) {
        std::cerr << "playlist-rules: " << failure.what() << "\n";
        return 1;
    }
}


