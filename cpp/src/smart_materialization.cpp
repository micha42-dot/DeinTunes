// SPDX-License-Identifier: MIT
// Format reference: retained iOpenPod MHYP/MHIP writers, native/LICENSE-iOpenPod.
#include "deintunes/ipod/smart_materialization.hpp"
#include "binary.hpp"
#include "record_fields.hpp"
#include "podcast_context.hpp"
#include <algorithm>
#include <limits>

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr std::size_t max_tracks = 100000;
void cancelled(const std::stop_token& stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Smart playlist materialization cancelled");
}
std::uint64_t number(Bytes header, std::string_view name) {
    return record_unsigned(header, name);
}
struct Documents {
    const std::vector<std::uint8_t>* preferences = nullptr;
    const std::vector<std::uint8_t>* rules = nullptr;
};
Documents inspect(const RecordDocument& source, const std::stop_token& stop, bool require_smart = true) {
    cancelled(stop);
    (void)write_record(source); // Validate owning structures before interpretation.
    if (magic_at(source.header, 0) != "mhyp" || !number(source.header, "playlist_id") || number(source.header, "master_flag") ||
        (number(source.header, "playlist_kind_flags") & 0x100) || number(source.header, "mhsd5_type"))
        throw std::invalid_argument("Expected a flat, nonmaster, noncategory smart playlist");
    Documents result;
    for (const auto& object : source.metadata) {
        cancelled(stop);
        const auto type = read_le<std::uint32_t>(object, 12);
        if (type == 52 || type == 53) throw std::invalid_argument("Unexpected dependent library index in smart playlist");
        if (type == 50) {
            if (result.preferences) throw std::invalid_argument("Duplicate smart playlist preferences");
            (void)read_smart_preferences(object); result.preferences = &object;
        } else if (type == 51) {
            if (result.rules) throw std::invalid_argument("Duplicate smart playlist rules");
            (void)read_smart_rules(object); result.rules = &object;
        }
    }
    if (bool(result.preferences) != bool(result.rules) || (require_smart && !result.preferences))
        throw std::invalid_argument("Missing complete smart playlist documents");
    return result;
}
void position(RecordDocument& entry, std::uint32_t value) {
    playlist_position(entry, value);
}
std::uint64_t database_number(const DatabaseContent& database, const RecordIndex& record, std::string_view field) {
    const auto value = database.field(record, field);
    if (!value || !std::holds_alternative<std::uint64_t>(*value)) throw std::invalid_argument("Missing playlist identity field");
    return std::get<std::uint64_t>(*value);
}
}
static PlaylistMaterialization materialize_flat_impl(
    const RecordDocument& source, std::span<const SmartTrack> tracks,
    std::span<const std::uint64_t> selection, std::stop_token stop, bool require_smart, bool allow_repeated = false) {
    cancelled(stop);
    if (tracks.size() > max_tracks || selection.size() > max_tracks || source.entries.size() > max_tracks)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many smart playlist tracks");
    (void)inspect(source, stop, require_smart);
    std::unordered_map<std::uint32_t, const SmartTrack*> by_id;
    by_id.reserve(tracks.size());
    for (const auto& track : tracks) {
        cancelled(stop);
        if (!track.track_id || track.track_id > std::numeric_limits<std::uint32_t>::max() ||
            !by_id.emplace(static_cast<std::uint32_t>(track.track_id), &track).second)
            throw std::invalid_argument("Missing, duplicate or nondevice track identity");
    }
    std::unordered_map<std::uint32_t, std::vector<const RecordDocument*>> retained;
    retained.reserve(source.entries.size());
    std::vector<std::uint32_t> previous;
    previous.reserve(source.entries.size());
    for (const auto& entry : source.entries) {
        cancelled(stop);
        const auto id = static_cast<std::uint32_t>(number(entry.header, "track_id"));
        if (!id || number(entry.header, "podcast_group_flag") || number(entry.header, "group_id_ref") ||
            number(entry.header, "unk0x24_group_persistent_id"))
            throw std::invalid_argument("Grouped smart playlist entries require a separate materializer");
        const auto track = by_id.find(id);
        if (track == by_id.end() || (!allow_repeated && retained.contains(id)))
            throw std::invalid_argument("Stale or repeated smart playlist track reference");
        retained[id].push_back(&entry);
        const auto persistent = number(entry.header, "track_persistent_id");
        if (persistent && persistent != track->second->persistent_id)
            throw std::invalid_argument("Playlist track persistent identity differs from the source track");
        // Reject malformed positions even on entries being removed. A corrupt
        // source must not become an apparently successful membership deletion.
        unsigned positions = 0;
        for (const auto& object : entry.metadata) if (read_le<std::uint32_t>(object, 12) == 100) {
            if (++positions > 1) throw std::invalid_argument("Ambiguous playlist entry position");
            (void)read_le<std::uint32_t>(object, read_le<std::uint32_t>(object, 4));
        }
        previous.push_back(id);
    }
    SmartPlaylistMaterialization output;
    RecordDocument result;
    result.header = source.header; result.metadata = source.metadata;
    result.trailing_bytes = source.trailing_bytes; result.playlist_string_count_bias = source.playlist_string_count_bias;
    result.entries.reserve(selection.size());
    std::unordered_set<std::uint32_t> selected;
    std::unordered_map<std::uint32_t, std::size_t> used;
    selected.reserve(selection.size());
    std::vector<std::uint32_t> ordered;
    ordered.reserve(selection.size());
    for (const auto value : selection) {
        cancelled(stop);
        if (!value || value > std::numeric_limits<std::uint32_t>::max()) throw std::invalid_argument("Selection lacks device track identity");
        const auto id = static_cast<std::uint32_t>(value);
        const auto track = by_id.find(id);
        if (track == by_id.end() || (!selected.insert(id).second && !allow_repeated)) throw std::invalid_argument("Missing or repeated selected track");
        const auto old = retained.find(id);
        const auto occurrence = used[id]++;
        if (old != retained.end() && occurrence < old->second.size()) {
            auto entry = *old->second[occurrence]; position(entry, static_cast<std::uint32_t>(ordered.size())); result.entries.push_back(std::move(entry));
        } else {
            PlaylistEntryValues entry;
            entry.track_id = id; entry.position = static_cast<std::uint32_t>(ordered.size()); entry.track_persistent_id = track->second->persistent_id;
            result.entries.push_back(read_record(write_playlist_entry(entry)));
            output.added_track_ids.push_back(id);
        }
        ordered.push_back(id);
    }
    for (const auto id : previous) {
        if (used[id]) --used[id];
        else output.removed_track_ids.push_back(id);
    }
    output.selection_changed = previous != ordered;
    cancelled(stop);
    output.bytes = write_record(result);
    output.content_changed = output.bytes != write_record(source);
    cancelled(stop); return output;
}
PlaylistMaterialization materialize_flat_playlist(const RecordDocument& source, std::span<const SmartTrack> tracks,
    std::span<const std::uint64_t> selection, std::stop_token stop, bool allow_repeated_tracks) {
    return materialize_flat_impl(source, tracks, selection, stop, false, allow_repeated_tracks);
}
SmartPlaylistMaterialization materialize_smart_playlist(const RecordDocument& source, std::span<const SmartTrack> tracks,
    std::span<const std::uint64_t> selection, std::stop_token stop) {
    return materialize_flat_impl(source, tracks, selection, stop, true);
}
SmartPlaylistDatabaseDraft refresh_primary_smart_playlist(
    const DatabaseContent& database, std::uint64_t playlist_id, const SmartPlaylistRefreshOptions& options) {
    cancelled(options.stop);
    if (!playlist_id) throw std::invalid_argument("Missing smart playlist identity");
    if (options.mode != SmartRefreshMode::live_only && options.mode != SmartRefreshMode::explicit_refresh)
        throw std::invalid_argument("Unknown smart playlist refresh mode");
    const PlaylistRecord* primary = nullptr;
    std::vector<const PlaylistRecord*> mirrors;
    std::unordered_set<std::uint32_t> datasets;
    for (const auto& playlist : database.playlists) {
        cancelled(options.stop);
        if (database_number(database, playlist.record.chunk, "playlist_id") != playlist_id) continue;
        if (!datasets.insert(playlist.dataset_type).second) throw std::invalid_argument("Ambiguous playlist identity within a dataset");
        if (playlist.dataset_type == 2) primary = &playlist;
        mirrors.push_back(&playlist);
    }
    if (!primary) throw std::invalid_argument("Missing primary smart playlist");
    const auto record = [&](const PlaylistRecord& row) {
        const auto& chunk = row.record.chunk; return read_record(database.bytes({chunk.offset, chunk.total_length}));
    };
    const auto source = record(*primary);
    const auto documents = inspect(source, options.stop);
    const auto preferences = read_smart_preferences(*documents.preferences);
    if (!preferences.live_update && options.mode == SmartRefreshMode::live_only) {
        auto unchanged = rewrite_database_records(database.bytes(), {});
        cancelled(options.stop); return {std::move(unchanged), {}, {}, false, false, 0, {}, {}};
    }
    auto tracks = smart_tracks_from_database(database, options.device_time, options.stop);
    const auto memberships = smart_memberships_from_database(database, options.stop);
    SmartEvaluationOptions evaluation{options.now_unix};
    evaluation.device_time = options.device_time; evaluation.playlists = &memberships;
    evaluation.random_seed = options.random_seed; evaluation.max_rule_evaluations = options.max_rule_evaluations; evaluation.stop = options.stop;
    const auto rules = read_smart_rules(*documents.rules);
    const auto selected = evaluate_smart_playlist(preferences, rules.root, tracks, evaluation);
    std::optional<std::vector<PodcastTrack>> podcast_tracks;
    std::optional<detail::PodcastEntryContext> podcast_ids;
    std::vector<RecordReplacement> edits;
    SmartPlaylistDatabaseDraft output;
    output.evaluated = true;
    for (const auto mirror : mirrors) {
        cancelled(options.stop);
        auto snapshot = record(*mirror);
        const auto other = inspect(snapshot, options.stop);
        if (*other.preferences != *documents.preferences || *other.rules != *documents.rules)
            throw std::invalid_argument("Conflicting smart playlist documents across datasets");
        PlaylistMaterialization materialized;
        if (mirror->dataset_type == 3 && (database_number(database, mirror->record.chunk, "playlist_kind_flags") & 1)) {
            if (!podcast_tracks) { podcast_tracks = podcast_tracks_from_database(database, options.stop); podcast_ids = detail::podcast_entry_context(database, options.stop); }
            PodcastGroupingOptions grouping{podcast_ids->next}; grouping.reserved_entry_ids = podcast_ids->reserved; grouping.stop = options.stop;
            auto grouped = materialize_podcast_playlist(snapshot, *podcast_tracks, selected, grouping);
            detail::advance_podcast_entry_context(*podcast_ids, grouped);
            output.added_group_ids = std::move(grouped.added_group_ids); output.removed_group_ids = std::move(grouped.removed_group_ids);
            materialized = std::move(grouped.playlist);
        } else materialized = materialize_smart_playlist(snapshot, tracks, selected, options.stop);
        if (mirror == primary) {
            output.added_track_ids = std::move(materialized.added_track_ids); output.removed_track_ids = std::move(materialized.removed_track_ids);
            output.selection_changed = materialized.selection_changed;
        }
        if (materialized.content_changed) { edits.push_back({mirror->record.chunk.offset, std::move(materialized.bytes)}); ++output.changed_records; }
    }
    cancelled(options.stop);
    output.database = rewrite_database_records(database.bytes(), edits);
    cancelled(options.stop); return output;
}
} // namespace deintunes::ipod
