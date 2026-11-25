// SPDX-License-Identifier: MIT
#include "sync_playlist_planner.hpp"
#include <utility>
#include <variant>

namespace deintunes::desktop::qt {
namespace {

using ipod::DatabaseContent;
using ipod::MediaRecord;
using ipod::RecordIndex;

// The MHOD type of a playlist title (playlist_properties).
constexpr std::uint32_t k_mhod_title = 1;
// MHOD objects that mark a smart playlist (media_addition.cpp uses the same pair).
constexpr std::uint32_t k_mhod_smart_rules = 50, k_mhod_smart_rules_2 = 51;

// Same projection as library_sync.cpp: a missing field is zero, never a guess.
std::uint64_t number(const DatabaseContent& database, const RecordIndex& record,
                     std::string_view name) {
    const auto value = database.field(record, name);
    if (!value) return 0;
    if (const auto* unsigned_value = std::get_if<std::uint64_t>(&*value)) return *unsigned_value;
    if (const auto* signed_value = std::get_if<std::int64_t>(&*value))
        return *signed_value < 0 ? 0 : static_cast<std::uint64_t>(*signed_value);
    if (const auto* real = std::get_if<float>(&*value))
        return *real <= 0.0f ? 0 : static_cast<std::uint64_t>(*real);
    return 0;
}

// Last definition wins, exactly like the track projection of the core.
std::string text_of(const MediaRecord& record, std::uint32_t type) {
    std::string result;
    for (const auto& object : record.metadata)
        if (object.type && *object.type == type && object.text) result = *object.text;
    return result;
}

std::string canonical(const std::string& path) {
    return stable_path_key(path_from_utf8(path));
}

} // namespace

std::vector<DevicePlaylistFacts> read_device_playlists(const DatabaseContent& database) {
    std::vector<DevicePlaylistFacts> rows;
    rows.reserve(database.playlists.size());
    for (const auto& row : database.playlists) {
        DevicePlaylistFacts facts;
        facts.datasetType = row.dataset_type;
        facts.playlistId = number(database, row.record.chunk, "playlist_id");
        facts.master = number(database, row.record.chunk, "master_flag") != 0;
        facts.folder = number(database, row.record.chunk, "parent_folder_playlist_id") != 0;
        facts.category = row.dataset_type == 5;
        facts.podcast = row.dataset_type == 3;
        facts.title = text_of(row.record, k_mhod_title);
        for (const auto& object : row.record.metadata)
            if (object.type && (*object.type == k_mhod_smart_rules ||
                                *object.type == k_mhod_smart_rules_2)) {
                facts.smart = true;
                break;
            }
        facts.trackIds.reserve(row.entries.size());
        for (const auto& entry : row.entries)
            facts.trackIds.push_back(
                static_cast<std::uint32_t>(number(database, entry.record.chunk, "track_id")));
        rows.push_back(std::move(facts));
    }
    return rows;
}

PlaylistTrackIdentityIndex PlaylistTrackIdentityIndex::build(
    const std::map<std::string, std::uint32_t>& sourcePathToDbTrackId,
    const std::set<std::string>& pendingAddSourcePaths,
    const std::set<std::string>& validSourcePaths,
    const std::map<std::string, std::string>& sourcePathAliases) {
    PlaylistTrackIdentityIndex index;
    for (const auto& [source, target] : sourcePathAliases)
        index.aliases_[canonical(source)] = canonical(target);
    const auto apply = [&index](const std::string& path) {
        auto key = canonical(path);
        const auto alias = index.aliases_.find(key);
        if (alias != index.aliases_.end()) key = alias->second;
        return key;
    };
    for (const auto& [path, id] : sourcePathToDbTrackId)
        if (id) index.dbTrackIds_[apply(path)] = id;
    for (const auto& path : pendingAddSourcePaths) index.pendingAdd_.insert(apply(path));
    for (const auto& path : validSourcePaths) index.valid_.insert(apply(path));
    return index;
}

std::string PlaylistTrackIdentityIndex::canonical_source_path(std::string_view path) const {
    const auto key = canonical(std::string(path));
    const auto alias = aliases_.find(key);
    return alias == aliases_.end() ? key : alias->second;
}

std::optional<ResolvedPlaylistTrack> PlaylistTrackIdentityIndex::resolve_playlist_source(
    std::string_view path) const {
    // resolve_playlist_source of sync/track_identity.py:74-83.
    const auto key = canonical_source_path(path);
    const auto known = dbTrackIds_.find(key);
    if (known != dbTrackIds_.end() && known->second)
        return ResolvedPlaylistTrack{key, known->second, false};
    if (pendingAdd_.contains(key)) return ResolvedPlaylistTrack{key, 0, true};
    // A file that exists but belongs to no device track cannot be attached, and
    // neither can an unknown path: both stay unresolved instead of being guessed.
    // `valid_` therefore never changes the answer; it is kept so the index has the
    // reference's three inputs and a caller can tell the cases apart.
    return std::nullopt;
}

namespace {

// _playlist_payload of sync_playlist_planner.py:128-154.
PlannedPlaylist playlist_payload(const SyncPlaylistFile& source,
                                 const PlaylistTrackIdentityIndex& index) {
    PlannedPlaylist payload;
    payload.isNew = true;
    payload.playlistId = source.playlist_id;
    payload.title = source.title;
    payload.sourcePath = source.source_path;
    payload.totalEntries = source.total_entries;
    payload.skippedPaths = source.skipped_paths;
    std::size_t unresolved = 0;
    for (const auto& item : source.items) {
        const auto resolved = index.resolve_playlist_source(item.source_path);
        if (!resolved) {
            ++unresolved;
            payload.skippedPaths.push_back(item.source_path);
            continue;
        }
        payload.items.push_back({resolved->sourcePath, resolved->dbTrackId});
    }
    payload.skippedEntries = source.skipped_entries + unresolved;
    return payload;
}

// _playlist_needs_update of sync_playlist_planner.py:156-180.
bool playlist_needs_update(const DevicePlaylistFacts& existing, const PlannedPlaylist& desired,
                           const PlaylistTrackIdentityIndex& index) {
    if (existing.title != desired.title) return true;
    std::vector<std::uint32_t> desired_ids;
    bool has_pending_add = false;
    for (const auto& item : desired.items) {
        if (item.dbTrackId) {
            desired_ids.push_back(item.dbTrackId);
            continue;
        }
        if (index.resolve_playlist_source(item.sourcePath)) {
            has_pending_add = true;
            continue;
        }
        return true; // an item the device can never take
    }
    if (has_pending_add) return true;
    std::vector<std::uint32_t> existing_ids;
    existing_ids.reserve(existing.trackIds.size());
    for (const auto id : existing.trackIds)
        if (id) existing_ids.push_back(id);
    return existing_ids != desired_ids;
}

} // namespace

SyncPlaylistPlan build_sync_playlist_plan(const SyncPlaylistPlannerInput& input) {
    // build_sync_playlist_changes of sync_playlist_planner.py:29-126.
    SyncPlaylistPlan plan;
    if (!input.discovery) return plan;
    const auto index = PlaylistTrackIdentityIndex::build(
        input.sourcePathToDbTrackId, input.pendingAddSourcePaths, input.validSourcePaths,
        input.sourcePathAliases);
    std::map<std::uint64_t, const DevicePlaylistFacts*> existing_by_id;
    std::map<std::uint64_t, const DevicePlaylistFacts*> managed_existing;
    for (const auto& existing : input.existingPlaylists) {
        if (existing.master) continue;
        if (!existing.playlistId) continue;
        const auto [position, inserted] = existing_by_id.emplace(existing.playlistId, &existing);
        // The primary row defines the user playlist even when its dataset-3
        // mirror appears earlier in the physical database.
        if (!inserted && existing.datasetType == 2 && position->second->datasetType != 2)
            position->second = &existing;
        if (is_managed_sync_playlist_id(existing.playlistId) && !existing.smart &&
            !existing.category && !existing.podcast && !existing.folder)
            managed_existing.emplace(existing.playlistId, &existing);
    }
    const std::set<std::uint64_t> current_ids(input.discovery->source_playlist_ids.begin(),
                                              input.discovery->source_playlist_ids.end());
    for (const auto& source : input.discovery->playlists) {
        if (input.restrictToSelection &&
            !input.selectedPlaylistSourceKeys.contains(source.source_path))
            continue;
        auto payload = playlist_payload(source, index);
        const auto existing = existing_by_id.find(source.playlist_id);
        if (existing == existing_by_id.end()) {
            if (payload.items.empty()) {
                plan.held.push_back(std::move(payload));
                continue;
            }
            plan.toAdd.push_back(std::move(payload));
            continue;
        }
        if (existing->second->master || existing->second->smart || existing->second->category ||
            existing->second->podcast || existing->second->folder) continue;
        payload.isNew = false;
        if (payload.skippedEntries || (payload.items.empty() && !existing->second->trackIds.empty())) {
            plan.held.push_back(std::move(payload));
            continue;
        }
        if (playlist_needs_update(*existing->second, payload, index))
            plan.toEdit.push_back(std::move(payload));
    }
    // A selective or incomplete scan says nothing about missing source files
    // outside the chosen/read scope. It cannot authorize their removal.
    if (!input.restrictToSelection && !input.discovery->incomplete)
        for (const auto& [id, existing] : managed_existing)
            if (!current_ids.contains(id)) plan.toRemove.push_back(*existing);
    return plan;
}

} // namespace deintunes::desktop::qt
