// SPDX-License-Identifier: MIT
// Evaluating a stored smart playlist against an opened PC index
// (sync/spl_evaluator.py, itunesdb_writer/mhod_spl_writer.py and
// application/local_playlists.py:40-48/150-183).
#include "smart_selection.hpp"

#include "deintunes/desktop/library.hpp"

#include <QJsonArray>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop;
using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

LibraryTrack track(std::uint32_t id, const char* title, const char* artist, const char* album,
                   const char* genre, std::uint64_t duration_ms, bool with_path = true) {
    LibraryTrack item;
    item.id = id;
    item.title = title;
    item.artist = artist;
    item.album = album;
    item.genre = genre;
    item.duration_ms = duration_ms;
    item.media_type = 1;
    item.artwork_id = 9;
    // 2023-11-14T22:13:20Z as a device timestamp.
    item.date_added_mac = 1700000000ULL + 2082844800ULL;
    if (with_path)
        item.local_path = std::filesystem::path("C:/Music/" + std::string(title) + ".mp3");
    return item;
}

std::vector<LibraryTrack> library() {
    return {track(1, "Live Forever", "Oasis", "Definitely Maybe", "Rock", 276000),
            track(2, "Wonderwall", "Oasis", "What's the Story", "Rock", 258000),
            track(3, "Song 2", "Blur", "Blur", "Alternative", 122000),
            // A row the index knows, but with no file behind it.
            track(4, "Wonderwall (Live)", "Oasis", "Live", "Rock", 260000, false)};
}

QJsonObject rule(int field, qint64 action, const char* text = nullptr, qint64 from = 0,
                 qint64 to = 0) {
    QJsonObject value{{QStringLiteral("field_id"), field},
                      {QStringLiteral("action_id"), action},
                      {QStringLiteral("from_value"), from},
                      {QStringLiteral("to_value"), to}};
    if (text != nullptr) value.insert(QStringLiteral("string_value"), QString::fromUtf8(text));
    return value;
}

QJsonObject payload(const QJsonArray& rules, bool check_rules = true,
                    const QString& conjunction = QStringLiteral("AND")) {
    return QJsonObject{
        {QStringLiteral("Title"), QStringLiteral("Test")},
        {QStringLiteral("smart_playlist_rules"),
         QJsonObject{{QStringLiteral("conjunction"), conjunction},
                     {QStringLiteral("rules"), rules}}},
        {QStringLiteral("smart_playlist_data"),
         QJsonObject{{QStringLiteral("check_rules"), check_rules},
                     {QStringLiteral("live_update"), true}}}};
}
void selections() {
    const auto tracks = library();

    // "Artist is Oasis": two of the four rows, the pathless one excluded.
    const auto oasis = select_smart_playlist(
        payload(QJsonArray{rule(0x04, 0x01000001, "Oasis")}), tracks, 1700000000);
    require(oasis.error.isEmpty(), "the artist rule failed: " + oasis.error.toStdString());
    require(oasis.paths.size() == 2,
            "the artist rule matched " + std::to_string(oasis.paths.size()) + " rows");
    require(oasis.paths[0].find("Live Forever") != std::string::npos,
            "the first match is wrong: " + oasis.paths[0]);

    // A nested OR group: Blur, or a title containing "Wonder".
    QJsonArray inner{rule(0x04, 0x01000001, "Blur"), rule(0x02, 0x01000002, "Wonder")};
    QJsonObject group{{QStringLiteral("group"),
                       QJsonObject{{QStringLiteral("conjunction"), QStringLiteral("OR")},
                                   {QStringLiteral("rules"), inner}}}};
    const auto either = select_smart_playlist(payload(QJsonArray{group}), tracks, 1700000000);
    require(either.error.isEmpty(), "the group failed: " + either.error.toStdString());
    require(either.paths.size() == 2,
            "the OR group matched " + std::to_string(either.paths.size()) + " rows");

    // An integer comparison on the duration: only the 122 s track is under 200 s.
    const auto short_tracks = select_smart_playlist(
        payload(QJsonArray{rule(0x0D, 0x00000040, nullptr, 200000)}), tracks, 1700000000);
    require(short_tracks.error.isEmpty(), "the duration rule failed");
    require(short_tracks.paths.size() == 1 &&
                short_tracks.paths[0].find("Song 2") != std::string::npos,
            "the duration rule matched the wrong rows");

    // A field the index does not carry raises instead of matching nothing.
    const auto rating = select_smart_playlist(
        payload(QJsonArray{rule(0x19, 0x00000010, nullptr, 60)}), tracks, 1700000000);
    require(!rating.error.isEmpty() && rating.paths.empty(),
            "a rule on an unavailable field must be refused");
    require(rating.error.contains(QStringLiteral("unavailable")),
            "the refusal does not name the field: " + rating.error.toStdString());

    // A playlist reference needs the membership table.
    const auto membership = select_smart_playlist(
        payload(QJsonArray{rule(0x28, 0x00000001, nullptr, 7, 7)}), tracks, 1700000000);
    require(!membership.error.isEmpty(), "a playlist rule without membership must fail");
    std::cout << "selections ok\n";
}

