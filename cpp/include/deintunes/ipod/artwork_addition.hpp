// SPDX-License-Identifier: MIT
// Cover-art shard planning and writing. Format reference: retained iOpenPod
// artworkdb_writer. Everything here is an in-memory draft: no file is opened,
// created, replaced or deleted. The caller decides which files to keep.
#pragma once
#include "database.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::ipod {

// Cap for one .ithmb shard file in the retained writer (32 * 1000 * 1000).
inline constexpr std::uint64_t artwork_ithmb_max_file_bytes = 32'000'000;

// "F{format_id}_{index}.ithmb"; the index defaults to 1 like the reference.
std::string artwork_ithmb_filename(std::uint32_t format_id, std::uint32_t index = 1);
// Trims, normalizes separators and keeps the basename only. Empty input falls
// back to the default name; a format ID is never guessed from the filename.
std::string normalize_artwork_ithmb_filename(std::uint32_t format_id, std::string_view filename,
                                             std::uint32_t default_index = 1);
// Returns N from "F{format_id}_N.ithmb". Nullopt for any other name or N < 1.
std::optional<std::uint32_t> artwork_ithmb_file_index(std::string_view filename,
                                                      std::uint32_t format_id);

// One thumbnail already stored in an ArtworkDB. Size is the frame's byte count
// inside its shard; filename is the normalized basename, not a device path.
struct ArtworkExistingThumbnail {
    std::uint32_t format_id = 0;
    std::string filename;
    std::uint32_t size = 0;
};
// Preserved artwork grouped by the caller's asset identity. A repeated key is
// ignored after its first occurrence, matching the reference's seen-asset set.
struct ArtworkPreservedAsset {
    std::string key;
    std::vector<ArtworkExistingThumbnail> thumbnails;
};
// One already encoded frame that has to be written into a shard file.
struct ArtworkShardPayload {
    std::uint32_t format_id = 0;
    std::vector<std::uint8_t> bytes;
};

// Per format: the shard the reference would rewrite and the index it sits
// below. This value is advisory; the writer always opens the canonical
// F{format_id}_{n}.ithmb name like the retained implementation does.
struct ArtworkShardPlan {
    std::map<std::uint32_t, std::string> rewrite_filename;
    std::map<std::uint32_t, std::uint32_t> writable_start_index;
};
// Lowest numbered shard that holds the preserved bytes plus every addition for
// that format. `existing` is every thumbnail already on the device and only
// widens the known shard indices; `preserved` decides which bytes still count
// against a shard. Bulk additions that cannot fit in one shard fall back to
// "one payload fits" and rotate later. Throws when a single payload exceeds a
// shard budget.
ArtworkShardPlan plan_artwork_shards(std::span<const ArtworkExistingThumbnail> existing,
                                     std::span<const ArtworkPreservedAsset> preserved,
                                     std::span<const ArtworkShardPayload> additions,
                                     std::uint64_t max_file_bytes = artwork_ithmb_max_file_bytes);

struct ArtworkShardFrame {
    std::string filename;
    std::uint32_t offset = 0;
    std::uint32_t size = 0;
};
// Newly produced shard files only. Shards the caller keeps untouched never
// appear here, so their preserved passthrough offsets stay valid.
struct ArtworkShardOutput {
    std::map<std::string, std::vector<std::uint8_t>> files;
    std::vector<ArtworkShardFrame> frames; // parallel to the additions input
};
// Appends payloads in caller order. A shard rotates once it already holds
// bytes and the next payload would pass max_file_bytes; an empty shard accepts
// an oversized payload exactly like the reference. Filenames listed as
// protected are skipped while opening. Cancellation yields no partial output.
ArtworkShardOutput write_artwork_shards(
    const ArtworkShardPlan& plan, std::span<const ArtworkShardPayload> additions,
    const std::map<std::uint32_t, std::set<std::string>>& protected_filenames,
    std::uint64_t max_file_bytes = artwork_ithmb_max_file_bytes, std::stop_token stop = {});

} // namespace deintunes::ipod
