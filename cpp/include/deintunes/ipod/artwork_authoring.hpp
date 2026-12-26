// SPDX-License-Identifier: MIT
// Cover-art authoring draft. Takes already decoded, exactly sized RGB frames
// and returns the shard files plus a new ArtworkDB. No file is written: the
// caller hands the result to commit_transfer.
#pragma once
#include "artwork_addition.hpp"
#include "artwork_database.hpp"
#include "device_write.hpp"
#include <filesystem>
#include <stop_token>

namespace deintunes::ipod {

// One target format. `rgb` must be tightly packed RGB888 at exactly the visible
// size of the format; resizing belongs to the image loader, not the core.
struct CoverArtTarget {
    std::uint32_t format_id = 0;
    std::vector<std::uint8_t> rgb;
};

struct CoverArtDraft {
    // Shard files first, then "ArtworkDB" — already in commit order.
    std::vector<ArtworkFile> files;
    std::vector<ArtworkShardFrame> frames; // parallel to the targets
    std::uint32_t image_id = 0;            // first new MHII id (single-cover API)
    std::vector<std::uint32_t> format_ids;
    std::vector<std::uint8_t> expected_source; // original ArtworkDB, empty if absent
};

// Reserve image IDs before the iTunesDB draft assigns persistent track IDs.
// Only encoded frames are retained between calls. Each linked track gets its
// own MHII, including tracks that share the same thumbnail payloads.
class CoverArtBatch {
public:
    explicit CoverArtBatch(const DeviceInfo& device, std::uintmax_t max_bytes = 64ULL * 1024 * 1024,
                           std::stop_token stop = {});
    std::uint32_t next_image_id() const;
    std::uint32_t add(std::span<const CoverArtTarget> targets, std::uint32_t source_size = 0);
    std::uint32_t repeat(std::size_t previous_index);
    // Track IDs are in the same order as add/repeat calls.
    CoverArtDraft finish(std::span<const std::uint64_t> track_ids) &&;

private:
    struct Image {
        std::uint32_t id, source_size;
        std::size_t first, count;
    };
    std::stop_token stop_;
    std::uintmax_t max_bytes_;
    std::vector<std::uint8_t> source_;
    ArtworkDatabase original_;
    std::uint32_t next_ = 1;
    std::set<std::uint32_t> used_, formats_;
    std::map<std::uint32_t, std::set<std::string>> protected_;
    std::vector<ArtworkExistingThumbnail> existing_;
    std::vector<ArtworkShardPayload> additions_;
    std::vector<Image> images_;
};

// Next free ArtworkDB image ID for this device: one past the stored counter,
// skipping IDs that are still referenced. Returns 1 when the database is
// missing. A damaged database raises instead of silently handing out ID 1.
std::uint32_t next_artwork_image_id(const DeviceInfo& device,
                                    std::uintmax_t max_bytes = 64ULL * 1024 * 1024,
                                    std::stop_token stop = {});

// Encodes every target, appends it to fresh shard files (existing shards stay
// intact so their offsets keep working) and rebuilds the ArtworkDB while
// preserving existing images, file-format entries and unknown root header
// bytes. Unknown formats, wrong frame sizes and devices without artwork support
// are rejected instead of guessed.
CoverArtDraft prepare_cover_art(const DeviceInfo& device, std::uint64_t track_persistent_id,
                                std::span<const CoverArtTarget> targets,
                                std::uintmax_t max_bytes = 64ULL * 1024 * 1024,
                                std::stop_token stop = {});

} // namespace deintunes::ipod
