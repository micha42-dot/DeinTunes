// SPDX-License-Identifier: MIT
// Cover-art shard planning and writing. The retained writer opens a fresh
// shard file per format and never appends into an existing shard, so preserved
// passthrough references keep their original filename and offset.
#include "deintunes/ipod/artwork_addition.hpp"
#include <algorithm>
#include <limits>
#include <utility>

namespace deintunes::ipod {
namespace {
void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Artwork shard write cancelled");
}
std::string_view trim(std::string_view value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    return value;
}
std::string basename_of(std::string_view name) {
    if (const auto colon = name.rfind(':'); colon != std::string_view::npos) name = name.substr(colon + 1);
    if (const auto slash = name.rfind('/'); slash != std::string_view::npos) name = name.substr(slash + 1);
    return std::string(name);
}
} // namespace

std::string artwork_ithmb_filename(std::uint32_t format_id, std::uint32_t index) {
    return "F" + std::to_string(format_id) + "_" + std::to_string(index) + ".ithmb";
}

std::string normalize_artwork_ithmb_filename(std::uint32_t format_id, std::string_view filename,
                                             std::uint32_t default_index) {
    std::string name(filename);
    std::replace(name.begin(), name.end(), '\\', '/');
    const auto base = basename_of(trim(name));
    return base.empty() ? artwork_ithmb_filename(format_id, default_index) : base;
}

std::optional<std::uint32_t> artwork_ithmb_file_index(std::string_view filename,
                                                      std::uint32_t format_id) {
    const std::string head = "F" + std::to_string(format_id) + "_";
    constexpr std::string_view suffix = ".ithmb";
    if (!filename.starts_with(head) || !filename.ends_with(suffix)) return std::nullopt;
    const auto digits = filename.substr(head.size(), filename.size() - head.size() - suffix.size());
    if (digits.empty() || digits.size() > 9) return std::nullopt;
    std::uint32_t index = 0;
    for (const char ch : digits) {
        if (ch < '0' || ch > '9') return std::nullopt;
        index = index * 10 + static_cast<std::uint32_t>(ch - '0');
    }
    if (index < 1) return std::nullopt;
    return index;
}

ArtworkShardPlan plan_artwork_shards(std::span<const ArtworkExistingThumbnail> existing,
                                     std::span<const ArtworkPreservedAsset> preserved,
                                     std::span<const ArtworkShardPayload> additions,
                                     std::uint64_t max_file_bytes) {
    // indexed[format_id][index] = filename taken from any existing reference.
    std::map<std::uint32_t, std::map<std::uint32_t, std::string>> indexed;
    for (const auto& thumbnail : existing) {
        const auto name = normalize_artwork_ithmb_filename(thumbnail.format_id, thumbnail.filename);
        if (const auto index = artwork_ithmb_file_index(name, thumbnail.format_id))
            indexed[thumbnail.format_id][*index] = name;
    }
    // preserved_bytes[(format_id, filename)] += size, unique assets only.
    std::map<std::pair<std::uint32_t, std::string>, std::uint64_t> preserved_bytes;
    std::set<std::string> seen;
    for (const auto& asset : preserved) {
        if (!asset.key.empty() && !seen.insert(asset.key).second) continue;
        for (const auto& thumbnail : asset.thumbnails) {
            const auto name = normalize_artwork_ithmb_filename(thumbnail.format_id, thumbnail.filename);
            preserved_bytes[{thumbnail.format_id, name}] += thumbnail.size;
        }
    }
    // Additions keep caller order so error messages stay deterministic.
    std::map<std::uint32_t, std::vector<std::uint64_t>> sizes;
    for (const auto& payload : additions) sizes[payload.format_id].push_back(payload.bytes.size());

    ArtworkShardPlan plan;
    for (const auto& [format_id, payload_sizes] : sizes) {
        const auto found = indexed.find(format_id);
        const std::uint32_t max_existing_index =
            found == indexed.end() || found->second.empty() ? 0 : found->second.rbegin()->first;
        std::uint64_t total_new_bytes = 0;
        for (const auto size : payload_sizes) total_new_bytes += size;
        const std::uint64_t largest_new_payload = *std::max_element(payload_sizes.begin(), payload_sizes.end());
        const auto filename_for = [&](std::uint32_t index) {
            if (found != indexed.end()) {
                if (const auto named = found->second.find(index); named != found->second.end()) return named->second;
            }
            return artwork_ithmb_filename(format_id, index);
        };
        const auto preserved_in = [&](const std::string& name) {
            const auto entry = preserved_bytes.find({format_id, name});
            return entry == preserved_bytes.end() ? std::uint64_t{0} : entry->second;
        };

        bool planned = false;
        for (std::uint32_t index = 1; index <= max_existing_index + 1 && !planned; ++index) {
            const auto name = filename_for(index);
            if (preserved_in(name) + total_new_bytes <= max_file_bytes) {
                plan.rewrite_filename[format_id] = name;
                plan.writable_start_index[format_id] = index - 1;
                planned = true;
            }
        }
        if (planned) continue;
        // Bulk additions can span shards: accept the lowest shard that holds a
        // single payload and let the writer rotate once that shard fills up.
        for (std::uint32_t index = 1; index <= max_existing_index + 1 && !planned; ++index) {
            const auto name = filename_for(index);
            if (preserved_in(name) + largest_new_payload <= max_file_bytes) {
                plan.rewrite_filename[format_id] = name;
                plan.writable_start_index[format_id] = index - 1;
                planned = true;
            }
        }
        if (!planned)
            throw DatabaseError(DatabaseErrorCode::too_large, 0,
                                "Artwork format " + std::to_string(format_id) + " has a " +
                                    std::to_string(largest_new_payload) +
                                    "-byte payload, exceeding the " + std::to_string(max_file_bytes) +
                                    "-byte ITHMB file limit");
    }
    return plan;
}

