// SPDX-License-Identifier: MIT
// Reference: retained sync/_playlist_builder.py, native/LICENSE-iOpenPod.
#include "deintunes/ipod/smart_refresh.hpp"
#include "podcast_context.hpp"
#include <algorithm>
#include <array>
#include <queue>

namespace deintunes::ipod {
namespace {
using Bytes = std::span<const std::uint8_t>;
void cancelled(const std::stop_token& stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Smart playlist batch cancelled");
}
std::uint64_t number(const DatabaseContent& db, const RecordIndex& row, std::string_view field) {
    const auto value = db.field(row, field);
    return value ? std::get<std::uint64_t>(*value) : 0;
}
struct Documents { Bytes prefs, rules; };
Documents documents(const DatabaseContent& db, const PlaylistRecord& row) {
    Documents result;
    for (const auto& object : row.record.metadata) {
        if (!object.type || (*object.type != 50 && *object.type != 51)) continue;
        auto& slot = *object.type == 50 ? result.prefs : result.rules;
        if (!slot.empty()) throw std::invalid_argument("Duplicate smart playlist document");
        slot = db.bytes({object.chunk.offset, object.chunk.total_length});
    }
    if (result.prefs.empty() != result.rules.empty()) throw std::invalid_argument("Incomplete smart playlist documents");
    return result;
}
struct Candidate {
    std::uint64_t id;
    const PlaylistRecord* primary;
    Documents documents;
    SmartPreferences prefs;
    SmartRuleDocument rules;
    bool active;
};
std::vector<std::uint64_t> dependencies(const SmartRules& root, const std::stop_token& stop) {
    std::vector<std::uint64_t> result;
    std::vector<const SmartRules*> pending{&root};
    while (!pending.empty()) {
        cancelled(stop);
        const auto group = pending.back(); pending.pop_back();
        for (const auto& rule : group->rules) {
            if (rule.group) pending.push_back(&*rule.group);
            else if (rule.field == 40) {
                if (rule.action != 1 && rule.action != 0x02000001) throw std::invalid_argument("Unsupported playlist membership action");
                const auto numeric = smart_rule_numeric(rule);
                if (!numeric) throw std::invalid_argument("Missing playlist dependency identity");
                result.push_back(numeric->from_value);
            }
        }
    }
    std::sort(result.begin(), result.end()); result.erase(std::unique(result.begin(), result.end()), result.end());
    return result;
}
bool same(Bytes a, Bytes b) { return std::equal(a.begin(), a.end(), b.begin(), b.end()); }
}
SmartPlaylistsDatabaseDraft refresh_all_primary_smart_playlists(
    const DatabaseContent& db, const SmartPlaylistRefreshOptions& options, SmartRefreshLimits limits) {
    cancelled(options.stop);
    if (options.mode != SmartRefreshMode::live_only && options.mode != SmartRefreshMode::explicit_refresh)
        throw std::invalid_argument("Unknown smart refresh mode");
    if (db.playlists.size() > 100000) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many source playlists");
    std::unordered_map<std::uint64_t, std::vector<const PlaylistRecord*>> mirrors;
    std::unordered_map<std::uint64_t, std::array<bool, 3>> seen;
    std::vector<Candidate> candidates;
    std::unordered_map<std::uint64_t, std::size_t> index;
    std::size_t document_bytes = 0, rule_nodes = 0;
    for (const auto& row : db.playlists) {
        cancelled(options.stop);
        const auto id = number(db, row.record.chunk, "playlist_id");
        if (!id) throw std::invalid_argument("Missing playlist identity");
        const auto slot = row.dataset_type == 2 ? 0 : row.dataset_type == 3 ? 1 : row.dataset_type == 5 ? 2 : 3;
        if (slot == 3) throw std::invalid_argument("Unexpected playlist dataset");
        if (seen[id][slot]) throw std::invalid_argument("Duplicate playlist identity within dataset");
        seen[id][slot] = true; mirrors[id].push_back(&row);
        if (row.dataset_type != 2 || number(db, row.record.chunk, "master_flag") ||
            (number(db, row.record.chunk, "playlist_kind_flags") & 0x100) || number(db, row.record.chunk, "mhsd5_type")) continue;
        const auto docs = documents(db, row);
        if (docs.prefs.empty()) continue;
        if (candidates.size() >= limits.max_playlists) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart playlist batch limit exceeded");
        for (const auto bytes : {docs.prefs, docs.rules}) {
            if (bytes.size() > limits.max_document_bytes - document_bytes)
                throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart batch document limit exceeded");
            document_bytes += bytes.size();
        }
        auto prefs = read_smart_preferences(docs.prefs);
        auto rules = read_smart_rules(docs.rules);
        std::vector<const SmartRules*> pending{&rules.root};
        while (!pending.empty()) {
            cancelled(options.stop);
            const auto group = pending.back(); pending.pop_back();
            if (rule_nodes >= limits.max_rule_nodes || group->rules.size() > limits.max_rule_nodes - rule_nodes - 1)
                throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart batch rule node limit exceeded");
            rule_nodes += 1 + group->rules.size();
            for (const auto& rule : group->rules) if (rule.group) pending.push_back(&*rule.group);
        }
        const auto active = prefs.live_update || options.mode == SmartRefreshMode::explicit_refresh;
        index.emplace(id, candidates.size());
        candidates.push_back({id, &row, docs, std::move(prefs), std::move(rules), active});
    }
    SmartPlaylistsDatabaseDraft output;
    output.playlists.reserve(candidates.size());
    for (const auto& candidate : candidates) output.playlists.push_back({candidate.id, {}, {}, false, false, 0, {}, {}});
    auto memberships = smart_memberships_from_database(db, options.stop);
    std::vector<std::vector<std::size_t>> users(candidates.size());
    std::vector<std::size_t> incoming(candidates.size());
    std::size_t edges = 0, active_count = 0;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto& candidate = candidates[i];
        if (!candidate.active) continue;
        ++active_count;
        if (!candidate.prefs.check_rules) continue;
        for (const auto id : dependencies(candidate.rules.root, options.stop)) {
            if (!memberships.contains(id)) throw std::invalid_argument("Missing referenced playlist in smart batch");
            const auto other = index.find(id);
            if (other == index.end() || !candidates[other->second].active) continue;
            if (edges >= limits.max_dependency_edges) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart dependency edge limit exceeded");
            ++edges; users[other->second].push_back(i); ++incoming[i];
        }
    }
    std::priority_queue<std::size_t, std::vector<std::size_t>, std::greater<>> ready;
    for (std::size_t i = 0; i < candidates.size(); ++i) if (candidates[i].active && !incoming[i]) ready.push(i);
    std::vector<std::size_t> order;
    while (!ready.empty()) {
        cancelled(options.stop);
        const auto i = ready.top(); ready.pop(); order.push_back(i);
        for (const auto user : users[i]) if (--incoming[user] == 0) ready.push(user);
    }
    if (order.size() != active_count) throw std::invalid_argument("Circular smart playlist dependency");
    // Frozen-only snapshots never need track adaptation or rule evaluation.
    const auto tracks = order.empty() ? std::vector<SmartTrack>{} : smart_tracks_from_database(db, options.device_time, options.stop);
    std::optional<std::vector<PodcastTrack>> podcast_tracks;
    std::optional<detail::PodcastEntryContext> podcast_ids;
    std::vector<RecordReplacement> edits;
    std::size_t pending_bytes = 0;
    for (const auto i : order) {
        cancelled(options.stop);
        const auto& candidate = candidates[i]; auto& report = output.playlists[i];
        SmartEvaluationOptions evaluation{options.now_unix}; evaluation.device_time = options.device_time;
        evaluation.playlists = &memberships; evaluation.random_seed = options.random_seed; evaluation.stop = options.stop;
        evaluation.max_rule_evaluations = options.max_rule_evaluations - output.rule_evaluations;
        const auto selection = evaluate_smart_playlist_detailed(candidate.prefs, candidate.rules.root, tracks, evaluation);
        output.rule_evaluations += selection.rule_evaluations;
        for (const auto mirror : mirrors.at(candidate.id)) {
            cancelled(options.stop);
            const auto docs = documents(db, *mirror);
            if (!same(docs.prefs, candidate.documents.prefs) || !same(docs.rules, candidate.documents.rules))
                throw std::invalid_argument("Conflicting smart playlist documents across batch mirrors");
            const auto& chunk = mirror->record.chunk;
            const auto source = read_record(db.bytes({chunk.offset, chunk.total_length}));
            PlaylistMaterialization result;
            if (mirror->dataset_type == 3 && (number(db, mirror->record.chunk, "playlist_kind_flags") & 1)) {
                if (!podcast_tracks) { podcast_tracks = podcast_tracks_from_database(db, options.stop); podcast_ids = detail::podcast_entry_context(db, options.stop); }
                PodcastGroupingOptions grouping{podcast_ids->next}; grouping.reserved_entry_ids = podcast_ids->reserved; grouping.stop = options.stop;
                auto grouped = materialize_podcast_playlist(source, *podcast_tracks, selection.track_ids, grouping);
                detail::advance_podcast_entry_context(*podcast_ids, grouped);
                report.added_group_ids = std::move(grouped.added_group_ids); report.removed_group_ids = std::move(grouped.removed_group_ids);
                result = std::move(grouped.playlist);
            } else result = materialize_smart_playlist(source, tracks, selection.track_ids, options.stop);
            if (mirror == candidate.primary) {
                report.added_track_ids = std::move(result.added_track_ids); report.removed_track_ids = std::move(result.removed_track_ids);
                report.selection_changed = result.selection_changed;
            }
            if (result.content_changed) {
                if (result.bytes.size() > limits.max_pending_bytes - pending_bytes)
                    throw DatabaseError(DatabaseErrorCode::too_large, chunk.offset, "Smart batch pending byte limit exceeded");
                pending_bytes += result.bytes.size(); edits.push_back({chunk.offset, std::move(result.bytes)}); ++report.changed_records;
            }
        }
        memberships[candidate.id] = {selection.track_ids.begin(), selection.track_ids.end()};
        report.evaluated = true; output.evaluation_order.push_back(candidate.id);
    }
    cancelled(options.stop); output.database = rewrite_database_records(db.bytes(), edits);
    cancelled(options.stop); return output;
}
} // namespace deintunes::ipod
