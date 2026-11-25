// SPDX-License-Identifier: MIT
#include "sync_playlist_commit.hpp"
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/playlist_authoring.hpp"
#include "deintunes/ipod/playlist_materialization.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include "deintunes/ipod/smart_evaluation.hpp"
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <variant>

namespace deintunes::desktop::qt {
namespace {

using ipod::DatabaseContent;
using ipod::DatasetIndex;
using ipod::DatabaseListEdit;
using ipod::DatabaseListRecord;
using ipod::ExistingDatabaseRecord;
using ipod::PlaylistEntryValues;
using ipod::RecordDocument;
using ipod::RecordIndex;
using Bytes = std::vector<std::uint8_t>;

constexpr std::uint32_t mhod_smart_rules = 50, mhod_smart_rules_2 = 51;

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

// _is_regular_playlist_mirror_candidate of sync_executor.py:194-202: a dataset-2
// row that is neither a category row nor a podcast row. Masters never reach the
// plan as updates, so the mirror set cannot swallow one.
bool is_regular_mirror_candidate(std::uint32_t datasetType, bool category, bool podcast,
                                 bool smart) {
    if (datasetType != 0 && datasetType != 2) return false;
    if (category || podcast) return false;
    (void)smart; // the reference does not exclude smart rows here either
    return true;
}

struct DatasetBuckets {
    const DatasetIndex* dataset2 = nullptr;
    const DatasetIndex* dataset3 = nullptr;
    const DatasetIndex* dataset5 = nullptr;
};

DatasetBuckets find_buckets(const DatabaseContent& database) {
    DatasetBuckets buckets;
    for (const auto& dataset : database.index.datasets) {
        if (!dataset.list_magic) continue;
        if (dataset.type == 2 && !buckets.dataset2) buckets.dataset2 = &dataset;
        else if (dataset.type == 3 && !buckets.dataset3) buckets.dataset3 = &dataset;
        else if (dataset.type == 5 && !buckets.dataset5) buckets.dataset5 = &dataset;
    }
    return buckets;
}

// The row facts the commit needs, read from the parsed playlist records so the
// smart marker comes from the MHOD objects instead of a header field.
struct RowFacts {
    std::uint64_t playlistId = 0;
    std::uint32_t datasetType = 0;
    bool master = false;
    bool smart = false;
};

RowFacts row_facts(const DatabaseContent& database, const RecordIndex& record) {
    RowFacts facts;
    facts.playlistId = number(database, record, "playlist_id");
    facts.master = number(database, record, "master_flag") != 0;
    for (const auto& row : database.playlists)
        if (row.record.chunk.offset == record.offset) {
            facts.datasetType = row.dataset_type;
            for (const auto& object : row.record.metadata)
                if (object.type && (*object.type == mhod_smart_rules ||
                                    *object.type == mhod_smart_rules_2)) {
                    facts.smart = true;
                    break;
                }
            break;
        }
    return facts;
}

// One dataset's pending work: which rows leave, which get new bytes and which
// rows are appended. `changed` stays false while nothing touches the dataset.
struct BucketPlan {
    const DatasetIndex* dataset = nullptr;
    std::set<std::uint64_t> removeIds;
    std::map<std::size_t, Bytes> replace; // source offset -> owned record bytes
    std::vector<Bytes> append;
    bool changed = false;
};

void check(const std::stop_token& stop) {
    if (stop.stop_requested()) throw std::runtime_error("playlist commit cancelled");
}

std::uint64_t persistent_id_for(std::span<const ipod::SmartTrack> tracks, std::uint32_t trackId) {
    for (const auto& track : tracks)
        if (track.track_id == trackId) return track.persistent_id;
    return 0;
}

// _remove_playlist of sync_executor.py:1843-1865: a row leaves when its id
// matches, it is not a master and its dataset matches the removal's target —
// with the mirrored case covering both regular datasets at once.
bool removal_applies(std::uint32_t targetType, bool mirroredRegular, std::uint32_t existingType,
                     std::uint32_t bucketType) {
    if (!targetType) return true;
    if (targetType == existingType || targetType == bucketType) return true;
    return mirroredRegular && (existingType == 2 || existingType == 3) &&
           (bucketType == 2 || bucketType == 3);
}

} // namespace

std::optional<SyncPlaylistCommitDraft> build_sync_playlist_commit(
    const SyncPlaylistCommitInput& input, std::stop_token stop) {
    if (!input.database || !input.plan) return std::nullopt;
    if (input.plan->empty()) return std::nullopt;
    if (stop.stop_requested()) return std::nullopt;
    const auto& database = *input.database;
    const auto buckets = find_buckets(database);
    if (!buckets.dataset2) return std::nullopt; // needs the standard container
    const auto tracks = ipod::smart_tracks_from_database(database, input.deviceTime, stop);
    if (stop.stop_requested()) return std::nullopt;

    std::map<std::uint32_t, BucketPlan> plans;
    for (const auto type : {2U, 3U, 5U}) {
        const auto* dataset =
            type == 2 ? buckets.dataset2 : type == 3 ? buckets.dataset3 : buckets.dataset5;
        if (dataset) plans[type].dataset = dataset;
    }
    SyncPlaylistCommitDraft draft;

    // Removals first, exactly like the reference.
    for (const auto& row : input.plan->toRemove) {
        if (!row.playlistId || row.master) continue;
        const auto mirrored =
            row.datasetType == 2 && input.mirrorIntoDataset3 && buckets.dataset3 &&
            is_regular_mirror_candidate(row.datasetType, row.category, row.podcast, row.smart);
        bool removed = false;
        for (auto& [bucketType, plan] : plans) {
            for (const auto& record : plan.dataset->records) {
                const auto existing = row_facts(database, record);
                if (existing.playlistId != row.playlistId || existing.master) continue;
                const auto existingType = existing.datasetType ? existing.datasetType : bucketType;
                if (!removal_applies(row.datasetType, mirrored, existingType, bucketType)) continue;
                plan.removeIds.insert(row.playlistId);
                plan.changed = true;
                removed = true;
            }
        }
        if (removed) draft.removed.push_back(row.playlistId);
        else ++draft.skipped;
    }

    // Adds and edits, merged into the target buckets. A source playlist file is
    // always a regular playlist, so it belongs to dataset 2 plus the dataset-3
    // mirror when the device carries one (sync_executor.py:1908-1916).
    const auto merge = [&](const PlannedPlaylist& planned, bool isNew) {
        std::vector<std::uint32_t> targets{2};
        if (input.mirrorIntoDataset3 && buckets.dataset3) targets.push_back(3);
        std::vector<std::uint64_t> selected;
        selected.reserve(planned.items.size());
        for (const auto& item : planned.items) {
            if (item.dbTrackId) selected.push_back(item.dbTrackId);
            else ++draft.skipped;
        }
        for (const auto type : targets) {
            const auto found = plans.find(type);
            if (found == plans.end()) continue;
            auto& plan = found->second;
            const RecordIndex* existing = nullptr;
            for (const auto& record : plan.dataset->records) {
                const auto facts = row_facts(database, record);
                if (facts.playlistId == planned.playlistId && !facts.master) {
                    existing = &record;
                    break;
                }
            }
            if (existing) {
                try {
                    const auto document = ipod::read_record(
                        database.bytes({existing->offset, existing->total_length}));
                    const auto materialized =
                        ipod::materialize_flat_playlist(document, tracks, selected, stop);
                    if (materialized.content_changed) {
                        plan.replace.emplace(existing->offset, materialized.bytes);
                        plan.changed = true;
                        draft.edited.push_back(planned.playlistId);
                    }
                } catch (const std::exception&) {
                    ++draft.skipped;
                }
                continue;
            }
            // Nothing to replace: only a planned addition may author a row here.
            if (!isNew || selected.empty()) {
                ++draft.skipped;
                continue;
            }
            ipod::NewManagedPlaylist row;
            row.playlist_id = planned.playlistId;
            row.title = planned.title;
            row.tracks.reserve(planned.items.size());
            for (const auto& item : planned.items)
                if (item.dbTrackId)
                    row.tracks.push_back(
                        {item.dbTrackId, persistent_id_for(tracks, item.dbTrackId)});
            ipod::NewPlaylistAuthoringOptions options;
            options.database_id = input.databaseId;
            options.timestamp_unix = input.timestampUnix;
            options.device_time = input.deviceTime;
            try {
                plan.append.push_back(ipod::author_new_playlist_row(row, options));
                plan.changed = true;
                draft.added.push_back(planned.playlistId);
            } catch (const std::exception&) {
                ++draft.skipped;
            }
        }
    };
    for (const auto& planned : input.plan->toAdd) merge(planned, true);
    for (const auto& planned : input.plan->toEdit) merge(planned, false);

    std::vector<DatabaseListEdit> edits;
    for (auto& [bucketType, plan] : plans) {
        (void)bucketType;
        check(stop);
        if (!plan.changed) continue;
        DatabaseListEdit edit{plan.dataset->chunk.offset, {}};
        for (const auto& record : plan.dataset->records) {
            check(stop);
            const auto facts = row_facts(database, record);
            if (facts.playlistId && !facts.master && plan.removeIds.contains(facts.playlistId))
                continue;
            const auto replacement = plan.replace.find(record.offset);
            if (replacement != plan.replace.end())
                edit.records.push_back(std::move(replacement->second));
            else edit.records.push_back(ExistingDatabaseRecord{record.offset});
        }
        for (auto& bytes : plan.append) edit.records.push_back(std::move(bytes));
        edits.push_back(std::move(edit));
    }
    if (edits.empty()) return std::nullopt;
    const auto composed = ipod::rebuild_database_lists(database.bytes(), edits, {}, {}, stop);
    draft.database = composed.draft.bytes;
    // Dataset-3 mirrors are copies of one user playlist, not extra changes.
    const auto distinct = [](auto& ids) {
        std::set<std::uint64_t> seen;
        std::erase_if(ids, [&seen](auto id) { return !seen.insert(id).second; });
    };
    distinct(draft.added);
    distinct(draft.edited);
    distinct(draft.removed);
    if (draft.empty()) return std::nullopt;
    return draft;
}

} // namespace deintunes::desktop::qt