ArtworkShardOutput write_artwork_shards(
    const ArtworkShardPlan& plan, std::span<const ArtworkShardPayload> additions,
    const std::map<std::uint32_t, std::set<std::string>>& protected_filenames,
    std::uint64_t max_file_bytes, std::stop_token stop) {
    struct ShardState {
        std::uint32_t index = 0;
        std::uint64_t offset = 0;
        bool open = false;
        bool seeded = false; // the plan start index is applied exactly once
    };
    std::map<std::uint32_t, ShardState> states;
    ArtworkShardOutput output;
    output.frames.reserve(additions.size());

    const auto is_protected = [&](std::uint32_t format_id, const std::string& name) {
        const auto found = protected_filenames.find(format_id);
        return found != protected_filenames.end() && found->second.contains(name);
    };
    const auto open_next = [&](std::uint32_t format_id) {
        auto& state = states[format_id];
        state.open = false;
        if (!state.seeded) {
            state.seeded = true;
            if (const auto planned = plan.writable_start_index.find(format_id);
                planned != plan.writable_start_index.end())
                state.index = planned->second;
        }
        for (std::uint32_t guard = 0; guard <= 1000000; ++guard) {
            ++state.index;
            const auto name = artwork_ithmb_filename(format_id, state.index);
            if (is_protected(format_id, name)) continue;
            state.offset = 0;
            state.open = true;
            output.files.try_emplace(name);
            return;
        }
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork shard filenames are all protected");
    };

    for (const auto& payload : additions) {
        check(stop);
        const auto format_id = payload.format_id;
        const auto found = states.find(format_id);
        if (found == states.end() || !found->second.open) {
            open_next(format_id);
        } else if (found->second.offset > 0 && found->second.offset + payload.bytes.size() > max_file_bytes) {
            open_next(format_id);
        }
        auto& state = states.at(format_id);
        // MHNI stores offset and size as 32-bit fields; never truncate silently.
        const std::uint64_t end = state.offset + payload.bytes.size();
        if (payload.bytes.size() > std::numeric_limits<std::uint32_t>::max() ||
            end > std::numeric_limits<std::uint32_t>::max())
            throw DatabaseError(DatabaseErrorCode::too_large, 0, "Artwork shard offset exceeds 32 bits");
        const auto name = artwork_ithmb_filename(format_id, state.index);
        auto& shard = output.files.at(name);
        shard.insert(shard.end(), payload.bytes.begin(), payload.bytes.end());
        output.frames.push_back({name, static_cast<std::uint32_t>(state.offset),
                                 static_cast<std::uint32_t>(payload.bytes.size())});
        state.offset += payload.bytes.size();
    }
    return output;
}

} // namespace deintunes::ipod
