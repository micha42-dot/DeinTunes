// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database_references.hpp"
#include "binary.hpp"
#include "generated_fields.hpp"
#include <algorithm>
#include <map>
#include <set>

namespace deintunes::ipod {
namespace {
using namespace detail;
template<std::size_t N> consteval FieldDescriptor field(const FieldDescriptor (&fields)[N], std::string_view name) {
    for (const auto& item : fields) if (item.name == name) return item;
    throw "Missing generated reference field";
}
constexpr auto track_id = field(mhit_fields, "track_id"), persistent_id = field(mhit_fields, "db_track_id"), track_alias = field(mhit_fields, "db_track_id_2"),
    album_ref = field(mhit_fields, "album_id"), artist_ref = field(mhit_fields, "artist_id_ref");
constexpr auto album_id = field(mhia_fields, "album_id"), album_track = field(mhia_fields, "album_track_db_id"), artist_id = field(mhii_fields, "artist_id");
constexpr auto playlist_id = field(mhyp_fields, "playlist_id"), playlist_alias = field(mhyp_fields, "playlist_id_2"), master = field(mhyp_fields, "master_flag"),
    kind = field(mhyp_fields, "playlist_kind_flags"), parent_id = field(mhyp_fields, "parent_folder_playlist_id");
constexpr auto entry_track = field(mhip_fields, "track_id"), entry_persistent = field(mhip_fields, "track_persistent_id"), entry_id = field(mhip_fields, "group_id"),
    group_flag = field(mhip_fields, "podcast_group_flag"), group_ref = field(mhip_fields, "group_id_ref");
std::uint64_t number(const DatabaseContent& db, const RecordIndex& record, const FieldDescriptor& descriptor) {
    if (record.header_length < descriptor.minimum_header) return 0;
    const auto header = db.bytes({record.offset, record.header_length});
    require_range(header, descriptor.offset, descriptor.size, header.size());
    switch (descriptor.kind) {
    case FieldKind::u8: return header[descriptor.offset];
    case FieldKind::u16: return read_le<std::uint16_t>(header, descriptor.offset);
    case FieldKind::u32: return read_le<std::uint32_t>(header, descriptor.offset);
    case FieldKind::u64: return read_le<std::uint64_t>(header, descriptor.offset);
    default: throw std::logic_error("Non-integral reference descriptor");
    }
}
void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Database reference inspection cancelled");
}
struct ReportFull {};
struct Reporter {
    DatabaseReferenceReport report;
    std::size_t limit;
    void add(ReferenceIssueCode code, const RecordIndex& record, std::uint32_t dataset, std::uint64_t id, std::optional<std::size_t> related = {}) {
        if (report.issues.size() >= limit) { report.complete = false; throw ReportFull{}; }
        report.issues.push_back({code, record.offset, dataset, id, related});
    }
};
using IdentityMap = std::map<std::uint64_t, const RecordIndex*>;
void identity(Reporter& out, IdentityMap& ids, const RecordIndex& record, std::uint32_t dataset, std::uint64_t id, ReferenceIssueCode missing, ReferenceIssueCode duplicate) {
    if (!id) { out.add(missing, record, dataset, 0); return; }
    const auto [where, added] = ids.emplace(id, &record);
    if (!added) out.add(duplicate, record, dataset, id, where->second->offset);
}
}
std::string_view reference_issue_name(ReferenceIssueCode code) {
#define NAME(value) case ReferenceIssueCode::value: return #value
    switch (code) {
    NAME(missing_dataset); NAME(duplicate_dataset); NAME(unsupported_track_dataset);
    NAME(missing_track_id); NAME(duplicate_track_id); NAME(missing_track_persistent_id); NAME(duplicate_track_persistent_id); NAME(conflicting_track_alias);
    NAME(missing_album_id); NAME(duplicate_album_id); NAME(missing_artist_id); NAME(duplicate_artist_id);
    NAME(dangling_album); NAME(dangling_artist); NAME(dangling_album_track);
    NAME(missing_playlist_id); NAME(duplicate_playlist_id); NAME(conflicting_playlist_alias);
    NAME(missing_master); NAME(duplicate_master); NAME(master_missing_track); NAME(master_duplicate_track);
    NAME(dangling_track); NAME(conflicting_entry_persistent_id); NAME(missing_entry_track);
    NAME(duplicate_entry_id); NAME(unsupported_group_flag); NAME(invalid_group_header); NAME(unexpected_group_header); NAME(dangling_group);
    NAME(dangling_parent); NAME(parent_not_folder); NAME(folder_cycle);
    }
#undef NAME
    throw std::invalid_argument("Unknown reference issue code");
}
DatabaseReferenceReport inspect_database_references(const DatabaseContent& db, ReferenceCheckLimits limits, std::stop_token stop) {
    check(stop);
    if (!limits.issues) throw std::invalid_argument("Reference issue budget must be positive");
    if (db.index.datasets.size() > limits.datasets) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Reference dataset budget exceeded");
    std::size_t records = 0, entries = 0;
    for (const auto& dataset : db.index.datasets) {
        check(stop);
        if (dataset.records.size() > limits.records - records) throw DatabaseError(DatabaseErrorCode::too_large, dataset.chunk.offset, "Reference record budget exceeded");
        records += dataset.records.size();
    }
    for (const auto& playlist : db.playlists) {
        check(stop);
        if (playlist.entries.size() > limits.playlist_entries - entries) throw DatabaseError(DatabaseErrorCode::too_large, playlist.record.chunk.offset, "Reference entry budget exceeded");
        entries += playlist.entries.size();
    }
    Reporter out{{}, limits.issues};
    try {
        std::map<std::uint32_t, const RecordIndex*> datasets;
        std::set<std::uint32_t> opaque;
        for (const auto& dataset : db.index.datasets) {
            check(stop);
            const auto [previous, added] = datasets.emplace(dataset.type, &dataset.chunk);
            if (dataset.list_magic && !added) out.add(ReferenceIssueCode::duplicate_dataset, dataset.chunk, dataset.type, dataset.type, previous->second->offset);
            if (!dataset.list_magic) opaque.insert(dataset.type);
            if ((dataset.type == 6 || dataset.type == 10) && !dataset.records.empty()) out.add(ReferenceIssueCode::unsupported_track_dataset, dataset.chunk, dataset.type, dataset.type);
        }
        out.report.uninspected_dataset_types.assign(opaque.begin(), opaque.end());
        const RecordIndex root{"mhbd", 0, db.index.header_length, db.index.total_length};
        for (const auto required : {1U, 2U}) if (!datasets.contains(required)) out.add(ReferenceIssueCode::missing_dataset, root, required, required);
        IdentityMap tracks, persistent, albums, artists;
        for (const auto& row : db.tracks) {
            check(stop); const auto& record = row.chunk;
            const auto id = number(db, record, track_id), pid = number(db, record, persistent_id), alias = number(db, record, track_alias);
            identity(out, tracks, record, 1, id, ReferenceIssueCode::missing_track_id, ReferenceIssueCode::duplicate_track_id);
            identity(out, persistent, record, 1, pid, ReferenceIssueCode::missing_track_persistent_id, ReferenceIssueCode::duplicate_track_persistent_id);
            if (alias && alias != pid) out.add(ReferenceIssueCode::conflicting_track_alias, record, 1, alias);
        }
        for (const auto& row : db.albums) { check(stop); identity(out, albums, row.chunk, 4, number(db, row.chunk, album_id), ReferenceIssueCode::missing_album_id, ReferenceIssueCode::duplicate_album_id); }
        for (const auto& row : db.artists) { check(stop); identity(out, artists, row.chunk, 8, number(db, row.chunk, artist_id), ReferenceIssueCode::missing_artist_id, ReferenceIssueCode::duplicate_artist_id); }
        // A track reference can only dangle towards a list that exists. Real
        // devices without an artist list (an iPod mini, for example) still carry
        // artist ids that point at nothing; that is Apple's own data and not an
        // inconsistency the authoring path could or should repair.
        const auto has_album_list = datasets.contains(4U), has_artist_list = datasets.contains(8U);
        for (const auto& row : db.tracks) {
            check(stop); const auto album = number(db, row.chunk, album_ref), artist = number(db, row.chunk, artist_ref);
            if (has_album_list && album && !albums.contains(album)) out.add(ReferenceIssueCode::dangling_album, row.chunk, 1, album);
            if (has_artist_list && artist && !artists.contains(artist)) out.add(ReferenceIssueCode::dangling_artist, row.chunk, 1, artist);
        }
        for (const auto& row : db.albums) {
            check(stop); const auto representative = number(db, row.chunk, album_track);
            if (representative && !persistent.contains(representative)) out.add(ReferenceIssueCode::dangling_album_track, row.chunk, 4, representative);
        }
        std::map<std::uint32_t, std::map<std::uint64_t, const PlaylistRecord*>> lists;
        const PlaylistRecord* primary_master = nullptr;
        for (const auto& row : db.playlists) {
            check(stop); const auto& record = row.record.chunk;
            const auto id = number(db, record, playlist_id), alias = number(db, record, playlist_alias);
            auto& namespace_ids = lists[row.dataset_type];
            if (!id) out.add(ReferenceIssueCode::missing_playlist_id, record, row.dataset_type, 0);
            else {
                const auto [previous, added] = namespace_ids.emplace(id, &row);
                if (!added) out.add(ReferenceIssueCode::duplicate_playlist_id, record, row.dataset_type, id, previous->second->record.chunk.offset);
            }
            // Master rows use a different extended-header convention.
            const auto is_master = number(db, record, master) != 0;
            if (!is_master && alias && alias != id) out.add(ReferenceIssueCode::conflicting_playlist_alias, record, row.dataset_type, alias);
            if (row.dataset_type == 2 && is_master) {
                if (primary_master) out.add(ReferenceIssueCode::duplicate_master, record, 2, id, primary_master->record.chunk.offset);
                else primary_master = &row;
            }
        }
        if (datasets.contains(2) && !primary_master) out.add(ReferenceIssueCode::missing_master, *datasets.at(2), 2, 0);
        for (const auto& row : db.playlists) {
            check(stop); const auto& record = row.record.chunk;
            IdentityMap entry_ids, groups;
            const auto podcast = (number(db, record, kind) & 1) != 0;
            for (const auto& entry : row.entries) {
                check(stop); const auto& item = entry.record.chunk;
                const auto id = number(db, item, entry_id), flag = number(db, item, group_flag);
                if (id) {
                    const auto [previous, added] = entry_ids.emplace(id, &item);
                    if (!added) out.add(ReferenceIssueCode::duplicate_entry_id, item, row.dataset_type, id, previous->second->offset);
                }
                if (flag != 0 && flag != 256) out.add(ReferenceIssueCode::unsupported_group_flag, item, row.dataset_type, flag);
                if (flag == 256) {
                    if (row.dataset_type != 3 || !podcast) out.add(ReferenceIssueCode::unexpected_group_header, item, row.dataset_type, id);
                    if (!id || number(db, item, entry_track) || number(db, item, group_ref)) out.add(ReferenceIssueCode::invalid_group_header, item, row.dataset_type, id);
                    if (id) groups.emplace(id, &item);
                }
            }
            std::set<std::uint64_t> master_members;
            for (const auto& entry : row.entries) {
                check(stop); const auto& item = entry.record.chunk;
                const auto flag = number(db, item, group_flag);
                if (flag) continue;
                const auto id = number(db, item, entry_track), pid = number(db, item, entry_persistent), parent = number(db, item, group_ref);
                const auto target = tracks.find(id);
                if (!id) out.add(ReferenceIssueCode::missing_entry_track, item, row.dataset_type, 0);
                else if (target == tracks.end()) out.add(ReferenceIssueCode::dangling_track, item, row.dataset_type, id);
                else if (pid && pid != number(db, *target->second, persistent_id)) out.add(ReferenceIssueCode::conflicting_entry_persistent_id, item, row.dataset_type, pid, target->second->offset);
                if ((parent && !groups.contains(parent)) || (!groups.empty() && !parent)) out.add(ReferenceIssueCode::dangling_group, item, row.dataset_type, parent);
                if (&row == primary_master && id && !master_members.insert(id).second) out.add(ReferenceIssueCode::master_duplicate_track, item, 2, id);
            }
            if (&row == primary_master) for (const auto& [id, target] : tracks) {
                check(stop); if (!master_members.contains(id)) out.add(ReferenceIssueCode::master_missing_track, record, 2, id, target->offset);
            }
            const auto parent = number(db, record, parent_id);
            if (parent) {
                const auto found = lists.at(row.dataset_type).find(parent);
                if (found == lists.at(row.dataset_type).end()) out.add(ReferenceIssueCode::dangling_parent, record, row.dataset_type, parent);
                else if (!(number(db, found->second->record.chunk, kind) & 0x100)) out.add(ReferenceIssueCode::parent_not_folder, record, row.dataset_type, parent, found->second->record.chunk.offset);
            }
        }
        // Iterative coloring: long folder chains are O(n log n), never recursive.
        for (const auto& [dataset, rows] : lists) {
            std::map<std::uint64_t, unsigned> color;
            for (const auto& row : db.playlists) {
                check(stop); if (row.dataset_type != dataset) continue;
                auto current = number(db, row.record.chunk, playlist_id);
                std::vector<std::uint64_t> chain;
                while (current && rows.contains(current) && color[current] == 0) {
                    check(stop); color[current] = 1; chain.push_back(current);
                    current = number(db, rows.at(current)->record.chunk, parent_id);
                }
                if (current && color[current] == 1) {
                    const auto first = std::find(chain.begin(), chain.end(), current);
                    for (auto at = first; at != chain.end(); ++at) {
                        check(stop); const auto& node = rows.at(*at)->record.chunk;
                        out.add(ReferenceIssueCode::folder_cycle, node, dataset, *at);
                    }
                }
                for (const auto id : chain) color[id] = 2;
            }
        }
    } catch (const ReportFull&) { /* Partial diagnostics are explicitly marked. */ }
    check(stop); return std::move(out.report);
}
}
