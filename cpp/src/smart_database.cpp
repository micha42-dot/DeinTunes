// SPDX-License-Identifier: MIT
#include "deintunes/ipod/smart_evaluation.hpp"
#include "generated_fields.hpp"
#include <algorithm>

namespace deintunes::ipod {
namespace {
using namespace detail;
void cancelled(const std::stop_token& stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Smart database preparation cancelled");
}
std::uint64_t unsigned_field(const DatabaseContent& database, const RecordIndex& record, std::string_view name) {
    const auto value = database.field(record, name);
    if (!value) return 0;
    if (!std::holds_alternative<std::uint64_t>(*value)) throw std::invalid_argument("Unexpected smart source field kind");
    return std::get<std::uint64_t>(*value);
}
std::string filetype_string(std::uint64_t value) {
    if (!value) return {};
    if (value > 0xffffffffULL) return std::to_string(value);
    std::string text;
    for (unsigned i = 0; i < 4; ++i) {
        const auto ch = static_cast<std::uint8_t>(value >> (8 * (3 - i)));
        if (ch > 127) return std::to_string(value);
        text.push_back(static_cast<char>(ch));
    }
    while (!text.empty() && text.back() == 0) text.pop_back();
    const auto whitespace = [](unsigned char ch) { return (ch >= 9 && ch <= 13) || (ch >= 28 && ch <= 32); };
    auto first = text.begin(), last = text.end();
    while (first != last && whitespace(static_cast<unsigned char>(*first))) ++first;
    while (last != first && whitespace(static_cast<unsigned char>(*(last - 1)))) --last;
    return {first, last};
}
}
std::vector<SmartTrack> smart_tracks_from_database(const DatabaseContent& database, const DeviceTimeContext& time, std::stop_token stop) {
    cancelled(stop);
    if (database.tracks.size() > 100000) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many smart source tracks");
    std::vector<SmartTrack> tracks;
    tracks.reserve(database.tracks.size());
    std::size_t text_bytes = 0;
    for (const auto& record : database.tracks) {
        cancelled(stop);
        SmartTrack track;
        const auto raw = database.fields(record.chunk);
        const auto number = [&](std::string_view name) -> std::uint64_t {
            const auto field = std::find_if(raw.begin(), raw.end(), [&](const auto& item) { return item.name == name; });
            return field == raw.end() ? 0 : std::get<std::uint64_t>(field->value);
        };
        track.track_id = number("track_id"); track.persistent_id = number("db_track_id");
        if (!track.track_id) throw std::invalid_argument("Missing device track ID");
        for (const auto& field : smart_host_fields) {
            if (field.kind == 2) {
                auto value = number(field.raw_field);
                if (field.id == 6) value >>= 16; // 16.16 sample rate -> Hz
                track.set_number(field.id, value);
            } else if (field.kind == 4) track.set_date(field.id, time.mac_to_unix(static_cast<std::uint32_t>(number(field.raw_field))));
            else if (field.kind == 3) {
                const auto value = field.id == 0x1d ? number("checked_flag") == 0 : field.id == 0x25 ?
                    bool(number("has_artwork") == 1 || number("artwork_count") || number("artwork_id_ref")) : bool(number(field.raw_field));
                track.set_boolean(field.id, value);
            }
        }
        track.mark_unavailable(0x85);
        for (const auto& object : record.metadata) {
            if (!object.type) continue;
            if (*object.type == 2) {
                if (object.text && object.text->size() > 1 && object.text->front() == ':' && object.text->find('\0') == std::string::npos)
                    track.set_number(0x85, 1); // Actual device-relative local reference.
                else track.mark_unavailable(0x85);
            }
            for (const auto& field : smart_host_fields) if (field.kind == 1 && field.metadata_type == *object.type) {
                if (!object.text) track.mark_unavailable(field.id);
                else {
                    if (object.text->size() > 64 * 1024 * 1024 - text_bytes)
                        throw DatabaseError(DatabaseErrorCode::too_large, object.chunk.offset, "Smart source text budget exceeded");
                    text_bytes += object.text->size(); track.set_text(field.id, *object.text);
                }
            }
        }
        if (!track.get(9) && !track.unavailable(9)) track.set_text(9, filetype_string(number("filetype")));
        tracks.push_back(std::move(track));
    }
    return tracks;
}
SmartMemberships smart_memberships_from_database(const DatabaseContent& database, std::stop_token stop) {
    cancelled(stop);
    SmartMemberships result;
    std::unordered_set<std::uint64_t> canonical;
    for (const bool primary : {true, false}) {
        for (const auto& playlist : database.playlists) {
            cancelled(stop);
            if ((playlist.dataset_type == 2) != primary) continue;
            const auto id = unsigned_field(database, playlist.record.chunk, "playlist_id");
            if (!id) throw std::invalid_argument("Missing playlist identity");
            if (primary && !canonical.insert(id).second) throw std::invalid_argument("Duplicate canonical playlist identity");
            if (!primary && canonical.contains(id)) continue;
            std::unordered_set<std::uint64_t> members;
            for (const auto& entry : playlist.entries) {
                cancelled(stop);
                const auto track = unsigned_field(database, entry.record.chunk, "track_id");
                if (track) members.insert(track);
                else if (!unsigned_field(database, entry.record.chunk, "podcast_group_flag"))
                    throw std::invalid_argument("Playlist entry lacks a track identity");
            }
            const auto existing = result.find(id);
            if (existing != result.end() && existing->second != members) throw std::invalid_argument("Ambiguous auxiliary playlist membership");
            result[id] = std::move(members); // Includes genuinely empty playlists.
        }
    }
    return result;
}
} // namespace deintunes::ipod
