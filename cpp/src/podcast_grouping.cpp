// SPDX-License-Identifier: MIT
// Reference: retained mhyp_writer/mhip_writer, native/LICENSE-iOpenPod.
#include "deintunes/ipod/podcast_grouping.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "deintunes/ipod/smart_playlist.hpp"
#include "record_fields.hpp"
#include "text.hpp"
#include "podcast_context.hpp"
#include <algorithm>
#include <limits>

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr std::size_t max_tracks = 100000, max_text = 64 * 1024 * 1024;
void cancelled(const std::stop_token& stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Podcast grouping cancelled");
}
struct Group { std::string_view album; std::vector<const PodcastTrack*> tracks; };
std::unordered_map<std::uint32_t, const PodcastTrack*> identities(std::span<const PodcastTrack> tracks, const std::stop_token& stop) {
    if (tracks.size() > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many podcast source tracks");
    std::unordered_map<std::uint32_t, const PodcastTrack*> result; result.reserve(tracks.size());
    for (const auto& track : tracks) {
        cancelled(stop);
        if (!track.track_id || !result.emplace(track.track_id, &track).second) throw std::invalid_argument("Missing or duplicate podcast track ID");
    }
    return result;
}
std::vector<Group> plan(std::span<const PodcastTrack> episodes, const std::stop_token& stop) {
    if (episodes.size() > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many podcast episodes");
    std::unordered_set<std::uint32_t> ids; std::unordered_map<std::string_view, std::size_t> index;
    std::vector<Group> groups; std::size_t bytes = 0;
    for (const auto& track : episodes) {
        cancelled(stop);
        if (!track.track_id || !ids.insert(track.track_id).second) throw std::invalid_argument("Missing or duplicate podcast track ID");
        if (!track.album_available) throw std::invalid_argument("Required podcast album is unavailable");
        if (track.album.size() > 65536 || track.album.size() > max_text - bytes) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Podcast album text exceeds budget");
        bytes += track.album.size();
        if (decode_text(Bytes{reinterpret_cast<const std::uint8_t*>(track.album.data()), track.album.size()}, true) != track.album)
            throw std::invalid_argument("Podcast grouping requires decoded UTF-8 album text");
        const auto [at, added] = index.emplace(track.album, groups.size());
        if (added) groups.push_back({track.album, {}});
        groups[at->second].tracks.push_back(&track);
    }
    return groups;
}
RecordDocument new_group(std::string_view album, std::uint32_t id) {
    RecordDocument record; record.header.resize(mhip_header_size); std::copy_n("mhip", 4, record.header.begin());
    set_record_unsigned(record, "podcast_group_flag", 256); set_record_unsigned(record, "group_id", id);
    auto title = trim_unicode_whitespace(album); if (title.empty()) title = "Unknown";
    record.metadata.push_back(write_mhod_text(1, title)); return read_record(write_record(record));
}
class Allocator {
public:
    explicit Allocator(std::uint32_t first) : next_(first) { if (!first) throw std::invalid_argument("Podcast entry IDs must start above zero"); }
    void reserve(std::uint32_t id) { if (id) used_.insert(id); }
    std::optional<std::uint32_t> next() {
        while (next_ <= std::numeric_limits<std::uint32_t>::max() && used_.contains(static_cast<std::uint32_t>(next_))) ++next_;
        return next_ <= std::numeric_limits<std::uint32_t>::max() ? std::optional{static_cast<std::uint32_t>(next_)} : std::nullopt;
    }
    std::uint32_t allocate() {
        const auto id = next(); if (!id) throw std::out_of_range("Podcast entry ID space exhausted");
        used_.insert(*id); ++next_; return *id;
    }
private:
    std::uint64_t next_; std::unordered_set<std::uint32_t> used_;
};
struct EntryBudget {
    std::size_t bytes = 0, nodes = 1;
    void add_bytes(std::size_t count) {
        if (count > 16 * 1024 * 1024 - bytes) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Podcast record byte budget exceeded");
        bytes += count;
    }
    void add(const RecordDocument& entry) {
        if (nodes >= 100000 || entry.metadata.size() > 100000 - nodes - 1)
            throw DatabaseError(DatabaseErrorCode::too_large, 0, "Podcast record node budget exceeded");
        nodes += 1 + entry.metadata.size(); add_bytes(entry.header.size()); add_bytes(entry.trailing_bytes.size());
        for (const auto& object : entry.metadata) add_bytes(object.size());
    }
    void append(std::vector<RecordDocument>& entries, RecordDocument entry) { add(entry); entries.push_back(std::move(entry)); }
};
void validate_playlist(const RecordDocument& source) {
    (void)write_record(source);
    if (magic_at(source.header, 0) != "mhyp" || !record_unsigned(source.header, "playlist_id") || record_unsigned(source.header, "master_flag") ||
        !(record_unsigned(source.header, "playlist_kind_flags") & 1) || (record_unsigned(source.header, "playlist_kind_flags") & 0x100) || record_unsigned(source.header, "mhsd5_type"))
        throw std::invalid_argument("Expected ordinary podcast playlist");
    bool prefs = false, rules = false;
    for (const auto& object : source.metadata) {
        const auto type = read_le<std::uint32_t>(object, 12);
        if (type == 52 || type == 53) throw std::invalid_argument("Unexpected library index on podcast playlist");
        if (type == 50) { if (prefs) throw std::invalid_argument("Duplicate podcast preferences"); (void)read_smart_preferences(object); prefs = true; }
        if (type == 51) { if (rules) throw std::invalid_argument("Duplicate podcast rules"); (void)read_smart_rules(object); rules = true; }
    }
    if (prefs != rules) throw std::invalid_argument("Incomplete smart podcast documents");
}
std::uint64_t number(const DatabaseContent& db, const RecordIndex& record, std::string_view field) {
    const auto value = db.field(record, field); return value ? std::get<std::uint64_t>(*value) : 0;
}
}
PodcastGroupEntries write_podcast_group_entries(std::span<const PodcastTrack> episodes, std::uint32_t first, std::stop_token stop) {
    cancelled(stop); const auto groups = plan(episodes, stop); Allocator ids(first); PodcastGroupEntries result{{}, groups.size(), {}}; EntryBudget budget;
    if (episodes.size() + groups.size() > 49999) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Grouped podcast node budget exceeded");
    for (const auto& group : groups) {
        cancelled(stop); const auto parent = ids.allocate(); budget.append(result.entries, new_group(group.album, parent));
        for (const auto track : group.tracks) {
            cancelled(stop); PlaylistEntryValues entry; entry.track_id = track->track_id;
            entry.group_id = ids.allocate(); entry.group_id_ref = parent; entry.position = entry.group_id;
            budget.append(result.entries, read_record(write_playlist_entry(entry)));
        }
    }
    result.next_entry_id = ids.next(); cancelled(stop); return result;
}
PodcastPlaylistMaterialization materialize_podcast_playlist(const RecordDocument& source, std::span<const PodcastTrack> tracks,
    std::span<const std::uint64_t> selection, const PodcastGroupingOptions& options) {
    cancelled(options.stop);
    if (selection.size() > max_tracks || tracks.size() > max_tracks || options.reserved_entry_ids.size() > 1000000)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Podcast source resource limit exceeded");
    validate_playlist(source); const auto by_id = identities(tracks, options.stop);
    Allocator ids(options.first_new_entry_id);
    for (const auto id : options.reserved_entry_ids) ids.reserve(id);
    struct OldGroup { const RecordDocument* record; std::optional<std::string_view> album; bool dropped = false; };
    std::vector<OldGroup> old_groups; std::unordered_map<std::string_view, const RecordDocument*> groups_by_album;
    std::unordered_map<std::uint32_t, const RecordDocument*> old_tracks; std::unordered_set<std::uint32_t> entry_ids;
    std::vector<std::uint32_t> previous;
    bool grouped = false;
    for (const auto& entry : source.entries) grouped |= record_unsigned(entry.header, "podcast_group_flag") != 0;
    OldGroup* current = nullptr;
    for (const auto& entry : source.entries) {
        cancelled(options.stop);
        const auto flag = record_unsigned(entry.header, "podcast_group_flag"), id = record_unsigned(entry.header, "group_id");
        const auto track_id = static_cast<std::uint32_t>(record_unsigned(entry.header, "track_id"));
        if (id && !entry_ids.insert(static_cast<std::uint32_t>(id)).second) throw std::invalid_argument("Repeated podcast MHIP identity");
        ids.reserve(static_cast<std::uint32_t>(id));
        if (flag) {
            if (flag != 256 || !id || track_id || record_unsigned(entry.header, "group_id_ref")) throw std::invalid_argument("Invalid podcast group header");
            unsigned titles = 0;
            for (const auto& object : entry.metadata) {
                const auto type = read_le<std::uint32_t>(object, 12);
                if (type == 1) {
                    ++titles;
                    // Known string layout must be structurally complete even
                    // when its encoding is opaque. Extended layouts stay raw.
                    if (read_le<std::uint32_t>(object, 4) == 24) {
                        require_range(object, 0, 40, object.size());
                        require_range(object, 40, read_le<std::uint32_t>(object, 28), object.size());
                    }
                }
                if (type == 100) throw std::invalid_argument("Podcast group header has a child position");
            }
            if (titles != 1) throw std::invalid_argument("Podcast group title is missing or ambiguous");
            old_groups.push_back({&entry, {}}); current = &old_groups.back(); continue;
        }
        if (!track_id || !old_tracks.emplace(track_id, &entry).second || !by_id.contains(track_id)) throw std::invalid_argument("Missing, stale or repeated podcast episode");
        const auto track = by_id.at(track_id);
        if (!track->album_available) throw std::invalid_argument("Existing podcast member album is unavailable");
        const auto persistent = record_unsigned(entry.header, "track_persistent_id");
        if (persistent && persistent != track->persistent_id) throw std::invalid_argument("Podcast persistent track identity mismatch");
        if (record_unsigned(entry.header, "unk0x24_group_persistent_id")) throw std::invalid_argument("Group-only identity on episode");
        if (grouped) {
            if (!current || !id || record_unsigned(entry.header, "group_id_ref") != record_unsigned(current->record->header, "group_id"))
                throw std::invalid_argument("Dangling, mixed or misplaced podcast group reference");
            // Every member must carry the same album as the group's first member.
            // Members with album text variants are handled one level up: the
            // database-level rebuild sets `flatten_album_variants` and this header
            // is then dropped so each album gets its own group — the shape a
            // reference full rewrite produces.
            if (current->album && *current->album != track->album) {
                if (!options.flatten_album_variants)
                    throw std::invalid_argument("Existing podcast group contains different album identities");
                current->album.reset();
                current->dropped = true;
            } else {
                current->album = track->album;
            }
        } else {
            if (record_unsigned(entry.header, "group_id_ref")) throw std::invalid_argument("Flat source has dangling podcast parent");
        }
        unsigned positions = 0;
        for (const auto& object : entry.metadata) if (read_le<std::uint32_t>(object, 12) == 100) {
            if (++positions > 1) throw std::invalid_argument("Ambiguous podcast episode position");
            (void)read_le<std::uint32_t>(object, read_le<std::uint32_t>(object, 4));
        }
        previous.push_back(track_id);
    }
    for (const auto& group : old_groups) if (!group.dropped && group.album && !groups_by_album.emplace(*group.album, group.record).second)
        throw std::invalid_argument("Multiple podcast groups have the same album identity");
    std::vector<PodcastTrack> selected_tracks; selected_tracks.reserve(selection.size()); std::unordered_set<std::uint32_t> selected;
    for (const auto value : selection) {
        cancelled(options.stop);
        if (!value || value > std::numeric_limits<std::uint32_t>::max() || !by_id.contains(static_cast<std::uint32_t>(value)) ||
            !selected.insert(static_cast<std::uint32_t>(value)).second) throw std::invalid_argument("Missing or duplicate selected podcast track");
        selected_tracks.push_back(*by_id.at(static_cast<std::uint32_t>(value)));
    }
    const auto desired = plan(selected_tracks, options.stop);
    RecordDocument result; result.header = source.header; result.metadata = source.metadata;
    result.trailing_bytes = source.trailing_bytes; result.playlist_string_count_bias = source.playlist_string_count_bias;
    EntryBudget budget; budget.nodes = 1 + source.metadata.size();
    budget.add_bytes(source.header.size()); budget.add_bytes(source.trailing_bytes.size());
    for (const auto& object : source.metadata) budget.add_bytes(object.size());
    PodcastPlaylistMaterialization output; std::unordered_set<std::uint32_t> retained_groups; std::vector<std::uint32_t> ordered;
    for (const auto& group : desired) {
        cancelled(options.stop); const auto old = groups_by_album.find(group.album);
        std::uint32_t parent;
        if (old == groups_by_album.end()) {
            parent = ids.allocate(); output.added_group_ids.push_back(parent); output.allocated_entry_ids.push_back(parent); budget.append(result.entries, new_group(group.album, parent));
        } else {
            parent = static_cast<std::uint32_t>(record_unsigned(old->second->header, "group_id")); retained_groups.insert(parent); budget.append(result.entries, *old->second);
        }
        for (const auto track : group.tracks) {
            cancelled(options.stop); const auto found = old_tracks.find(track->track_id);
            if (found == old_tracks.end()) {
                PlaylistEntryValues entry; entry.track_id = track->track_id; entry.track_persistent_id = track->persistent_id;
                entry.group_id = ids.allocate(); entry.group_id_ref = parent; entry.position = entry.group_id;
                output.allocated_entry_ids.push_back(entry.group_id);
                budget.append(result.entries, read_record(write_playlist_entry(entry))); output.playlist.added_track_ids.push_back(track->track_id);
            } else {
                auto entry = *found->second;
                auto own = static_cast<std::uint32_t>(record_unsigned(entry.header, "group_id"));
                if (!own) { own = ids.allocate(); output.allocated_entry_ids.push_back(own); set_record_unsigned(entry, "group_id", own); }
                set_record_unsigned(entry, "group_id_ref", parent); playlist_position(entry, own); budget.append(result.entries, std::move(entry));
            }
            ordered.push_back(track->track_id);
        }
    }
    for (const auto id : previous) if (!selected.contains(id)) output.playlist.removed_track_ids.push_back(id);
    for (const auto& group : old_groups) {
        const auto id = static_cast<std::uint32_t>(record_unsigned(group.record->header, "group_id"));
        if (!retained_groups.contains(id)) output.removed_group_ids.push_back(id);
    }
    output.next_entry_id = ids.next(); output.playlist.selection_changed = previous != ordered;
    cancelled(options.stop); output.playlist.bytes = write_record(result); output.playlist.content_changed = output.playlist.bytes != write_record(source);
    cancelled(options.stop); return output;
}
std::vector<PodcastTrack> podcast_tracks_from_database(const DatabaseContent& db, std::stop_token stop) {
    cancelled(stop);
    if (db.tracks.size() > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many podcast source tracks");
    std::vector<PodcastTrack> result; std::size_t text_bytes = 0;
    for (const auto& row : db.tracks) {
        cancelled(stop); PodcastTrack track{static_cast<std::uint32_t>(number(db, row.chunk, "track_id")), {}, number(db, row.chunk, "db_track_id")};
        bool album = false;
        for (const auto& object : row.metadata) if (object.type && *object.type == 3) {
            if (album || !object.text) { track.album_available = false; album = true; continue; }
            album = true;
            if (object.text->size() > 65536 || object.text->size() > max_text - text_bytes) throw DatabaseError(DatabaseErrorCode::too_large, object.chunk.offset, "Podcast text budget exceeded");
            text_bytes += object.text->size(); track.album = *object.text;
        }
        result.push_back(std::move(track));
    }
    (void)identities(result, stop); return result;
}
namespace detail {
PodcastEntryContext podcast_entry_context(const DatabaseContent& db, std::stop_token stop) {
    PodcastEntryContext result{1, {}}; std::uint32_t maximum = 0;
    const auto reserve = [&](std::uint32_t id) {
        if (!id) return;
        if (result.reserved.size() >= 1000000) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Podcast identity pool limit exceeded");
        result.reserved.push_back(id); maximum = std::max(maximum, id);
    };
    for (const auto& row : db.tracks) { cancelled(stop); reserve(static_cast<std::uint32_t>(number(db, row.chunk, "track_id"))); }
    for (const auto& row : db.playlists) for (const auto& entry : row.entries) {
        cancelled(stop); reserve(static_cast<std::uint32_t>(number(db, entry.record.chunk, "group_id")));
    }
    std::sort(result.reserved.begin(), result.reserved.end()); result.reserved.erase(std::unique(result.reserved.begin(), result.reserved.end()), result.reserved.end());
    result.next = maximum == std::numeric_limits<std::uint32_t>::max() ? 1 : maximum + 1;
    return result;
}
void advance_podcast_entry_context(PodcastEntryContext& context, const PodcastPlaylistMaterialization& result) {
    if (result.allocated_entry_ids.size() > 1000000 - context.reserved.size())
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Podcast identity pool limit exceeded");
    context.reserved.insert(context.reserved.end(), result.allocated_entry_ids.begin(), result.allocated_entry_ids.end());
    context.next = result.next_entry_id.value_or(1);
}
}
PodcastPlaylistDatabaseDraft rebuild_podcast_playlist(const DatabaseContent& db, std::uint64_t id,
    std::span<const std::uint64_t> selection, std::stop_token stop) {
    cancelled(stop);
    if (!id) throw std::invalid_argument("Missing podcast playlist identity");
    const PlaylistRecord* primary = nullptr; std::vector<const PlaylistRecord*> copies; std::unordered_set<std::uint32_t> datasets;
    for (const auto& row : db.playlists) {
        cancelled(stop); if (number(db, row.record.chunk, "playlist_id") != id) continue;
        if (!datasets.insert(row.dataset_type).second) throw std::invalid_argument("Duplicate podcast playlist identity in dataset");
        if (row.dataset_type == 2) primary = &row;
        copies.push_back(&row);
    }
    if (!primary) throw std::invalid_argument("Missing primary podcast playlist");
    const auto docs = [&](const PlaylistRecord& row) {
        std::array<Bytes, 2> result{};
        for (const auto& object : row.record.metadata) if (object.type && (*object.type == 50 || *object.type == 51)) {
            auto& slot = result[*object.type - 50];
            if (!slot.empty()) throw std::invalid_argument("Duplicate smart podcast document");
            slot = db.bytes({object.chunk.offset, object.chunk.total_length});
        }
        if (result[0].empty() != result[1].empty()) throw std::invalid_argument("Incomplete smart podcast documents");
        return result;
    };
    const auto primary_docs = docs(*primary);
    const auto tracks = podcast_tracks_from_database(db, stop); std::vector<SmartTrack> identities; identities.reserve(tracks.size());
    for (const auto& track : tracks) { SmartTrack identity; identity.track_id = track.track_id; identity.persistent_id = track.persistent_id; identities.push_back(std::move(identity)); }
    auto context = detail::podcast_entry_context(db, stop);
    PodcastPlaylistDatabaseDraft result; std::vector<RecordReplacement> edits;
    for (const auto copy : copies) {
        cancelled(stop); const auto& chunk = copy->record.chunk;
        const auto source = read_record(db.bytes({chunk.offset, chunk.total_length})); validate_playlist(source);
        const auto other = docs(*copy);
        for (std::size_t i = 0; i < 2; ++i) if (!std::equal(other[i].begin(), other[i].end(), primary_docs[i].begin(), primary_docs[i].end()))
            throw std::invalid_argument("Conflicting smart podcast documents across datasets");
        PlaylistMaterialization updated;
        if (copy->dataset_type == 3) {
            PodcastGroupingOptions options{context.next}; options.reserved_entry_ids = context.reserved; options.stop = stop;
            // A device may keep album text variants in one group; the database-level
            // rebuild accepts that and rebuilds the group per album text.
            options.flatten_album_variants = true;
            auto grouped = materialize_podcast_playlist(source, tracks, selection, options);
            detail::advance_podcast_entry_context(context, grouped);
            result.added_group_ids = std::move(grouped.added_group_ids); result.removed_group_ids = std::move(grouped.removed_group_ids);
            updated = std::move(grouped.playlist);
        } else if (copy->dataset_type == 2 || copy->dataset_type == 5) updated = materialize_flat_playlist(source, identities, selection, stop);
        else throw std::invalid_argument("Unsupported podcast playlist dataset");
        if (copy == primary) {
            result.added_track_ids = std::move(updated.added_track_ids); result.removed_track_ids = std::move(updated.removed_track_ids); result.selection_changed = updated.selection_changed;
        }
        if (updated.content_changed) { edits.push_back({chunk.offset, std::move(updated.bytes)}); ++result.changed_records; }
    }
    cancelled(stop); result.database = rewrite_database_records(db.bytes(), edits); cancelled(stop); return result;
}
} // namespace deintunes::ipod
