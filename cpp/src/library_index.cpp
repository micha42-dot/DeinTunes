// SPDX-License-Identifier: MIT
// Format/sort reference: retained iOpenPod mhod52_writer, native/LICENSE-iOpenPod.
#include "deintunes/ipod/library_index.hpp"
#include "binary.hpp"
#include "generated_fields.hpp"
#include <algorithm>
#include <array>
#include <numeric>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr std::size_t max_tracks = 100000, max_input = 64 * 1024 * 1024, max_keys = 8 * 1024 * 1024;
constexpr LibrarySort sorts[]{LibrarySort::title, LibrarySort::album, LibrarySort::artist, LibrarySort::genre,
    LibrarySort::composer, LibrarySort::show, LibrarySort::season, LibrarySort::episode, LibrarySort::album_artist};
void check_cancelled(const std::stop_token& stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Library index computation cancelled");
}
std::size_t sort_slot(LibrarySort kind) {
    const auto found = std::find(std::begin(sorts), std::end(sorts), kind);
    if (found == std::end(sorts)) throw std::invalid_argument("Unsupported library sort category");
    return static_cast<std::size_t>(found - std::begin(sorts));
}
std::string_view prefer(const std::string& sort, const std::string& display) { return sort.empty() ? display : sort; }
struct PreparedTrack {
    std::array<std::uint32_t, 7> text;
    std::uint32_t disc, track, season, episode;
};
struct PreparedLibrary { std::vector<LibraryTextKey> texts; std::vector<PreparedTrack> tracks; };
PreparedLibrary prepare(std::span<const LibraryIndexTrack> tracks, std::stop_token stop) {
    check_cancelled(stop);
    if (tracks.size() > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many library tracks");
    PreparedLibrary result;
    result.tracks.reserve(tracks.size());
    std::unordered_map<std::string_view, std::uint32_t> interned;
    std::size_t input_size = 0, key_size = 0;
    const auto intern = [&](std::string_view value) {
        check_cancelled(stop);
        if (value.size() > max_input - input_size) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Library text budget exceeded");
        input_size += value.size();
        if (const auto found = interned.find(value); found != interned.end()) return found->second;
        auto prepared = make_library_text_key(value);
        if (prepared.sort_key.size() > max_keys - key_size) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Library key budget exceeded");
        key_size += prepared.sort_key.size();
        const auto index = static_cast<std::uint32_t>(result.texts.size());
        interned.emplace(value, index); result.texts.push_back(std::move(prepared)); return index;
    };
    for (const auto& track : tracks) {
        const auto album_artist = !track.sort_album_artist.empty() ? std::string_view{track.sort_album_artist} :
            !track.album_artist.empty() ? std::string_view{track.album_artist} : prefer(track.sort_artist, track.artist);
        result.tracks.push_back({{intern(prefer(track.sort_name, track.title)), intern(prefer(track.sort_album, track.album)),
            intern(prefer(track.sort_artist, track.artist)), intern(track.genre), intern(prefer(track.sort_composer, track.composer)),
            intern(prefer(track.sort_show, track.show_name)), intern(album_artist)},
            track.disc_number, track.track_number, track.season_number, track.episode_number});
    }
    return result;
}
LibraryIndex build(const PreparedLibrary& library, LibrarySort kind, std::stop_token stop) {
    check_cancelled(stop);
    (void)sort_slot(kind);
    LibraryIndex result{kind, {}, {}};
    result.positions.resize(library.tracks.size()); std::iota(result.positions.begin(), result.positions.end(), 0U);
    const auto key = [&](const PreparedTrack& track, std::size_t field) -> const std::u32string& { return library.texts[track.text[field]].sort_key; };
    std::size_t comparisons = 0;
    const bool cancellable = stop.stop_possible();
    std::stable_sort(result.positions.begin(), result.positions.end(), [&](auto left, auto right) {
        if (cancellable && (comparisons++ & 1023) == 0) check_cancelled(stop);
        const auto& a = library.tracks[left]; const auto& b = library.tracks[right];
        const auto &at = key(a, 0), &bt = key(b, 0), &aa = key(a, 1), &ba = key(b, 1), &ar = key(a, 2), &br = key(b, 2);
        switch (kind) {
        case LibrarySort::title: return at < bt;
        case LibrarySort::album: return std::tie(aa, a.disc, a.track, at) < std::tie(ba, b.disc, b.track, bt);
        case LibrarySort::artist: return std::tie(ar, aa, a.disc, a.track, at) < std::tie(br, ba, b.disc, b.track, bt);
        case LibrarySort::genre: return std::tie(key(a, 3), ar, aa, a.disc, a.track, at) < std::tie(key(b, 3), br, ba, b.disc, b.track, bt);
        case LibrarySort::composer: return std::tie(key(a, 4), aa, a.disc, a.track, at) < std::tie(key(b, 4), ba, b.disc, b.track, bt);
        case LibrarySort::show: return std::tie(key(a, 5), a.season, a.episode, at) < std::tie(key(b, 5), b.season, b.episode, bt);
        case LibrarySort::season: return std::tie(a.season, a.episode, key(a, 5), at) < std::tie(b.season, b.episode, key(b, 5), bt);
        case LibrarySort::episode: return std::tie(a.episode, a.season, key(a, 5), at) < std::tie(b.episode, b.season, key(b, 5), bt);
        case LibrarySort::album_artist: return std::tie(key(a, 6), aa, a.disc, a.track, at) < std::tie(key(b, 6), ba, b.disc, b.track, bt);
        }
        return false;
    });
    for (std::size_t i = 0; i < result.positions.size(); ++i) {
        if ((i & 1023) == 0) check_cancelled(stop);
        const auto& track = library.tracks[result.positions[i]];
        const auto field = kind == LibrarySort::album ? 1U : kind == LibrarySort::artist ? 2U : kind == LibrarySort::genre ? 3U :
            kind == LibrarySort::composer ? 4U : kind == LibrarySort::show ? 5U : kind == LibrarySort::album_artist ? 6U : 0U;
        const auto letter = kind == LibrarySort::season || kind == LibrarySort::episode ? std::uint16_t{'0'} : library.texts[track.text[field]].jump_letter;
        if (result.jumps.empty() || result.jumps.back().letter != letter) result.jumps.push_back({letter, static_cast<std::uint32_t>(i), 0});
        ++result.jumps.back().count;
    }
    return result;
}
void put(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value, std::size_t size = 4) {
    require_range(bytes, at, size, bytes.size());
    for (std::size_t i = 0; i < size; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
std::vector<std::uint8_t> mhod(std::uint32_t type, std::size_t size, LibrarySort sort, std::size_t count) {
    std::vector<std::uint8_t> bytes(size);
    std::copy_n("mhod", 4, bytes.begin()); put(bytes, 4, 24); put(bytes, 8, static_cast<std::uint32_t>(size));
    put(bytes, 12, type); put(bytes, 24, static_cast<std::uint32_t>(sort)); put(bytes, 28, static_cast<std::uint32_t>(count));
    return bytes;
}
void validate(const LibraryIndex& index) {
    (void)sort_slot(index.sort);
    if (index.positions.size() > max_tracks || index.jumps.size() > index.positions.size())
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Library index exceeds track budget");
    std::vector<bool> seen(index.positions.size());
    for (auto position : index.positions) {
        if (position >= seen.size() || seen[position]) throw std::invalid_argument("Library positions are not a permutation");
        seen[position] = true;
    }
    std::size_t end = 0;
    for (const auto& jump : index.jumps) {
        if (jump.start != end || jump.count == 0 || jump.count > index.positions.size() - end)
            throw std::invalid_argument("Jump groups do not partition the index");
        end += jump.count;
    }
    if (end != index.positions.size()) throw std::invalid_argument("Incomplete library jump groups");
}
std::vector<std::uint8_t> encode52(const LibraryIndex& index) {
    auto bytes = mhod(52, 72 + index.positions.size() * 4, index.sort, index.positions.size());
    for (std::size_t i = 0; i < index.positions.size(); ++i) put(bytes, 72 + i * 4, index.positions[i]);
    return bytes;
}
std::vector<std::uint8_t> encode53(const LibraryIndex& index) {
    auto bytes = mhod(53, 40 + index.jumps.size() * 12, index.sort, index.jumps.size());
    for (std::size_t i = 0; i < index.jumps.size(); ++i) {
        put(bytes, 40 + i * 12, index.jumps[i].letter, 2); put(bytes, 44 + i * 12, index.jumps[i].start); put(bytes, 48 + i * 12, index.jumps[i].count);
    }
    return bytes;
}
std::vector<LibrarySort> categories(LibraryIndexOptions options) {
    std::vector<LibrarySort> result{LibrarySort::title, LibrarySort::album, LibrarySort::artist, LibrarySort::genre, LibrarySort::composer};
    if (options.include_video) result.insert(result.end(), {LibrarySort::show, LibrarySort::season, LibrarySort::episode});
    if (options.include_album_artist) result.push_back(LibrarySort::album_artist);
    return result;
}
struct Template { std::uint32_t type; LibrarySort sort; std::size_t header, end; };
Template inspect(Bytes bytes, std::size_t tracks) {
    const auto chunk = chunk_at(bytes, 0, bytes.size()); expect(chunk, "mhod");
    if (chunk.header_length < 24 || chunk.total_length != bytes.size()) throw std::invalid_argument("Invalid library index metadata");
    const auto type = read_le<std::uint32_t>(bytes, 12);
    if (type != 52 && type != 53) throw std::invalid_argument("Expected library index metadata");
    const auto prefix = chunk.header_length + (type == 52 ? 48U : 16U);
    require_range(bytes, 0, prefix, bytes.size());
    const auto sort = static_cast<LibrarySort>(read_le<std::uint32_t>(bytes, chunk.header_length)); (void)sort_slot(sort);
    const auto count = read_le<std::uint32_t>(bytes, chunk.header_length + 4);
    if (count > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Library index exceeds track budget");
    require_range(bytes, prefix, static_cast<std::size_t>(count) * (type == 52 ? 4 : 12), bytes.size());
    std::vector<bool> seen(type == 52 ? count : 0);
    std::size_t next = 0;
    if (type == 52 && count != tracks) throw std::invalid_argument("Index count differs from master entries");
    for (std::size_t i = 0; i < count; ++i) {
        if (type == 52) {
            const auto value = read_le<std::uint32_t>(bytes, prefix + i * 4);
            if (value >= count || seen[value]) throw std::invalid_argument("Invalid existing library permutation");
            seen[value] = true;
        } else {
            const auto at = prefix + i * 12;
            if (read_le<std::uint16_t>(bytes, at + 2) != 0) throw std::invalid_argument("Unknown nonzero jump-row padding; refusing to discard it");
            const auto start = read_le<std::uint32_t>(bytes, at + 4), length = read_le<std::uint32_t>(bytes, at + 8);
            if (start != next || length == 0 || length > tracks - next) throw std::invalid_argument("Invalid existing jump ranges");
            next += length;
        }
    }
    if (type == 53 && next != tracks) throw std::invalid_argument("Incomplete existing jump ranges");
    return {type, sort, chunk.header_length, prefix + static_cast<std::size_t>(count) * (type == 52 ? 4 : 12)};
}
std::vector<std::uint8_t> preserve_template(Bytes source, const Template& info, Bytes generated) {
    const auto prefix = info.header + (info.type == 52 ? 48U : 16U);
    const auto canonical_prefix = info.type == 52 ? 72U : 40U;
    const auto size = prefix + generated.size() - canonical_prefix + source.size() - info.end;
    if (size > 16 * 1024 * 1024) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Library index template exceeds budget");
    std::vector<std::uint8_t> result(source.begin(), source.begin() + static_cast<std::ptrdiff_t>(prefix));
    put(result, info.header + 4, read_le<std::uint32_t>(generated, 28));
    result.insert(result.end(), generated.begin() + canonical_prefix, generated.end());
    result.insert(result.end(), source.begin() + static_cast<std::ptrdiff_t>(info.end), source.end());
    put(result, 8, static_cast<std::uint32_t>(result.size())); return result;
}
}
LibraryIndex build_library_index(std::span<const LibraryIndexTrack> tracks, LibrarySort sort, std::stop_token stop) {
    check_cancelled(stop); (void)sort_slot(sort); return build(prepare(tracks, stop), sort, stop);
}
std::vector<std::uint8_t> write_library_index52(const LibraryIndex& index) { validate(index); return encode52(index); }
std::vector<std::uint8_t> write_library_index53(const LibraryIndex& index) { validate(index); return encode53(index); }
std::vector<std::vector<std::uint8_t>> write_library_indices(std::span<const LibraryIndexTrack> tracks, LibraryIndexOptions options, std::stop_token stop) {
    check_cancelled(stop);
    if (tracks.empty()) return {};
    const auto prepared = prepare(tracks, stop);
    std::vector<std::vector<std::uint8_t>> result;
    for (const auto sort : categories(options)) {
        const auto index = build(prepared, sort, stop); result.push_back(encode52(index)); result.push_back(encode53(index));
    }
    return result;
}
RecordDocument rebuild_master_library_indices(const RecordDocument& master, std::span<const LibraryIndexTrack> tracks, LibraryIndexOptions options, std::stop_token stop, std::optional<std::size_t> source_index_track_count) {
    check_cancelled(stop);
    if (source_index_track_count && *source_index_track_count > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Source library index exceeds track budget");
    (void)write_record(master); // Validate the owning record before interpreting it.
    if (magic_at(master.header, 0) != "mhyp" || master.header.size() <= 20 || master.header[20] != 1)
        throw std::invalid_argument("Library indices require a master playlist");
    if (tracks.size() != master.entries.size()) throw std::invalid_argument("Track count differs from master playlist entries");
    std::vector<std::optional<Template>> templates;
    std::vector<std::size_t> dropped;
    std::array<std::array<bool, 2>, 9> present{};
    bool existing = false;
    std::size_t permutations = 0, jumps = 0;
    for (std::size_t at = 0; at < master.metadata.size(); ++at) {
        const auto& object = master.metadata[at];
        check_cancelled(stop);
        const auto type = read_le<std::uint32_t>(object, 12);
        if (type != 52 && type != 53) { templates.push_back(std::nullopt); continue; }
        // A category the retained writer does not know — an iPod mini carries 36
        // — cannot be re-permuted for a new track count. Its indices are dropped,
        // which is exactly what the reference rewrite produces: it emits only its
        // own categories and never preserves a foreign one.
        const auto chunk = chunk_at(object, 0, object.size());
        if (chunk.header_length < 24 || chunk.total_length != object.size())
            throw std::invalid_argument("Invalid library index metadata");
        const auto category = read_le<std::uint32_t>(object, chunk.header_length);
        if (std::find(std::begin(sorts), std::end(sorts), static_cast<LibrarySort>(category)) == std::end(sorts)) {
            dropped.push_back(at);
            templates.push_back(std::nullopt);
            continue;
        }
        const auto info = inspect(object, source_index_track_count.value_or(tracks.size()));
        auto& slot = present[sort_slot(info.sort)][type - 52];
        if (slot) throw std::invalid_argument("Duplicate library index category");
        slot = true; templates.push_back(info); existing = true;
        if (type == 52) ++permutations; else ++jumps;
    }
    // Older firmware carries the permutations (MHOD 52) and no letter-jump table
    // at all — an iPod mini has no 53 anywhere. Only that whole shape is allowed
    // to have halves; a master that mixes halves of one category is inconsistent.
    if (!(permutations > 0 && jumps == 0))
        for (const auto& pair : present)
            if (pair[0] != pair[1]) throw std::invalid_argument("Incomplete library index pair");
    const auto prepared = prepare(tracks, stop);
    std::array<std::array<std::vector<std::uint8_t>, 2>, 9> generated;
    if (existing) {
        for (std::size_t i = 0; i < present.size(); ++i) if (present[i][0]) {
            const auto index = build(prepared, sorts[i], stop); generated[i] = {encode52(index), encode53(index)};
        }
    }
    std::vector<std::vector<std::uint8_t>> metadata;
    metadata.reserve(master.metadata.size() + 2 * std::size(categories(options)));
    for (std::size_t i = 0; i < master.metadata.size(); ++i) {
        if (std::find(dropped.begin(), dropped.end(), i) != dropped.end()) continue;
        if (templates[i]) {
            const auto& info = *templates[i];
            metadata.push_back(preserve_template(master.metadata[i], info,
                generated[sort_slot(info.sort)][info.type - 52]));
        } else {
            metadata.push_back(master.metadata[i]);
        }
    }
    if (!existing && !tracks.empty()) {
        for (const auto sort : categories(options)) {
            const auto index = build(prepared, sort, stop);
            metadata.push_back(encode52(index)); metadata.push_back(encode53(index));
        }
    }
    auto result = master;
    result.metadata = std::move(metadata);
    (void)write_record(result); // Enforce whole-record limits before returning.
    check_cancelled(stop);
    return result;
}
std::vector<LibraryIndexTrack> library_tracks_from_database(const DatabaseContent& database, std::stop_token stop) {
    check_cancelled(stop);
    if (database.tracks.size() > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many library tracks");
    std::vector<LibraryIndexTrack> result;
    result.reserve(database.tracks.size());
    std::size_t input_size = 0;
    for (const auto& record : database.tracks) {
        check_cancelled(stop);
        LibraryIndexTrack track;
        std::string* fields[]{&track.title, &track.album, &track.artist, &track.genre, &track.composer, &track.album_artist, &track.show_name,
            &track.sort_name, &track.sort_album, &track.sort_artist, &track.sort_composer, &track.sort_album_artist, &track.sort_show};
        static_assert(std::size(fields) == std::size(library_text_mhod_types));
        for (const auto& object : record.metadata) {
            if (!object.type) continue;
            for (std::size_t i = 0; i < std::size(fields); ++i) if (*object.type == library_text_mhod_types[i]) {
                if (!object.text) throw std::invalid_argument("Library sort text has unsupported encoding");
                if (object.text->size() > 65536 || object.text->size() > max_input - input_size)
                    throw DatabaseError(DatabaseErrorCode::too_large, object.chunk.offset, "Library text budget exceeded");
                input_size += object.text->size();
                *fields[i] = *object.text;
            }
        }
        const auto number = [&](std::string_view name) -> std::uint32_t {
            const auto value = database.field(record.chunk, name);
            return value ? static_cast<std::uint32_t>(std::get<std::uint64_t>(*value)) : 0;
        };
        track.track_number = number("track_number"); track.disc_number = number("disc_number");
        track.season_number = number("season_number"); track.episode_number = number("episode_number");
        result.push_back(std::move(track));
    }
    return result;
}
DatabaseRecordRewrite rebuild_primary_library_indices(const DatabaseContent& database, LibraryIndexOptions options, std::stop_token stop) {
    check_cancelled(stop);
    if (database.tracks.size() > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many library tracks");
    const PlaylistRecord* master = nullptr;
    for (const auto& playlist : database.playlists) if (playlist.dataset_type == 2) {
        const auto flag = database.field(playlist.record.chunk, "master_flag");
        if (flag && std::get<std::uint64_t>(*flag) == 1) {
            if (master) throw std::invalid_argument("Ambiguous primary master playlist");
            master = &playlist;
        }
    }
    if (!master) throw std::invalid_argument("Missing primary master playlist");
    if (master->entries.size() != database.tracks.size()) throw std::invalid_argument("Primary master track count mismatch");
    const auto track_id = [&](const RecordIndex& record) {
        const auto value = database.field(record, "track_id");
        if (!value || !std::holds_alternative<std::uint64_t>(*value)) throw std::invalid_argument("Missing library track ID");
        return static_cast<std::uint32_t>(std::get<std::uint64_t>(*value));
    };
    std::unordered_set<std::uint32_t> track_ids;
    for (const auto& track : database.tracks) {
        check_cancelled(stop);
        const auto id = track_id(track.chunk);
        if (!id || !track_ids.insert(id).second) throw std::invalid_argument("Missing or duplicate library track ID");
    }
    for (const auto& entry : master->entries) {
        check_cancelled(stop);
        const auto id = track_id(entry.record.chunk);
        if (!track_ids.erase(id)) throw std::invalid_argument("Primary master contains a missing or repeated track ID");
    }
    if (!track_ids.empty()) throw std::invalid_argument("Primary master omits library tracks");
    const auto& chunk = master->record.chunk;
    const auto source = read_record(database.bytes({chunk.offset, chunk.total_length}));
    const auto rebuilt = rebuild_master_library_indices(source, library_tracks_from_database(database, stop), options, stop);
    const std::array<RecordReplacement, 1> edit{{{chunk.offset, write_record(rebuilt)}}};
    auto result = rewrite_database_records(database.bytes(), edit);
    check_cancelled(stop); return result;
}
} // namespace deintunes::ipod
