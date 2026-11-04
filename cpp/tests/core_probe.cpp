// SPDX-License-Identifier: MIT
// A batch diagnostic executable exercising the real, Python-independent APIs.
#include "deintunes/ipod/device_time.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/hash72.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include "deintunes/ipod/database_rewrite.hpp"
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/database_references.hpp"
#include "deintunes/ipod/music_addition.hpp"
#include "deintunes/ipod/media_addition.hpp"
#include "deintunes/ipod/media_transfer.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/podcast_grouping.hpp"
#include "deintunes/ipod/artwork_database.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include "deintunes/desktop/library.hpp"
#include "deintunes/ipod/library_index.hpp"
#include "deintunes/ipod/smart_evaluation.hpp"
#include "deintunes/ipod/smart_materialization.hpp"
#include "deintunes/ipod/smart_refresh.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include <algorithm>
#include <chrono>
#include "deintunes/ipod/smart_playlist.hpp"
#include <iostream>
#include <sstream>
#include <string_view>

using namespace deintunes::ipod;
namespace {
std::shared_ptr<const deintunes::desktop::LibrarySnapshot> desktop_snapshot;
void json_string(std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    std::cout << '"';
    for (const unsigned char ch : text) {
        if (ch == '"' || ch == '\\') std::cout << '\\' << static_cast<char>(ch);
        else if (ch < 32) std::cout << "\\u00" << hex[ch >> 4] << hex[ch & 15];
        else std::cout << static_cast<char>(ch);
    }
    std::cout << '"';
}
std::vector<std::uint8_t> unhex(const std::string& text) {
    if (text == "-") return {};
    if (text.size() % 2 || text.size() > 32 * 1024 * 1024) throw std::invalid_argument("Invalid hex size");
    const auto digit = [](char ch) -> unsigned {
        if (ch >= '0' && ch <= '9') return static_cast<unsigned>(ch - '0');
        if (ch >= 'a' && ch <= 'f') return static_cast<unsigned>(ch - 'a' + 10);
        if (ch >= 'A' && ch <= 'F') return static_cast<unsigned>(ch - 'A' + 10);
        throw std::invalid_argument("Invalid hex character");
    };
    std::vector<std::uint8_t> result;
    for (std::size_t at = 0; at < text.size(); at += 2)
        result.push_back(static_cast<std::uint8_t>((digit(text[at]) << 4) | digit(text[at + 1])));
    return result;
}
void hex(std::span<const std::uint8_t> bytes) {
    constexpr char table[] = "0123456789abcdef";
    std::cout << '"';
    for (const auto byte : bytes) std::cout << table[byte >> 4] << table[byte & 15];
    std::cout << '"';
}
void number(std::uint64_t value) { json_string(std::to_string(value)); }
void signed_number(std::int64_t value) { json_string(std::to_string(value)); }
void rules_json(const SmartRules& rules) {
    std::cout << "{\"version_word\":" << rules.version_word << ",\"conjunction\":" << rules.conjunction << ",\"rules\":[";
    bool first = true;
    for (const auto& rule : rules.rules) {
        if (!first) std::cout << ',';
        first = false;
        std::cout << "{\"field\":" << rule.field << ",\"action\":" << rule.action << ",\"marker\":" << rule.marker;
        if (rule.group) { std::cout << ",\"group\":"; rules_json(*rule.group); }
        else if (const auto text = smart_rule_text(rule)) { std::cout << ",\"text\":"; json_string(*text); }
        else if (const auto value = smart_rule_numeric(rule)) {
            std::cout << ",\"from_value\":"; number(value->from_value);
            std::cout << ",\"from_date\":"; signed_number(value->from_date);
            std::cout << ",\"from_units\":"; number(value->from_units);
            std::cout << ",\"to_value\":"; number(value->to_value);
            std::cout << ",\"to_date\":"; signed_number(value->to_date);
            std::cout << ",\"to_units\":"; number(value->to_units);
            std::cout << ",\"opaque\":[";
            for (std::size_t n = 0; n < 5; ++n) { if (n) std::cout << ','; std::cout << value->opaque[n]; }
            std::cout << ']';
        } else { std::cout << ",\"raw\":"; hex(rule.payload); }
        std::cout << '}';
    }
    std::cout << "]}";
}
DeviceTimeContext context_for(const std::string& zone) {
    if (zone.starts_with('@')) return DeviceTimeContext::fixed_offset(std::stoi(zone.substr(1)));
    return DeviceTimeContext::named_zone(zone);
}
std::string text_from_hex(const std::string& value) {
    const auto bytes = unhex(value);
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}
std::string utf8(std::u32string_view value) {
    std::string result;
    for (const auto cp : value) {
        if (cp < 0x80) result.push_back(static_cast<char>(cp));
        else if (cp < 0x800) { result.push_back(static_cast<char>(0xc0 | (cp >> 6))); result.push_back(static_cast<char>(0x80 | (cp & 63))); }
        else if (cp < 0x10000) {
            result.push_back(static_cast<char>(0xe0 | (cp >> 12))); result.push_back(static_cast<char>(0x80 | ((cp >> 6) & 63))); result.push_back(static_cast<char>(0x80 | (cp & 63)));
        } else {
            result.push_back(static_cast<char>(0xf0 | (cp >> 18))); result.push_back(static_cast<char>(0x80 | ((cp >> 12) & 63)));
            result.push_back(static_cast<char>(0x80 | ((cp >> 6) & 63))); result.push_back(static_cast<char>(0x80 | (cp & 63)));
        }
    }
    return result;
}
std::vector<LibraryIndexTrack> library_tracks(std::istringstream& input) {
    std::size_t count; input >> count;
    if (!input || count > 100000) throw std::invalid_argument("Invalid library track count");
    std::vector<LibraryIndexTrack> tracks;
    for (std::size_t i = 0; i < count; ++i) {
        LibraryIndexTrack track;
        std::string* fields[]{&track.title, &track.album, &track.artist, &track.genre, &track.composer, &track.album_artist, &track.show_name,
            &track.sort_name, &track.sort_album, &track.sort_artist, &track.sort_composer, &track.sort_album_artist, &track.sort_show};
        for (auto field : fields) {
            std::string encoded; input >> encoded;
            if (!input) throw std::invalid_argument("Missing library text fields");
            *field = text_from_hex(encoded);
        }
        input >> track.track_number >> track.disc_number >> track.season_number >> track.episode_number;
        if (!input) throw std::invalid_argument("Missing library numeric fields");
        tracks.push_back(std::move(track));
    }
    return tracks;
}
SmartEvaluationOptions smart_options(std::istringstream& input) {
    std::int64_t now; std::string zone, seed; unsigned longest;
    input >> now >> zone >> seed >> longest;
    if (!input || longest > 1) throw std::invalid_argument("Missing smart evaluation context");
    SmartEvaluationOptions result{now}; result.device_time = context_for(zone);
    if (seed != "-") result.random_seed = std::stoull(seed);
    if (longest) result.order = SmartSelectionOrder::longest_first;
    return result;
}
std::vector<PodcastTrack> podcast_tracks(std::istringstream& input) {
    std::size_t count; input >> count;
    if (!input || count > 100000) throw std::invalid_argument("Invalid podcast track count");
    std::vector<PodcastTrack> result;
    for (std::size_t i = 0; i < count; ++i) {
        PodcastTrack track; std::string album; input >> track.track_id >> track.persistent_id >> album;
        if (!input) throw std::invalid_argument("Missing podcast source fields");
        track.album = text_from_hex(album); result.push_back(std::move(track));
    }
    return result;
}
void ids_json(std::span<const std::uint32_t> values) {
    std::cout << '[';
    for (std::size_t i = 0; i < values.size(); ++i) { if (i) std::cout << ','; std::cout << values[i]; }
    std::cout << ']';
}
std::vector<SmartTrack> smart_tracks(std::istringstream& input) {
    std::size_t count; input >> count;
    if (!input || count > 100000) throw std::invalid_argument("Invalid smart track count");
    std::vector<SmartTrack> tracks;
    for (std::size_t i = 0; i < count; ++i) {
        SmartTrack track; std::size_t fields; input >> track.track_id >> track.persistent_id >> fields;
        if (!input || fields > 64) throw std::invalid_argument("Invalid smart track fields");
        for (std::size_t j = 0; j < fields; ++j) {
            std::uint32_t id; std::string kind, value; input >> id >> kind >> value;
            if (!input) throw std::invalid_argument("Missing smart track value");
            if (kind == "s") track.set_text(id, text_from_hex(value));
            else if (kind == "u") track.set_number(id, std::stoull(value));
            else if (kind == "i") track.set_date(id, std::stoll(value));
            else if (kind == "b" && (value == "0" || value == "1")) track.set_boolean(id, value == "1");
            else if (kind == "x") track.mark_unavailable(id);
            else throw std::invalid_argument("Unknown smart value type");
        }
        tracks.push_back(std::move(track));
    }
    return tracks;
}
void chapter_json(const ChapterDocument& document) {
    std::cout << "{\"preamble\":[" << document.preamble[0] << ',' << document.preamble[1] << ',' << document.preamble[2] << "],\"chapters\":[";
    bool first = true;
    for (const auto& atom : document.root.children) {
        if (atom.type != "chap") continue;
        if (!first) std::cout << ',';
        first = false;
        std::string title;
        for (const auto& child : atom.children) if (child.type == "name" && child.text) title = *child.text;
        std::cout << "{\"startpos\":" << atom.start_ms.value_or(0) << ",\"title\":"; json_string(title); std::cout << '}';
    }
    std::cout << "]}";
}
void execute(std::istringstream& input) {
    std::string command, value;
    input >> command >> value;
    if (!input) throw std::invalid_argument("Missing probe arguments");
    if (command == "desktop-library" || command == "desktop-cached") {
        int category, sort; unsigned ascending; std::string search;
        deintunes::desktop::LibraryQuery query;
        input >> category >> sort >> ascending >> query.offset >> query.limit >> search;
        if (!input || category < -1 || ascending > 1) throw std::invalid_argument("Invalid desktop query");
        if (category >= 0) query.category = static_cast<deintunes::desktop::MediaCategory>(category);
        query.sort = static_cast<deintunes::desktop::TrackSort>(sort); query.ascending = ascending != 0; query.search = text_from_hex(search);
        if (command == "desktop-library") desktop_snapshot = deintunes::desktop::read_library(unhex(value));
        const auto library = desktop_snapshot;
        if (!library) throw std::invalid_argument("No desktop snapshot loaded");
        const auto page = deintunes::desktop::query_library(*library, query);
        std::cout << "{\"ok\":true,\"compressed\":" << (library->source_was_compressed ? "true" : "false")
                  << ",\"tracks\":" << library->tracks.size() << ",\"total\":" << page.total_matches << ",\"rows\":[";
        for (std::size_t i = 0; i < page.rows.size(); ++i) {
            if (i) std::cout << ',';
            const auto& row = library->tracks[page.rows[i]];
            std::cout << "{\"id\":" << row.id << ",\"category\":" << static_cast<int>(row.category) << ",\"text\":[";
            bool first = true;
            for (const auto* text : {&row.title, &row.artist, &row.album, &row.genre}) {
                if (!first) std::cout << ',';
                first = false;
                if (*text) json_string(**text); else std::cout << "null";
            }
            std::cout << "]}";
        }
        std::cout << "],\"playlists\":[";
        for (std::size_t i = 0; i < library->playlists.size(); ++i) {
            if (i) std::cout << ',';
            const auto& row = library->playlists[i];
            std::cout << "{\"id\":"; number(row.id); std::cout << ",\"title\":";
            if (row.title) json_string(*row.title); else std::cout << "null";
            std::cout << ",\"smart\":" << (row.smart ? "true" : "false") << ",\"master\":" << (row.master ? "true" : "false") << ",\"tracks\":";
            ids_json(row.track_ids); std::cout << '}';
        }
        std::cout << "]}";
    } else if (command == "ithmb-encode" || command == "ithmb-decode") {
        std::string name; std::uint32_t w, h, stride, padding;
        input >> name >> w >> h >> stride >> padding;
        if (!input) throw std::invalid_argument("Missing ITHMB layout");
        const IthmbRasterLayout layout{ithmb_pixel_format(name), w, h, stride, padding};
        const auto source = unhex(value);
        const auto bytes = command == "ithmb-encode" ? encode_ithmb_pixels(source, layout) : decode_ithmb_pixels(source, layout);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(bytes); std::cout << ",\"frame_size\":" << ithmb_frame_size(layout) << '}';
    } else if (command == "ithmb-formats") {
        const auto profile = value == "global" ? IthmbFormatProfile::global : value == "nano7" ? IthmbFormatProfile::nano_7g_cover
            : throw std::invalid_argument("Unknown profile");
        std::cout << "{\"ok\":true,\"formats\":[";
        bool first = true;
        for (const auto& format : ithmb_formats(profile)) {
            if (!first) std::cout << ',';
            first = false;
            std::cout << '[' << format.format_id << ',' << format.width << ',' << format.height << ',' << format.row_bytes << ',';
            json_string(ithmb_pixel_format_name(format.pixel_format)); std::cout << ','; json_string(format.role); std::cout << ','; json_string(format.description);
            std::cout << ',' << (ithmb_pixel_codec_supported(format.pixel_format) ? "true" : "false") << ',';
            if (ithmb_pixel_codec_supported(format.pixel_format)) std::cout << ithmb_frame_size(ithmb_raster_layout(format)); else std::cout << "null";
            std::cout << ']';
        }
        std::cout << "]}";
    } else if (command == "artwork" || command == "artwork-canonical") {
        const auto database = read_artwork_database(unhex(value));
        const auto catalog = artwork_catalog(database);
        const auto bytes = write_artwork_database(command == "artwork-canonical" ? make_artwork_database(catalog) : database);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(bytes);
        std::cout << ",\"next\":" << catalog.next_image_id << ",\"images\":[";
        for (std::size_t i = 0; i < catalog.images.size(); ++i) {
            if (i) std::cout << ',';
            const auto& image = catalog.images[i];
            std::cout << "{\"id\":" << image.image_id << ",\"track\":"; number(image.track_persistent_id);
            std::cout << ",\"source_size\":" << image.source_size << ",\"thumbnails\":[";
            for (std::size_t j = 0; j < image.thumbnails.size(); ++j) {
                if (j) std::cout << ',';
                const auto& thumb = image.thumbnails[j];
                std::cout << "{\"type\":" << thumb.container_type << ",\"format\":" << thumb.format_id << ",\"offset\":" << thumb.offset
                          << ",\"size\":" << thumb.size << ",\"size_2\":" << thumb.size_2 << ",\"unknown\":" << thumb.unknown_36
                          << ",\"vpad\":" << thumb.vertical_padding << ",\"hpad\":" << thumb.horizontal_padding
                          << ",\"height\":" << thumb.height << ",\"width\":" << thumb.width << ",\"filename\":";
                if (thumb.filename) json_string(*thumb.filename); else std::cout << "null";
                std::cout << '}';
            }
            std::cout << "]}";
        }
        std::cout << "],\"formats\":[";
        for (std::size_t i = 0; i < catalog.file_formats.size(); ++i) {
            if (i) std::cout << ',';
            const auto& format = catalog.file_formats[i]; std::cout << '[' << format.format_id << ',' << format.image_size << ']';
        }
        std::cout << "]}";
    } else if (command == "artwork-string") {
        unsigned type; input >> type;
        if (!input || type > 65535) throw std::invalid_argument("Invalid artwork string type");
        const auto string = make_artwork_string(static_cast<std::uint16_t>(type), text_from_hex(value));
        auto bytes = string.header; bytes.insert(bytes.end(), string.payload.begin(), string.payload.end());
        std::cout << "{\"ok\":true,\"encoded\":"; hex(bytes); std::cout << ",\"text\":";
        json_string(*artwork_string(string)); std::cout << '}';
    } else if (command == "podcast-entries") {
        const auto first = std::stoull(value);
        if (first > 0xffffffffULL) throw std::out_of_range("Podcast ID overflow");
        const auto result = write_podcast_group_entries(podcast_tracks(input), static_cast<std::uint32_t>(first));
        std::vector<std::uint8_t> encoded;
        for (const auto& entry : result.entries) { const auto bytes = write_record(entry); encoded.insert(encoded.end(), bytes.begin(), bytes.end()); }
        std::cout << "{\"ok\":true,\"encoded\":"; hex(encoded); std::cout << ",\"groups\":" << result.group_count << ",\"count\":" << result.entries.size() << ",\"next\":";
        if (result.next_entry_id) std::cout << *result.next_entry_id; else std::cout << "null";
        std::cout << '}';
    } else if (command == "podcast-materialize" || command == "podcast-rebuild") {
        std::uint64_t identity; std::size_t count; input >> identity >> count;
        if (!input || count > 100000) throw std::invalid_argument("Invalid podcast target/selection");
        std::vector<std::uint64_t> selected(count); for (auto& id : selected) input >> id;
        if (!input) throw std::invalid_argument("Missing selected podcasts");
        if (command == "podcast-materialize") {
            if (identity > 0xffffffffULL) throw std::out_of_range("Podcast MHIP ID overflow");
            const auto source = read_record(unhex(value)); const auto tracks = podcast_tracks(input);
            PodcastGroupingOptions options{static_cast<std::uint32_t>(identity)};
            const auto result = materialize_podcast_playlist(source, tracks, selected, options);
            std::cout << "{\"ok\":true,\"encoded\":"; hex(result.playlist.bytes);
            std::cout << ",\"changed\":" << (result.playlist.content_changed ? "true" : "false") << ",\"selection_changed\":" << (result.playlist.selection_changed ? "true" : "false");
            std::cout << ",\"added\":"; ids_json(result.playlist.added_track_ids); std::cout << ",\"removed\":"; ids_json(result.playlist.removed_track_ids);
            std::cout << ",\"added_groups\":"; ids_json(result.added_group_ids); std::cout << ",\"removed_groups\":"; ids_json(result.removed_group_ids);
            std::cout << '}';
        } else {
            const auto result = rebuild_podcast_playlist(read_database(unhex(value)), identity, selected);
            std::cout << "{\"ok\":true,\"encoded\":"; hex(result.database.bytes);
            std::cout << ",\"changed\":" << (result.database.content_changed ? "true" : "false") << ",\"selection_changed\":" << (result.selection_changed ? "true" : "false") << ",\"changed_records\":" << result.changed_records;
            std::cout << ",\"added\":"; ids_json(result.added_track_ids); std::cout << ",\"removed\":"; ids_json(result.removed_track_ids);
            std::cout << ",\"added_groups\":"; ids_json(result.added_group_ids); std::cout << ",\"removed_groups\":"; ids_json(result.removed_group_ids);
            std::cout << '}';
        }
    } else if (command == "trim-text") {
        std::cout << "{\"ok\":true,\"text\":"; json_string(trim_unicode_whitespace(text_from_hex(value))); std::cout << '}';
    } else if (command == "cdb-encode" || command == "cdb-decode") {
        int level = 1; std::uintmax_t limit;
        if (command == "cdb-encode") input >> level;
        input >> limit;
        if (!input) throw std::invalid_argument("Missing CDB limits");
        const auto bytes = unhex(value);
        std::cout << "{\"ok\":true,\"encoded\":";
        if (command == "cdb-encode") { hex(encode_itunescdb(bytes, level, limit)); std::cout << '}'; }
        else { const auto decoded = decode_itunes_database(bytes, limit); hex(decoded.bytes); std::cout << ",\"compressed\":" << (decoded.source_was_compressed ? "true" : "false") << '}'; }
    } else if (command == "hash72-info") {
        const auto info = read_hash72_info(unhex(value));
        std::cout << "{\"ok\":true,\"encoded\":"; hex(write_hash72_info(info)); std::cout << '}';
    } else if (command == "hash72-digest") {
        std::cout << "{\"ok\":true,\"digest\":"; hex(hash72_database_digest(unhex(value))); std::cout << '}';
    } else if (command == "hash72-run" || command == "hash72-verify") {
        std::string info_hex; input >> info_hex;
        if (!input) throw std::invalid_argument("Missing HASH72 material");
        auto bytes = unhex(value); const auto info = read_hash72_info(unhex(info_hex));
        if (command == "hash72-run") {
            const auto digest = hash72_database_digest(bytes); const auto signature = hash72_signature(bytes, info);
            sign_hash72(bytes, info);
            const auto extracted = extract_hash72_info(bytes, info.uuid);
            std::cout << "{\"ok\":true,\"digest\":"; hex(digest); std::cout << ",\"signature\":"; hex(signature);
            std::cout << ",\"encoded\":"; hex(bytes); std::cout << ",\"extracted\":";
            if (extracted) hex(write_hash72_info(*extracted)); else std::cout << "null";
        } else std::cout << "{\"ok\":true";
        std::cout << ",\"verified\":" << (verify_hash72(bytes, info) ? "true" : "false") << '}';
    } else if (command == "hash72-extract") {
        std::string uuid_hex; input >> uuid_hex; const auto raw = unhex(uuid_hex);
        if (raw.size() != 20) throw std::invalid_argument("Device UUID must be explicit and 20 bytes");
        std::array<std::uint8_t, 20> uuid; std::copy(raw.begin(), raw.end(), uuid.begin());
        const auto result = extract_hash72_info(unhex(value), uuid);
        std::cout << "{\"ok\":true,\"extracted\":";
        if (result) hex(write_hash72_info(*result)); else std::cout << "null";
        std::cout << '}';
    } else if (command == "smart-batch") {
        unsigned force; input >> force;
        if (!input || force > 1) throw std::invalid_argument("Missing batch refresh mode");
        const auto context = smart_options(input);
        SmartPlaylistRefreshOptions options{context.now_unix}; options.device_time = context.device_time; options.random_seed = context.random_seed;
        if (force) options.mode = SmartRefreshMode::explicit_refresh;
        const auto result = refresh_all_primary_smart_playlists(read_database(unhex(value)), options);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(result.database.bytes);
        std::cout << ",\"changed\":" << (result.database.content_changed ? "true" : "false") << ",\"order\":[";
        for (std::size_t i = 0; i < result.evaluation_order.size(); ++i) { if (i) std::cout << ','; number(result.evaluation_order[i]); }
        std::cout << "],\"rule_evaluations\":" << result.rule_evaluations << ",\"reports\":[";
        for (std::size_t i = 0; i < result.playlists.size(); ++i) {
            if (i) std::cout << ',';
            const auto& report = result.playlists[i]; std::cout << "{\"id\":"; number(report.playlist_id);
            std::cout << ",\"evaluated\":" << (report.evaluated ? "true" : "false") << ",\"selection_changed\":" << (report.selection_changed ? "true" : "false")
                      << ",\"changed_records\":" << report.changed_records << ",\"added\":[";
            for (std::size_t j = 0; j < report.added_track_ids.size(); ++j) { if (j) std::cout << ','; std::cout << report.added_track_ids[j]; }
            std::cout << "],\"removed\":[";
            for (std::size_t j = 0; j < report.removed_track_ids.size(); ++j) { if (j) std::cout << ','; std::cout << report.removed_track_ids[j]; }
            std::cout << "],\"added_groups\":"; ids_json(report.added_group_ids); std::cout << ",\"removed_groups\":"; ids_json(report.removed_group_ids); std::cout << '}';
        }
        std::cout << "]}";
    } else if (command == "smart-materialize" || command == "smart-refresh") {
        if (command == "smart-materialize") {
            const auto source = read_record(unhex(value));
            std::size_t count; input >> count;
            if (!input || count > 100000) throw std::invalid_argument("Invalid smart selection count");
            std::vector<std::uint64_t> selected(count);
            for (auto& id : selected) { input >> id; if (!input) throw std::invalid_argument("Missing selected track"); }
            const auto result = materialize_smart_playlist(source, smart_tracks(input), selected);
            std::cout << "{\"ok\":true,\"encoded\":"; hex(result.bytes);
            std::cout << ",\"changed\":" << (result.content_changed ? "true" : "false")
                      << ",\"selection_changed\":" << (result.selection_changed ? "true" : "false") << ",\"added\":[";
            for (std::size_t i = 0; i < result.added_track_ids.size(); ++i) { if (i) std::cout << ','; std::cout << result.added_track_ids[i]; }
            std::cout << "],\"removed\":[";
            for (std::size_t i = 0; i < result.removed_track_ids.size(); ++i) { if (i) std::cout << ','; std::cout << result.removed_track_ids[i]; }
            std::cout << "]}";
        } else {
            std::uint64_t id; unsigned force; input >> id >> force;
            if (!input || force > 1) throw std::invalid_argument("Missing smart refresh target");
            const auto context = smart_options(input);
            if (context.order != SmartSelectionOrder::device_preferences) throw std::invalid_argument("Device refresh requires native selection order");
            SmartPlaylistRefreshOptions options{context.now_unix}; options.device_time = context.device_time;
            options.random_seed = context.random_seed; if (force) options.mode = SmartRefreshMode::explicit_refresh;
            const auto result = refresh_primary_smart_playlist(read_database(unhex(value)), id, options);
            std::cout << "{\"ok\":true,\"encoded\":"; hex(result.database.bytes);
            std::cout << ",\"changed\":" << (result.database.content_changed ? "true" : "false")
                      << ",\"selection_changed\":" << (result.selection_changed ? "true" : "false")
                      << ",\"evaluated\":" << (result.evaluated ? "true" : "false")
                      << ",\"changed_records\":" << result.changed_records << ",\"added\":[";
            for (std::size_t i = 0; i < result.added_track_ids.size(); ++i) { if (i) std::cout << ','; std::cout << result.added_track_ids[i]; }
            std::cout << "],\"removed\":[";
            for (std::size_t i = 0; i < result.removed_track_ids.size(); ++i) { if (i) std::cout << ','; std::cout << result.removed_track_ids[i]; }
            std::cout << "]}";
        }
    } else if (command == "smart-eval" || command == "smart-source") {
        std::string prefs_hex, rules_hex;
        if (command == "smart-eval") { prefs_hex = value; input >> rules_hex; }
        else input >> prefs_hex >> rules_hex;
        if (!input) throw std::invalid_argument("Missing smart playlist documents");
        const auto prefs = read_smart_preferences(unhex(prefs_hex));
        const auto rules = read_smart_rules(unhex(rules_hex));
        auto options = smart_options(input);
        std::vector<SmartTrack> tracks;
        SmartMemberships memberships;
        if (command == "smart-source") {
            const auto database = read_database(unhex(value));
            tracks = smart_tracks_from_database(database, options.device_time);
            memberships = smart_memberships_from_database(database); options.playlists = &memberships;
        } else {
            std::string count; input >> count;
            if (!input) throw std::invalid_argument("Missing smart memberships");
            if (count != "-") {
                const auto total = std::stoull(count);
                if (total > 100000) throw std::invalid_argument("Too many memberships");
                for (std::size_t i = 0; i < total; ++i) {
                    std::uint64_t id; std::size_t items; input >> id >> items;
                    if (!input || items > 100000) throw std::invalid_argument("Invalid membership");
                    auto& members = memberships[id];
                    for (std::size_t j = 0; j < items; ++j) {
                        std::uint64_t track; input >> track;
                        if (!input) throw std::invalid_argument("Missing membership track");
                        members.insert(track);
                    }
                }
                options.playlists = &memberships;
            }
            tracks = smart_tracks(input);
        }
        const auto ids = evaluate_smart_playlist(prefs, rules.root, tracks, options);
        std::cout << "{\"ok\":true,\"ids\":[";
        for (std::size_t i = 0; i < ids.size(); ++i) { if (i) std::cout << ','; number(ids[i]); }
        std::cout << "]}";
    } else if (command == "fold-text") {
        std::cout << "{\"ok\":true,\"text\":"; json_string(utf8(fold_unicode_text(text_from_hex(value)))); std::cout << '}';
    } else if (command == "library-text") {
        const auto key = make_library_text_key(text_from_hex(value));
        std::cout << "{\"ok\":true,\"key\":"; json_string(utf8(key.sort_key)); std::cout << ",\"jump\":" << key.jump_letter << '}';
    } else if (command == "unicode-range") {
        const auto start = std::stoul(value);
        std::uint32_t count; input >> count;
        if (!input || count > 4096 || start > 0x110000 || count > 0x110000 - start) throw std::invalid_argument("Invalid Unicode range");
        std::vector<std::uint8_t> frame;
        const auto word = [&](std::uint32_t value, unsigned width) {
            for (unsigned i = 0; i < width; ++i) frame.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        };
        for (std::uint32_t cp = static_cast<std::uint32_t>(start); cp < start + count; ++cp) {
            if (cp >= 0xd800 && cp <= 0xdfff) continue;
            const char32_t scalar = cp;
            const auto key = make_library_text_key(utf8(std::u32string_view{&scalar, 1}));
            const auto text = utf8(key.sort_key);
            word(cp, 4); word(static_cast<std::uint32_t>(text.size()), 4);
            frame.insert(frame.end(), text.begin(), text.end()); word(key.jump_letter, 2);
        }
        constexpr std::array<std::uint8_t, 8> id{0, 1, 2, 3, 4, 5, 6, 7};
        std::cout << "{\"ok\":true,\"digest\":"; hex(compute_hash58(id, frame)); std::cout << '}';
    } else if (command == "library-primary") {
        unsigned flags; input >> flags;
        if (!input || flags > 3) throw std::invalid_argument("Invalid library flags");
        const auto draft = rebuild_primary_library_indices(read_database(unhex(value)), {bool(flags & 1), bool(flags & 2)});
        std::cout << "{\"ok\":true,\"encoded\":"; hex(draft.bytes); std::cout << ",\"changed\":" << (draft.content_changed ? "true" : "false") << '}';
    } else if (command == "library-index" || command == "library-indices" || command == "library-indices-timed" || command == "library-rebuild") {
        unsigned flags = command == "library-indices" || command == "library-indices-timed" ? static_cast<unsigned>(std::stoul(value)) : 0;
        if (command == "library-rebuild") input >> flags;
        if (flags > 3) throw std::invalid_argument("Invalid library flags");
        const auto tracks = library_tracks(input);
        if (command == "library-index") {
            const auto index = build_library_index(tracks, static_cast<LibrarySort>(std::stoul(value)));
            std::cout << "{\"ok\":true,\"positions\":[";
            for (std::size_t i = 0; i < index.positions.size(); ++i) { if (i) std::cout << ','; std::cout << index.positions[i]; }
            std::cout << "],\"jumps\":[";
            for (std::size_t i = 0; i < index.jumps.size(); ++i) {
                if (i) std::cout << ',';
                const auto jump = index.jumps[i]; std::cout << '[' << jump.letter << ',' << jump.start << ',' << jump.count << ']';
            }
            std::cout << "],\"index52\":"; hex(write_library_index52(index)); std::cout << ",\"index53\":"; hex(write_library_index53(index)); std::cout << '}';
        } else if (command == "library-indices" || command == "library-indices-timed") {
            const auto start = std::chrono::steady_clock::now();
            const auto objects = write_library_indices(tracks, {bool(flags & 1), bool(flags & 2)});
            const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count();
            std::vector<std::uint8_t> joined;
            for (const auto& object : objects) joined.insert(joined.end(), object.begin(), object.end());
            std::cout << "{\"ok\":true,\"count\":" << objects.size() << ",\"encoded\":"; hex(joined);
            if (command == "library-indices-timed") { std::cout << ",\"elapsed_ns\":"; signed_number(elapsed); }
            std::cout << '}';
        } else {
            const auto rebuilt = rebuild_master_library_indices(read_record(unhex(value)), tracks, {bool(flags & 1), bool(flags & 2)});
            std::cout << "{\"ok\":true,\"encoded\":"; hex(write_record(rebuilt)); std::cout << '}';
        }
    } else if (command == "media-tags") {
        const auto bytes = unhex(value);
        const std::filesystem::path target(std::string(bytes.begin(), bytes.end()));
        const auto tags = read_media_tags(target);
        const auto emit = [](const char* name, const std::string& text, bool last = false) {
            std::cout << '"' << name << "\":";
            json_string(text);
            if (!last) std::cout << ',';
        };
        std::cout << "{\"ok\":true,";
        emit("title", tags.title);
        emit("artist", tags.artist);
        emit("album", tags.album);
        emit("album_artist", tags.album_artist);
        emit("genre", tags.genre);
        emit("composer", tags.composer);
        emit("comment", tags.comment);
        emit("grouping", tags.grouping);
        emit("category", tags.category);
        emit("description", tags.description);
        emit("subtitle", tags.subtitle);
        emit("show_name", tags.show_name);
        emit("episode_id", tags.episode_id);
        emit("network_name", tags.network_name);
        emit("keywords", tags.keywords);
        emit("sort_show", tags.sort_show);
        emit("show_locale", tags.show_locale);
        emit("podcast_rss_url", tags.podcast_rss_url);
        emit("cover_art_mime", tags.cover_art_mime);
        std::cout << "\"cover_art_size\":" << tags.cover_art.size() << ",\"cover_art_hex\":";
        // Hex only for small pictures; larger ones are compared by size alone.
        if (tags.cover_art.size() <= 4096) hex(tags.cover_art);
        else json_string("");
        std::cout << ",\"has_rating\":" << (tags.has_rating ? "true" : "false")
                  << ",\"rating\":" << static_cast<unsigned>(tags.rating)
                  << ",\"rating_counter\":" << tags.rating_counter
                  << ",\"tv_season\":" << tags.tv_season;
        std::cout << ",\"chapters\":[";
        for (std::size_t chapter = 0; chapter < tags.chapters.size(); ++chapter) {
            if (chapter) std::cout << ',';
            std::cout << "{\"start_ms\":" << tags.chapters[chapter].start_ms << ",\"title\":";
            json_string(tags.chapters[chapter].title);
            std::cout << '}';
        }
        std::cout << "],\"chapter_count\":" << tags.chapters.size();
        std::cout << ",\"year\":" << tags.year << ",\"track_number\":" << tags.track_number
                  << ",\"total_tracks\":" << tags.total_tracks << ",\"disc_number\":" << tags.disc_number
                  << ",\"total_discs\":" << tags.total_discs
                  << ",\"is_podcast\":" << (tags.is_podcast ? "true" : "false")
                  << ",\"is_audiobook\":" << (tags.is_audiobook ? "true" : "false") << '}';
    } else if (command == "media-batch") {
        std::int64_t clock = 0; std::uint64_t seed = 0; std::size_t count = 0;
        input >> clock >> seed;
        const auto get_text = [&] {
            std::string encoded; input >> encoded;
            const auto bytes = unhex(encoded);
            return std::string(bytes.begin(), bytes.end());
        };
        const auto playlist = get_text();
        input >> count;
        if (!input || count > 10001) throw std::invalid_argument("Invalid probe media batch count");
        std::vector<NewMediaTrack> tracks(count);
        for (auto& track : tracks) {
            track.title = get_text(); track.device_location = get_text(); track.artist = get_text();
            track.album = get_text(); track.album_artist = get_text(); track.genre = get_text();
            unsigned kind = 0, vbr = 0;
            input >> kind; track.kind = static_cast<MediaKind>(kind);
            track.filetype = get_text(); track.filetype_description = get_text();
            input >> track.size_bytes >> track.duration_ms >> track.bitrate_kbps >> track.sample_rate_hz
                  >> track.year >> track.track_number >> track.total_tracks >> track.disc_number >> track.total_discs
                  >> vbr >> track.bookmark_time_ms;
            if (!input || vbr > 1 || track.bookmark_time_ms > track.duration_ms)
                throw std::invalid_argument("Incomplete media batch request");
            track.vbr = vbr != 0;
            track.composer = get_text(); track.comment = get_text(); track.category = get_text();
            track.description = get_text(); track.subtitle = get_text(); track.show_name = get_text();
            track.episode_id = get_text(); track.network_name = get_text(); track.keywords = get_text();
            track.sort_show = get_text(); track.show_locale = get_text(); track.grouping = get_text();
            track.podcast_enclosure_url = get_text(); track.podcast_rss_url = get_text();
        }
        MediaAdditionOptions options(clock);
        if (!playlist.empty()) options.new_playlist_title = playlist;
        options.identity_source = [seed]() mutable { return seed++; };
        const auto draft = prepare_media_batch_addition(read_database(unhex(value)), tracks, options);
        std::cout << "{\"ok\":true,\"encoded\":";
        hex(draft.database->bytes());
        std::cout << ",\"tracks\":[";
        for (std::size_t i = 0; i < draft.tracks.size(); ++i) {
            if (i) std::cout << ',';
            const auto& track = draft.tracks[i];
            std::cout << "{\"track_id\":" << track.track_id << ",\"album_id\":" << track.album_id
                      << ",\"artist_id\":" << track.artist_id << ",\"persistent_id\":";
            number(track.track_persistent_id);
            std::cout << ",\"kind\":" << static_cast<unsigned>(track.kind) << '}';
        }
        std::cout << "],\"playlist_id\":";
        if (draft.playlist_id) number(*draft.playlist_id); else std::cout << "null";
        std::cout << ",\"categories\":[";
        for (std::size_t i = 0; i < draft.finalized_category_playlists.size(); ++i) {
            if (i) std::cout << ','; number(draft.finalized_category_playlists[i]);
        }
        std::cout << "],\"podcast_playlists\":[";
        for (std::size_t i = 0; i < draft.rebuilt_podcast_playlists.size(); ++i) {
            if (i) std::cout << ','; number(draft.rebuilt_podcast_playlists[i]);
        }
        std::cout << "],\"added_groups\":" << draft.added_podcast_groups
                  << ",\"removed_groups\":" << draft.removed_podcast_groups
                  << ",\"consistent\":" << (draft.references.references_consistent() ? "true" : "false") << '}';
    } else if (command == "music-batch") {
        std::int64_t clock = 0; std::uint64_t seed = 0; std::size_t count = 0;
        input >> clock >> seed;
        const auto get_text = [&] { std::string encoded; input >> encoded; const auto bytes = unhex(encoded); return std::string(bytes.begin(), bytes.end()); };
        const auto playlist = get_text(); input >> count;
        if (!input || count > 10001) throw std::invalid_argument("Invalid probe batch count");
        std::vector<NewMp3Track> tracks(count);
        for (auto& track : tracks) {
            track.title = get_text(); track.device_location = get_text(); track.artist = get_text(); track.album = get_text(); track.album_artist = get_text(); track.genre = get_text();
            unsigned vbr = 0;
            input >> track.size_bytes >> track.duration_ms >> track.bitrate_kbps >> track.sample_rate_hz >> track.year >> track.track_number >> track.total_tracks >> track.disc_number >> track.total_discs >> vbr;
            if (!input || vbr > 1) throw std::invalid_argument("Incomplete music batch request");
            track.vbr = vbr != 0;
        }
        MusicAdditionOptions options(clock); if (!playlist.empty()) options.new_playlist_title = playlist;
        options.identity_source = [seed]() mutable { return seed++; };
        const auto draft = prepare_music_batch_addition(read_database(unhex(value)), tracks, options);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(draft.database->bytes()); std::cout << ",\"tracks\":[";
        for (std::size_t i = 0; i < draft.tracks.size(); ++i) {
            if (i) std::cout << ',';
            const auto& track = draft.tracks[i];
            std::cout << "{\"track_id\":" << track.track_id << ",\"album_id\":" << track.album_id << ",\"artist_id\":" << track.artist_id << ",\"persistent_id\":"; number(track.track_persistent_id); std::cout << '}';
        }
        std::cout << "],\"playlist_id\":"; if (draft.playlist_id) number(*draft.playlist_id); else std::cout << "null";
        std::cout << ",\"consistent\":" << (draft.references.references_consistent() ? "true" : "false") << ",\"pending_categories\":[";
        for (std::size_t i = 0; i < draft.category_playlists_to_finalize.size(); ++i) { if (i) std::cout << ','; number(draft.category_playlists_to_finalize[i]); }
        std::cout << "]}";
    } else if (command == "music-add") {
        std::int64_t clock = 0; std::uint64_t seed = 0;
        input >> clock >> seed; NewMp3Track track;
        const auto get_text = [&] { std::string encoded; input >> encoded; const auto bytes = unhex(encoded); return std::string(bytes.begin(), bytes.end()); };
        track.title = get_text(); track.device_location = get_text(); track.artist = get_text(); track.album = get_text(); track.album_artist = get_text(); track.genre = get_text();
        auto playlist = get_text();
        unsigned vbr = 0;
        input >> track.size_bytes >> track.duration_ms >> track.bitrate_kbps >> track.sample_rate_hz >> track.year >> track.track_number >> track.total_tracks >> track.disc_number >> track.total_discs >> vbr;
        if (!input || vbr > 1) throw std::invalid_argument("Incomplete music request");
        track.vbr = vbr != 0; MusicAdditionOptions options(clock);
        if (!playlist.empty()) options.new_playlist_title = std::move(playlist);
        options.identity_source = [seed]() mutable { return seed++; };
        const auto source = read_database(unhex(value)); const auto draft = prepare_music_addition(source, track, options);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(draft.database->bytes());
        std::cout << ",\"track_id\":" << draft.track_id << ",\"album_id\":" << draft.album_id << ",\"artist_id\":" << draft.artist_id << ",\"persistent_id\":"; number(draft.track_persistent_id);
        std::cout << ",\"playlist_id\":"; if (draft.playlist_id) number(*draft.playlist_id); else std::cout << "null";
        std::cout << ",\"consistent\":" << (draft.references.references_consistent() ? "true" : "false") << ",\"pending_categories\":[";
        for (std::size_t i = 0; i < draft.category_playlists_to_finalize.size(); ++i) { if (i) std::cout << ','; number(draft.category_playlists_to_finalize[i]); }
        std::cout << "]}";
    } else if (command == "database-references") {
        std::size_t issue_limit = 1024; input >> issue_limit;
        if (!input) throw std::invalid_argument("Missing reference report budget");
        const auto database = read_database(unhex(value));
        const auto report = inspect_database_references(database, {300000, 1000000, issue_limit});
        std::cout << "{\"ok\":true,\"complete\":" << (report.complete ? "true" : "false") << ",\"consistent\":" << (report.references_consistent() ? "true" : "false") << ",\"issues\":[";
        for (std::size_t i = 0; i < report.issues.size(); ++i) {
            if (i) std::cout << ','; const auto& issue = report.issues[i];
            std::cout << "{\"code\":"; json_string(reference_issue_name(issue.code));
            std::cout << ",\"offset\":" << issue.record_offset << ",\"dataset\":" << issue.dataset_type << ",\"id\":"; number(issue.identity);
            std::cout << ",\"related\":"; if (issue.related_record_offset) std::cout << *issue.related_record_offset; else std::cout << "null";
            std::cout << '}';
        }
        std::cout << "],\"uninspected\":[";
        for (std::size_t i = 0; i < report.uninspected_dataset_types.size(); ++i) { if (i) std::cout << ','; std::cout << report.uninspected_dataset_types[i]; }
        std::cout << "]}";
    } else if (command == "database-rebuild") {
        const auto source = unhex(value);
        DatabaseRebuildLimits limits;
        std::size_t count = 0; input >> limits.output_bytes >> count;
        if (!input || count > limits.datasets) throw std::invalid_argument("Invalid rebuild edit count");
        std::vector<DatabaseListEdit> edits;
        std::size_t total = 0;
        for (std::size_t i = 0; i < count; ++i) {
            std::size_t offset = 0, records = 0; input >> offset >> records;
            if (!input || records > limits.records - total) throw std::invalid_argument("Invalid rebuild record count");
            total += records; DatabaseListEdit edit{offset, {}};
            for (std::size_t j = 0; j < records; ++j) {
                std::string kind; input >> kind;
                if (kind == "s") { std::size_t at = 0; input >> at; edit.records.push_back(ExistingDatabaseRecord{at}); }
                else if (kind == "b") { std::string bytes; input >> bytes; edit.records.push_back(unhex(bytes)); }
                else throw std::invalid_argument("Invalid rebuild record source");
                if (!input) throw std::invalid_argument("Missing rebuild record");
            }
            edits.push_back(std::move(edit));
        }
        const auto rebuilt = rebuild_database_lists(source, edits, limits);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(rebuilt.draft.bytes);
        std::cout << ",\"changed\":" << (rebuilt.draft.content_changed ? "true" : "false") << ",\"lists\":[";
        for (std::size_t i = 0; i < rebuilt.lists.size(); ++i) {
            if (i) std::cout << ','; const auto& delta = rebuilt.lists[i];
            std::cout << "{\"offset\":" << delta.dataset_source_offset << ",\"type\":" << delta.dataset_type
                << ",\"before\":" << delta.source_count << ",\"after\":" << delta.result_count << ",\"inserted\":" << delta.inserted_records << ",\"removed\":[";
            for (std::size_t j = 0; j < delta.removed_source_offsets.size(); ++j) { if (j) std::cout << ','; std::cout << delta.removed_source_offsets[j]; }
            std::cout << "]}";
        }
        std::cout << "]}";
    } else if (command == "database-rewrite" || command == "database-rewrite-limit") {
        const auto source = unhex(value);
        std::uint64_t limit = 512ULL * 1024 * 1024;
        if (command == "database-rewrite-limit") input >> limit;
        std::size_t count; input >> count;
        if (!input || count > 100000) throw std::invalid_argument("Invalid replacement count");
        std::vector<RecordReplacement> edits;
        for (std::size_t i = 0; i < count; ++i) {
            std::size_t offset; std::string bytes; input >> offset >> bytes;
            if (!input) throw std::invalid_argument("Missing replacement");
            edits.push_back({offset, unhex(bytes)});
        }
        const auto rewritten = rewrite_database_records(source, edits, limit);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(rewritten.bytes);
        std::cout << ",\"changed\":" << (rewritten.content_changed ? "true" : "false") << ",\"source_hashing_scheme\":";
        if (rewritten.source_hashing_scheme) std::cout << *rewritten.source_hashing_scheme; else std::cout << "null";
        std::cout << '}';
    } else if (command == "record" || command.starts_with("record-set-") || command == "record-entry-track") {
        auto document = read_record(unhex(value));
        if (command.starts_with("record-set-")) {
            std::string field; input >> field;
            if (command == "record-set-unsigned") {
                std::uint64_t number; input >> number;
                if (!input) throw std::invalid_argument("Missing unsigned field value");
                set_record_unsigned(document, field, number);
            } else if (command == "record-set-signed") {
                std::int64_t number; input >> number;
                if (!input) throw std::invalid_argument("Missing signed field value");
                set_record_signed(document, field, number);
            } else if (command == "record-set-float") {
                float number; input >> number;
                if (!input) throw std::invalid_argument("Missing float field value");
                set_record_float(document, field, number);
            } else if (command == "record-set-bytes") {
                std::string bytes; input >> bytes;
                if (!input) throw std::invalid_argument("Missing raw field bytes");
                set_record_bytes(document, field, unhex(bytes));
            } else if (command == "record-set-metadata") {
                const auto index = static_cast<std::size_t>(std::stoull(field));
                std::string bytes; input >> bytes;
                if (!input || index > document.metadata.size()) throw std::invalid_argument("Invalid metadata edit");
                if (bytes == "-") {
                    if (index == document.metadata.size()) throw std::invalid_argument("No metadata to remove");
                    document.metadata.erase(document.metadata.begin() + static_cast<std::ptrdiff_t>(index));
                } else if (index == document.metadata.size()) document.metadata.push_back(unhex(bytes));
                else document.metadata[index] = unhex(bytes);
            } else throw std::invalid_argument("Unknown record edit");
        } else if (command == "record-entry-track") {
            std::size_t index; std::uint64_t id; input >> index >> id;
            if (!input || index >= document.entries.size()) throw std::invalid_argument("Invalid playlist entry edit");
            set_record_unsigned(document.entries[index], "track_id", id);
        }
        const auto encoded = write_record(document);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(encoded); std::cout << '}';
    } else if (command == "playlist-entry") {
        PlaylistEntryValues values; values.track_id = static_cast<std::uint32_t>(std::stoul(value));
        std::string zone;
        input >> values.position >> values.group_id >> values.timestamp_unix >> values.podcast_group_flag >> values.group_id_ref
              >> values.track_persistent_id >> values.entry_persistent_id >> zone;
        if (!input) throw std::invalid_argument("Missing playlist entry values");
        const auto encoded = write_playlist_entry(values, context_for(zone));
        std::cout << "{\"ok\":true,\"encoded\":"; hex(encoded); std::cout << '}';
    } else if (command == "playlist-position") {
        const auto encoded = write_playlist_position(static_cast<std::uint32_t>(std::stoul(value)));
        std::cout << "{\"ok\":true,\"encoded\":"; hex(encoded); std::cout << '}';
    } else if (command == "mhod-text" || command == "mhod-url") {
        std::string data; TextMetadataOptions options;
        input >> data >> options.header_unknown_16 >> options.header_unknown_20 >> options.string_unknown_32 >> options.string_unknown_36;
        if (!input) throw std::invalid_argument("Missing metadata arguments");
        const auto type = static_cast<std::uint32_t>(std::stoul(value));
        const auto text = text_from_hex(data);
        const auto encoded = command == "mhod-text" ? write_mhod_text(type, text, options) : write_mhod_url(type, text, options);
        std::cout << "{\"ok\":true,\"encoded\":"; hex(encoded); std::cout << '}';
    } else if (command == "chapters" || command == "chapters-edit" || command == "chapters-new") {
        ChapterDocument document;
        std::vector<std::uint8_t> encoded;
        if (command == "chapters-new") {
            std::array<std::uint32_t, 3> preamble{}; preamble[0] = static_cast<std::uint32_t>(std::stoul(value));
            std::size_t count; input >> preamble[1] >> preamble[2] >> count;
            if (!input || count > 501) throw std::invalid_argument("Invalid chapter arguments");
            std::vector<Chapter> chapters;
            for (std::size_t i = 0; i < count; ++i) {
                std::uint32_t start; std::string title; input >> start >> title;
                if (!input) throw std::invalid_argument("Missing chapter arguments");
                chapters.push_back({start, text_from_hex(title)});
            }
            encoded = write_chapter_data(chapters, preamble);
            if (!encoded.empty()) document = read_chapter_data(encoded);
        } else {
            document = read_chapter_data(unhex(value));
            if (command == "chapters-edit") {
                std::size_t index; std::uint32_t start; std::string title; input >> index >> start >> title;
                if (!input || index >= document.root.children.size()) throw std::invalid_argument("Invalid chapter edit");
                auto& atom = document.root.children[index];
                if (atom.type != "chap") throw std::invalid_argument("Not a chapter");
                atom.start_ms = start;
                for (auto& child : atom.children) if (child.type == "name") { child.text = text_from_hex(title); break; }
            }
            encoded = write_chapter_data(document);
        }
        std::cout << "{\"ok\":true,\"encoded\":"; hex(encoded);
        if (!encoded.empty()) {
            // Re-read the bytes: edited titles may have been device-truncated.
            document = read_chapter_data(encoded);
            std::cout << ",\"document\":"; chapter_json(document);
            std::cout << ",\"blob\":"; hex(write_chapter_blob(document));
        }
        std::cout << '}';
    } else if (command == "hash58" || command == "hash58-sign" || command == "hash58-verify") {
        std::string data; input >> data;
        if (!input) throw std::invalid_argument("Missing HASH58 input");
        const auto firewire = unhex(value);
        auto database = unhex(data);
        if (command == "hash58") {
            const auto signature = compute_hash58(firewire, database);
            std::cout << "{\"ok\":true,\"signature\":"; hex(signature); std::cout << '}';
        } else if (command == "hash58-sign") {
            sign_hash58(database, firewire);
            std::cout << "{\"ok\":true,\"encoded\":"; hex(database);
            std::cout << ",\"verified\":" << (verify_hash58(database, firewire) ? "true" : "false") << '}';
        } else {
            const auto verified = verify_hash58(database, firewire);
            std::cout << "{\"ok\":true,\"verified\":" << (verified ? "true" : "false") << '}';
        }
    } else if (command == "references") {
        // Diagnostic for real device databases: what does the reference check
        // consider inconsistent, and which datasets are not inspected at all?
        const auto bytes = unhex(value);
        const auto report = inspect_database_references(read_database(bytes));
        std::cout << "{\"ok\":true,\"consistent\":" << (report.references_consistent() ? "true" : "false")
                  << ",\"complete\":" << (report.complete ? "true" : "false") << ",\"issues\":[";
        for (std::size_t at = 0; at < report.issues.size(); ++at) {
            const auto& issue = report.issues[at];
            if (at) std::cout << ',';
            std::cout << "{\"code\":\"" << reference_issue_name(issue.code) << "\",\"dataset\":"
                      << issue.dataset_type << ",\"identity\":" << issue.identity
                      << ",\"related\":" << (issue.related_record_offset ? "true" : "false") << '}';
        }
        std::cout << "],\"uninspected\":[";
        for (std::size_t at = 0; at < report.uninspected_dataset_types.size(); ++at) {
            if (at) std::cout << ',';
            std::cout << report.uninspected_dataset_types[at];
        }
        std::cout << "]}";
    } else if (command == "time-utc") {
        std::int64_t timestamp; input >> timestamp;
        if (!input) throw std::invalid_argument("Missing timestamp");
        const auto context = context_for(value);
        const auto offset = context.offset_at_unix(timestamp);
        const auto mac = context.unix_to_mac(timestamp);
        std::cout << "{\"ok\":true,\"offset\":" << offset << ",\"mac\":" << mac << ",\"unix\":";
        signed_number(context.mac_to_unix(mac)); std::cout << '}';
    } else if (command == "time-local") {
        std::uint64_t mac; input >> mac;
        if (!input || mac > 0xffffffffULL) throw std::invalid_argument("Invalid device timestamp");
        const auto context = context_for(value);
        const auto unix_time = context.mac_to_unix(static_cast<std::uint32_t>(mac));
        std::cout << "{\"ok\":true,\"unix\":"; signed_number(unix_time); std::cout << '}';
    } else if (command == "time-preferences") {
        std::string fallback; std::int64_t now; input >> fallback >> now;
        if (!input) throw std::invalid_argument("Missing preference context arguments");
        const auto context = read_device_time_context(unhex(value), fallback == "-" ? std::nullopt : std::optional<std::int32_t>{std::stoi(fallback)});
        std::cout << "{\"ok\":true,\"name\":"; json_string(context.name());
        std::cout << ",\"source\":" << static_cast<int>(context.source()) << ",\"offset\":" << context.offset_at_unix(now) << '}';
    } else if (command == "prefs" || command == "prefs-limit") {
        auto prefs = read_smart_preferences(unhex(value));
        if (command == "prefs-limit") {
            std::uint64_t limit; input >> limit;
            if (!input || limit > 0xffffffffULL) throw std::invalid_argument("Invalid playlist limit");
            prefs.limit_value = static_cast<std::uint32_t>(limit);
        }
        std::cout << "{\"ok\":true,\"live_update\":" << unsigned(prefs.live_update) << ",\"check_rules\":" << unsigned(prefs.check_rules)
                  << ",\"check_limits\":" << unsigned(prefs.check_limits) << ",\"limit_type\":" << unsigned(prefs.limit_type)
                  << ",\"limit_sort\":" << unsigned(prefs.limit_sort) << ",\"limit_value\":" << prefs.limit_value;
        std::cout << ",\"match_checked_only\":";
        if (prefs.match_checked_only) std::cout << unsigned(*prefs.match_checked_only); else std::cout << "null";
        std::cout << ",\"reverse_sort\":";
        if (prefs.reverse_sort) std::cout << unsigned(*prefs.reverse_sort); else std::cout << "null";
        std::cout << ",\"encoded\":"; hex(write_smart_preferences(prefs)); std::cout << '}';
    } else if (command == "rules" || command == "rule-text" || command == "rule-number") {
        auto document = read_smart_rules(unhex(value));
        if (command != "rules") {
            if (document.root.rules.empty()) throw std::invalid_argument("No rule to edit");
            auto& rule = document.root.rules.front();
            if (command == "rule-text") {
                std::string text; input >> text;
                if (!input) throw std::invalid_argument("Missing rule text");
                const auto bytes = unhex(text);
                set_smart_rule_text(rule, {reinterpret_cast<const char*>(bytes.data()), bytes.size()});
            } else {
                auto numeric = smart_rule_numeric(rule).value_or(SmartNumericValue{});
                input >> numeric.from_value >> numeric.from_date >> numeric.from_units >> numeric.to_value >> numeric.to_date >> numeric.to_units;
                if (!input) throw std::invalid_argument("Missing numeric rule values");
                set_smart_rule_numeric(rule, numeric);
            }
        }
        const auto encoded = write_smart_rules(document);
        std::cout << "{\"ok\":true,\"document\":"; rules_json(document.root);
        std::cout << ",\"encoded\":"; hex(encoded); std::cout << '}';
    } else throw std::invalid_argument("Unknown probe command");
}
}
int main() {
    std::string line;
    while (std::getline(std::cin, line)) {
        // Buffer each response so a throwing operation cannot leave partial JSON.
        std::ostringstream output;
        auto* original = std::cout.rdbuf(output.rdbuf());
        try {
            std::istringstream input(line);
            execute(input);
            std::cout.rdbuf(original);
            std::cout << output.str() << '\n';
        } catch (const std::exception& error) {
            std::cout.rdbuf(original);
            std::cout << "{\"ok\":false,\"error\":"; json_string(error.what()); std::cout << "}\n";
        }
    }
}