void refusals() {
    const auto tracks = library();
    // No rules object at all: the playlist is not rule-driven, so the caller
    // leaves its stored paths alone (local_playlists.py:155-160).
    const auto empty = select_smart_playlist(QJsonObject{}, tracks, 0);
    require(!empty.applicable && empty.error.isEmpty() && empty.paths.empty(),
            "a payload without rules must be reported as not applicable");
    const auto off =
        select_smart_playlist(payload(QJsonArray{rule(0x04, 1, "Oasis")}, false), tracks, 0);
    require(off.applicable && off.error.isEmpty() && off.paths.size() == 3,
            "Match unchecked must evaluate all candidates, not keep stale membership");
    const auto malformed = select_smart_playlist(payload(QJsonArray{QStringLiteral("broken criterion")}), tracks, 0);
    require(!malformed.error.isEmpty() && malformed.paths.empty(), "Malformed rules were silently changed into match-all");

    // The preferences keep the limit block the evaluator applies.
    const auto prefs = smart_preferences_of(QJsonObject{
        {QStringLiteral("check_limits"), true},
        {QStringLiteral("limit_type"), 1},
        {QStringLiteral("limit_value"), 90},
        {QStringLiteral("match_checked_only"), true}});
    require(prefs.check_limits == 1 && prefs.limit_type == 1 && prefs.limit_value == 90 &&
                prefs.match_checked_only == 1 && prefs.check_rules == 1,
            "the preferences were not converted");
    std::cout << "refusals ok\n";
}

void limit_sorts() {
    // spl_evaluator.py:369-370: the stored limit sort keeps the reference's reverse
    // flag in bit 31. Passing the value through unchanged dropped the flag, so
    // "least recently added" took the newest rows like "most recently added".
    const auto forward = smart_preferences_of(QJsonObject{
        {QStringLiteral("check_limits"), true},
        {QStringLiteral("limit_type"), 3},
        {QStringLiteral("limit_value"), 2},
        {QStringLiteral("limit_sort"), static_cast<qint64>(0x10)}});
    require(forward.limit_sort == 0x10 && forward.reverse_sort == 0,
            "the forward limit sort was changed");
    const auto reversed = smart_preferences_of(QJsonObject{
        {QStringLiteral("check_limits"), true},
        {QStringLiteral("limit_type"), 3},
        {QStringLiteral("limit_value"), 2},
        {QStringLiteral("limit_sort"), static_cast<qint64>(0x80000010)}});
    require(reversed.limit_sort == 0x10 && reversed.reverse_sort == 1,
            "the reverse limit sort lost its flag");

    // …and the selection really takes the other end: three playable rows with
    // different "Date Added", limited to one item.
    auto tracks = library();
    tracks[1].date_added_mac = tracks[1].date_added_mac.value() + 86400;   // Wonderwall
    tracks[2].date_added_mac = tracks[2].date_added_mac.value() + 172800;  // Song 2
    const auto limited = [&tracks](qint64 sort) {
        return select_smart_playlist(
            QJsonObject{{QStringLiteral("Title"), QStringLiteral("Limits")},
                        {QStringLiteral("smart_playlist_rules"),
                         QJsonObject{{QStringLiteral("conjunction"), QStringLiteral("AND")},
                                     {QStringLiteral("rules"), QJsonArray{}}}},
                        {QStringLiteral("smart_playlist_data"),
                         QJsonObject{{QStringLiteral("check_rules"), true},
                                     {QStringLiteral("check_limits"), true},
                                     {QStringLiteral("limit_type"), 3},
                                     {QStringLiteral("limit_value"), 1},
                                     {QStringLiteral("limit_sort"), sort}}}},
            tracks, 1700000000);
    };
    const auto newest = limited(0x10);
    require(newest.error.isEmpty() && newest.paths.size() == 1 &&
                newest.paths[0].find("Song 2") != std::string::npos,
            "the newest row was not taken");
    const auto oldest = limited(0x80000010);
    require(oldest.error.isEmpty() && oldest.paths.size() == 1 &&
                oldest.paths[0].find("Live Forever") != std::string::npos,
            "the oldest row was not taken");
    std::cout << "limit sorts ok\n";
}

} // namespace

int main() {
    try {
        selections();
        refusals();
        limit_sorts();
        std::cout << "Validated the smart playlist evaluation: the JSON to native rules, the "
                     "host rows of the PC index, string and integer rules, a nested OR group, "
                     "the limit sorts in both directions and the refusal of an unsupported "
                     "field or a missing membership\n";
        return 0;
    } catch (const std::exception& failure) {
        std::cerr << "smart-selection: " << failure.what() << "\n";
        return 1;
    }
}


