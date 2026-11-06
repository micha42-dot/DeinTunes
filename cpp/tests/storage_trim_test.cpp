// SPDX-License-Identifier: MIT
// Shortening one optional track field (application/database_storage.py:247-299).
#include "storage_trim.hpp"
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

struct TrackSpec {
    std::uint32_t id = 0;
    bool lyrics_flag = false;
    std::vector<Bytes> metadata;
};

Bytes fixture(const std::vector<TrackSpec>& specs) {
    auto root = header("mhbd", 244);
    put(root, 12, 1);
    put(root, 16, 79);
    put(root, 20, 2);
    put(root, 36, 4242);
    put(root, 40, 0);
    auto tracks = header("mhlt", 12);
    put(tracks, 8, static_cast<std::uint32_t>(specs.size()));
    for (const auto& spec : specs) {
        ipod::RecordDocument row;
        row.header = header("mhit", 212);
        ipod::set_record_unsigned(row, "track_id", spec.id);
        ipod::set_record_unsigned(row, "length", 1000);
        ipod::set_record_unsigned(row, "media_type", 1);
        if (spec.lyrics_flag) ipod::set_record_unsigned(row, "lyrics_flag", 1);
        row.metadata = spec.metadata;
        row.metadata.push_back(ipod::write_mhod_text(
            2, ":iPod_Control:Music:F00:Track " + std::to_string(spec.id) + ".mp3"));
        const auto bytes = ipod::write_record(row);
        tracks.insert(tracks.end(), bytes.begin(), bytes.end());
    }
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
    root.insert(root.end(), track_ds.begin(), track_ds.end());
    root.insert(root.end(), playlist_ds.begin(), playlist_ds.end());
    put(root, 8, static_cast<std::uint32_t>(root.size()));
    return root;
}

} // namespace
namespace {

QString lyrics_of(const ipod::DatabaseContent& database, std::size_t track) {
    if (track >= database.tracks.size()) return {};
    for (const auto& object : database.tracks[track].metadata)
        if (object.type && *object.type == 10 && object.text)
            return QString::fromStdString(*object.text);
    return {};
}

bool flag_is_on(const ipod::DatabaseContent& database, std::size_t track) {
    if (track >= database.tracks.size()) return false;
    const auto value = database.field(database.tracks[track].chunk, "lyrics_flag");
    return value && std::holds_alternative<std::uint64_t>(*value) &&
           std::get<std::uint64_t>(*value) != 0;
}

void checks() {
    // ── The byte limit never splits a character (database_storage.py:284-299). ──
    require(truncate_utf16_to_bytes(QStringLiteral("abcdef"), 0).isEmpty(),
            "a zero limit empties the field");
    require(truncate_utf16_to_bytes(QStringLiteral("abcdef"), 12) == QStringLiteral("abcdef"),
            "a text that fits stays as it is");
    require(truncate_utf16_to_bytes(QStringLiteral("abcdef"), 8) == QStringLiteral("abcd"),
            "eight bytes keep four characters");
    require(truncate_utf16_to_bytes(QStringLiteral("abcdef"), 1).isEmpty(),
            "a single byte keeps nothing");
    const auto pair = QStringLiteral("a") + QChar(0xD83D) + QChar(0xDE00) + QStringLiteral("b");
    require(truncate_utf16_to_bytes(pair, 6) == QStringLiteral("a") + QChar(0xD83D) + QChar(0xDE00),
            "a complete surrogate pair survives");
    require(truncate_utf16_to_bytes(pair, 4) == QStringLiteral("a"),
            "half a surrogate pair is dropped");

    // ── Four tracks: long lyrics, short lyrics, only a stale flag, a comment. ──
    std::vector<TrackSpec> specs(4);
    specs[0].id = 1;
    specs[0].lyrics_flag = true;
    specs[0].metadata = {ipod::write_mhod_text(10, "0123456789")};
    specs[1].id = 2;
    specs[1].metadata = {ipod::write_mhod_text(10, "hi")};
    specs[2].id = 3;
    specs[2].lyrics_flag = true;
    specs[3].id = 4;
    specs[3].metadata = {ipod::write_mhod_text(8, "a comment")};
    const auto database = ipod::read_database(fixture(specs));
    require(database.tracks.size() == 4, "the fixture has four tracks");
    require(flag_is_on(database, 2), "the fixture carries a stale lyrics flag");

    // ── Eight bytes shorten the long text and clear the stale flag. ──
    const auto plan = plan_storage_trim(database, 10, 8);
    require(plan.count() == 2, "only the long lyrics and the stale flag change");
    require(plan.changes[0].before == QStringLiteral("0123456789"), "the long text is named");
    require(plan.changes[0].after == QStringLiteral("0123"), "the long text is shortened");
    require(!plan.changes[0].clears_lyrics_flag,
            "a shortened but non-empty text keeps its flag");
    require(plan.changes[1].clears_lyrics_flag && plan.changes[1].before.isEmpty(),
            "the stale flag comes without text");
    require(plan.bytes_before > plan.bytes_after, "the plan must save bytes");

    // ── The draft shortens the stored field and nothing else. ──
    const auto draft = apply_storage_trim(database, plan);
    require(draft.content_changed, "the trim must change the database");
    require(draft.rewritten_records == 2, "both planned records are rewritten");
    const auto trimmed = ipod::read_database(draft.bytes);
    require(trimmed.tracks.size() == 4, "no track is lost");
    require(lyrics_of(trimmed, 0) == QStringLiteral("0123"), "the long lyrics are shortened");
    require(lyrics_of(trimmed, 1) == QStringLiteral("hi"), "short lyrics stay untouched");
    require(flag_is_on(trimmed, 0), "a shortened text keeps its lyrics flag");
    require(!flag_is_on(trimmed, 2), "the stale lyrics flag is cleared");
    require(lyrics_of(database, 0) == QStringLiteral("0123456789"),
            "the source database stays untouched");

    // ── A zero limit removes the field entirely. ──
    const auto wipe = plan_storage_trim(database, 10, 0);
    require(wipe.count() == 3, "a zero limit empties every lyrics field");
    const auto wiped_draft = apply_storage_trim(database, wipe);
    const auto wiped = ipod::read_database(wiped_draft.bytes);
    require(lyrics_of(wiped, 0).isEmpty() && lyrics_of(wiped, 1).isEmpty(),
            "the lyrics are gone");
    require(!flag_is_on(wiped, 0) && !flag_is_on(wiped, 2),
            "emptied lyrics clear their flags");

    // ── Another field follows the same rule. ──
    const auto comments = plan_storage_trim(database, 8, 4);
    require(comments.count() == 1, "the comment is the only comment");
    require(comments.changes[0].after == QStringLiteral("a "), "four bytes keep two characters");

    // ── A field nobody may shorten, and a plan that changes nothing. ──
    require(plan_storage_trim(database, 1, 4).empty(), "a title cannot be trimmed");
    const auto none = apply_storage_trim(database, plan_storage_trim(database, 8, 1000));
    require(!none.content_changed, "a plan without changes writes nothing");
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated the storage trim: the byte limit without split characters, "
                     "the plan over long, short and stale lyrics, the same rule for another "
                     "field, the lyrics flag and the untouched source\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

