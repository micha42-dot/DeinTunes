// SPDX-License-Identifier: MIT
// The smart playlist editor: rows, groups, limits and the payload it produces
// (gui/widgets/playlistEditor.py:440-1719).
#include "playlist_rules_dialog.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QEventLoop>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void settle() { QApplication::processEvents(QEventLoop::AllEvents, 50); }

TextPair german() {
    return [](const char* de, const char*) { return QString::fromUtf8(de); };
}

std::vector<PlaylistOption> options() {
    return {PlaylistOption{11, QStringLiteral("Favoriten")},
            PlaylistOption{12, QStringLiteral("Neu")}};
}

QJsonObject stored() {
    return QJsonObject{
        {QStringLiteral("Title"), QStringLiteral("Favoriten")},
        {QStringLiteral("playlist_id"), static_cast<qint64>(42)},
        {QStringLiteral("sort_order"), 3},
        {QStringLiteral("smart_playlist_rules"),
         QJsonObject{{QStringLiteral("conjunction"), QStringLiteral("OR")},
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
    const auto* summary = dialog.findChild<QLabel*>(QStringLiteral("smartPlaylistSummary"));
    require(summary != nullptr && summary->text().contains(QStringLiteral("Song Name contains")),
            "the summary does not describe the stored rule");
    require(summary->text().contains(
                QStringLiteral("Limit to 10 hours, selected by most often played")),
            "the limits are not summarized: " + summary->text().toStdString());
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
    require(rules.conjunction == QLatin1String("OR") && rules.entries.size() == 1,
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
    require(payload.value(QStringLiteral("sort_order")).toInteger() == 1,
            "a new playlist must get the reference's sort order");
    require(!payload.contains(QStringLiteral("playlist_id")),
            "a new playlist must not invent an id");

    // "Add rule" adds a second row to the open group.
    auto* add = dialog.findChild<QPushButton*>(QStringLiteral("smartRuleAdd"));
    require(add != nullptr, "the editor has no add-rule button");
    add->click();
    settle();
    rules = parse_smart_rules(
        dialog.payload().value(QStringLiteral("smart_playlist_rules")).toObject());
    require(rules.entries.size() == 2, "the second rule did not appear");

    // "Add group" adds a nested OR group.
    auto* add_group = dialog.findChild<QPushButton*>(QStringLiteral("smartRuleAddGroup"));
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

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        stored_payload();
        editing_rows();
        field_conversion();
        std::cout << "Validated the smart playlist editor: stored payloads, rule rows, a nested "
                     "group, the limits and the star conversion\n";
        return 0;
    } catch (const std::exception& failure) {
        std::cerr << "playlist-rules: " << failure.what() << "\n";
        return 1;
    }
}


