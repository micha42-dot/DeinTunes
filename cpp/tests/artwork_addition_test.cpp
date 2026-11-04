// SPDX-License-Identifier: MIT
#include "deintunes/ipod/artwork_addition.hpp"
#include <iostream>
#include <stdexcept>

using namespace deintunes::ipod;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, DatabaseErrorCode expected, const char* message) {
    try { operation(); }
    catch (const DatabaseError& error) {
        if (error.code() == expected) return;
        throw std::runtime_error(message);
    }
    throw std::runtime_error(message);
}
std::vector<std::uint8_t> bytes(std::initializer_list<std::uint8_t> values) { return {values}; }
ArtworkShardPayload payload(std::uint32_t format_id, std::size_t size) {
    return {format_id, std::vector<std::uint8_t>(size, static_cast<std::uint8_t>(format_id & 0xff))};
}
ArtworkPreservedAsset asset(std::string key, std::uint32_t format_id, std::string filename, std::uint32_t size) {
    return {std::move(key), {{format_id, std::move(filename), size}}};
}
std::vector<ArtworkExistingThumbnail> existing_of(const std::vector<ArtworkPreservedAsset>& items) {
    std::vector<ArtworkExistingThumbnail> result;
    for (const auto& item : items)
        for (const auto& thumbnail : item.thumbnails) result.push_back(thumbnail);
    return result;
}

void filename_checks() {
    require(artwork_ithmb_filename(1061) == "F1061_1.ithmb", "Default shard name changed");
    require(artwork_ithmb_filename(1061, 7) == "F1061_7.ithmb", "Indexed shard name changed");
    require(normalize_artwork_ithmb_filename(1061, ":iPod_Control:Artwork:F1061_2.ithmb") == "F1061_2.ithmb",
            "Colon path not reduced to its basename");
    require(normalize_artwork_ithmb_filename(1061, "  F1061_2.ithmb  ") == "F1061_2.ithmb",
            "Surrounding whitespace not trimmed");
    require(normalize_artwork_ithmb_filename(1061, "iPod_Control\\Artwork\\F1061_2.ithmb") == "F1061_2.ithmb",
            "Backslash path not normalized");
    require(normalize_artwork_ithmb_filename(1061, "") == "F1061_1.ithmb", "Empty name did not fall back");
    require(normalize_artwork_ithmb_filename(1061, "   ") == "F1061_1.ithmb", "Blank name did not fall back");
    require(artwork_ithmb_file_index("F1061_2.ithmb", 1061) == 2u, "Shard index not parsed");
    require(artwork_ithmb_file_index("F1061_12.ithmb", 1061) == 12u, "Multi-digit index not parsed");
    require(!artwork_ithmb_file_index("F1061_0.ithmb", 1061), "Zero index must be rejected");
    require(!artwork_ithmb_file_index("F1062_2.ithmb", 1061), "Foreign format index must be rejected");
    require(!artwork_ithmb_file_index("F1061_2.ithmb", 1062), "Foreign format name must be rejected");
    require(!artwork_ithmb_file_index("F1061_2.ITHMB", 1061), "Case-folded suffix must be rejected");
    require(!artwork_ithmb_file_index("F1061_.ithmb", 1061), "Empty index must be rejected");
    require(!artwork_ithmb_file_index("F1061_x.ithmb", 1061), "Non-numeric index must be rejected");
    require(!artwork_ithmb_file_index("F1061_1.ithmb.bak", 1061), "Foreign suffix must be rejected");
}

void plan_checks() {
    // No preserved references: the first shard is chosen and started at zero.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 100)};
        const auto plan = plan_artwork_shards({}, {}, additions);
        require(plan.rewrite_filename.at(1061) == "F1061_1.ithmb", "Empty history did not pick shard 1");
        require(plan.writable_start_index.at(1061) == 0u, "Empty history did not start at zero");
    }
    // Preserved bytes that already fill shard 1 push the addition to shard 2.
    {
        const std::vector<ArtworkPreservedAsset> preserved{asset("a", 1061, "F1061_1.ithmb", 900)};
        const std::vector<ArtworkShardPayload> additions{payload(1061, 200)};
        const auto plan = plan_artwork_shards(existing_of(preserved), preserved, additions, 1000);
        require(plan.rewrite_filename.at(1061) == "F1061_2.ithmb", "Full shard was reused");
        require(plan.writable_start_index.at(1061) == 1u, "Full shard start index not advanced");
    }
    // A repeated asset key counts once, like the reference's seen-asset set.
    {
        const std::vector<ArtworkPreservedAsset> preserved{
            asset("same", 1061, "F1061_1.ithmb", 600), asset("same", 1061, "F1061_1.ithmb", 600)};
        const std::vector<ArtworkShardPayload> additions{payload(1061, 400)};
        const auto plan = plan_artwork_shards(existing_of(preserved), preserved, additions, 1000);
        require(plan.rewrite_filename.at(1061) == "F1061_1.ithmb", "Duplicate asset filled shard 1 twice");
        require(plan.writable_start_index.at(1061) == 0u, "Duplicate asset advanced the start index");
    }
    // Distinct assets in the same shard add up and force the next shard.
    {
        const std::vector<ArtworkPreservedAsset> preserved{
            asset("a", 1061, "F1061_1.ithmb", 600), asset("b", 1061, "F1061_1.ithmb", 300)};
        const std::vector<ArtworkShardPayload> additions{payload(1061, 200)};
        const auto plan = plan_artwork_shards(existing_of(preserved), preserved, additions, 1000);
        require(plan.rewrite_filename.at(1061) == "F1061_2.ithmb", "Distinct assets did not add up");
    }
    // Bulk additions fall back to "one payload fits" and rotate later.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 700), payload(1061, 700)};
        const auto plan = plan_artwork_shards({}, {}, additions, 1000);
        require(plan.rewrite_filename.at(1061) == "F1061_1.ithmb", "Bulk fallback did not pick shard 1");
        require(plan.writable_start_index.at(1061) == 0u, "Bulk fallback start index changed");
    }
    // A single payload larger than one shard is rejected instead of truncated.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 1001)};
        rejects([&] { plan_artwork_shards({}, {}, additions, 1000); }, DatabaseErrorCode::too_large,
                "Oversized single payload was accepted");
    }
    // Formats are planned independently. The lowest index that has room wins
    // even when preserved bytes already sit in a higher numbered shard.
    {
        const std::vector<ArtworkPreservedAsset> preserved{
            asset("a", 1061, "F1061_3.ithmb", 950), asset("b", 1055, "F1055_1.ithmb", 10)};
        const std::vector<ArtworkShardPayload> additions{payload(1061, 100), payload(1055, 20)};
        const auto plan = plan_artwork_shards(existing_of(preserved), preserved, additions, 1000);
        require(plan.rewrite_filename.at(1061) == "F1061_1.ithmb", "Empty shard 1 was not preferred");
        require(plan.writable_start_index.at(1061) == 0u, "Empty shard 1 start index changed");
        require(plan.rewrite_filename.at(1055) == "F1055_1.ithmb", "Room in shard 1 not reused");
        require(plan.writable_start_index.at(1055) == 0u, "Shard 1 start index changed");
    }
}

void write_checks() {
    // A single payload opens shard 1 at offset zero and keeps its bytes intact.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 8)};
        const auto plan = plan_artwork_shards({}, {}, additions);
        const auto output = write_artwork_shards(plan, additions, {});
        require(output.files.size() == 1, "Single payload created more than one shard");
        const auto& shard = output.files.at("F1061_1.ithmb");
        require(shard.size() == 8, "Shard byte length changed");
        require(output.frames.size() == 1, "Frame list length changed");
        require(output.frames[0].filename == "F1061_1.ithmb", "Frame filename changed");
        require(output.frames[0].offset == 0u, "First frame did not start at zero");
        require(output.frames[0].size == 8u, "Frame size changed");
    }
    // Two payloads of one format are concatenated and keep increasing offsets.
    {
        std::vector<ArtworkShardPayload> additions{payload(1061, 5), payload(1061, 7)};
        additions[1].bytes.assign(7, 0xAB);
        const auto plan = plan_artwork_shards({}, {}, additions);
        const auto output = write_artwork_shards(plan, additions, {});
        require(output.files.size() == 1, "Concatenation created an extra shard");
        const auto& shard = output.files.at("F1061_1.ithmb");
        require(shard.size() == 12, "Concatenated length changed");
        require(output.frames[0].offset == 0u, "First offset changed");
        require(output.frames[1].offset == 5u, "Second offset changed");
        require(shard[5] == 0xAB && shard[11] == 0xAB, "Second payload bytes moved");
    }
    // A shard takes every payload that still fits and rotates on the first
    // payload that would cross the budget.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 6), payload(1061, 3), payload(1061, 3)};
        const auto plan = plan_artwork_shards({}, {}, additions, 10);
        const auto output = write_artwork_shards(plan, additions, {}, 10);
        require(output.files.size() == 2, "Rotation did not create a second shard");
        require(output.files.at("F1061_1.ithmb").size() == 9, "First shard length changed");
        require(output.files.at("F1061_2.ithmb").size() == 3, "Rotated shard length changed");
        require(output.frames[1].filename == "F1061_1.ithmb" && output.frames[1].offset == 6u,
                "Fitting payload did not stay in shard 1");
        require(output.frames[2].filename == "F1061_2.ithmb" && output.frames[2].offset == 0u,
                "Rotation offset changed");
    }
    // A payload larger than the write budget is accepted while the shard is
    // still empty, matching the reference's offset > 0 guard.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 20)};
        const auto plan = plan_artwork_shards({}, {}, additions); // default 32 MB budget
        const auto output = write_artwork_shards(plan, additions, {}, 10);
        require(output.files.at("F1061_1.ithmb").size() == 20, "Empty shard rejected a large payload");
    }
    // Protected filenames are skipped while opening.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 4)};
        const auto plan = plan_artwork_shards({}, {}, additions);
        const std::map<std::uint32_t, std::set<std::string>> protected_names{
            {1061, {"F1061_1.ithmb", "F1061_2.ithmb"}}};
        const auto output = write_artwork_shards(plan, additions, protected_names);
        require(output.files.count("F1061_1.ithmb") == 0 && output.files.count("F1061_2.ithmb") == 0,
                "Protected shard name was reused");
        require(output.frames[0].filename == "F1061_3.ithmb", "Protected shard skipping changed the name");
    }
    // The plan's start index is honored: index 2 opens shard 3.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 4)};
        ArtworkShardPlan plan;
        plan.rewrite_filename[1061] = "F1061_2.ithmb";
        plan.writable_start_index[1061] = 2;
        const auto output = write_artwork_shards(plan, additions, {});
        require(output.frames[0].filename == "F1061_3.ithmb", "Planned start index not honored");
        require(output.frames[0].offset == 0u, "Planned start offset changed");
    }
    // Different formats never share a shard file.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 3), payload(1055, 4)};
        const auto plan = plan_artwork_shards({}, {}, additions);
        const auto output = write_artwork_shards(plan, additions, {});
        require(output.files.size() == 2, "Formats were merged into one shard");
        require(output.files.at("F1061_1.ithmb").size() == 3, "Format 1061 shard length changed");
        require(output.files.at("F1055_1.ithmb").size() == 4, "Format 1055 shard length changed");
        require(output.frames[0].filename == "F1061_1.ithmb", "Frame order changed");
        require(output.frames[1].filename == "F1055_1.ithmb", "Frame order changed");
    }
    // Cancellation must not produce a partial draft.
    {
        const std::vector<ArtworkShardPayload> additions{payload(1061, 4), payload(1061, 4)};
        const auto plan = plan_artwork_shards({}, {}, additions);
        std::stop_source source;
        source.request_stop();
        rejects([&] {
                    write_artwork_shards(plan, additions, {}, artwork_ithmb_max_file_bytes, source.get_token());
                },
                DatabaseErrorCode::cancelled, "Cancelled shard write was accepted");
    }
}

void checks() {
    filename_checks();
    plan_checks();
    write_checks();
}

// Reference parity harness: reads one whitespace-separated case per record and
// prints one JSON object per line. Format:
//   max n_existing (format filename size)* n_assets (key k (format filename size)*)*
//   n_additions (format size)*
int probe() {
    std::uint64_t max_bytes = 0;
    while (std::cin >> max_bytes) {
        std::size_t count = 0;
        std::cin >> count;
        std::vector<ArtworkExistingThumbnail> existing;
        for (std::size_t i = 0; i < count; ++i) {
            ArtworkExistingThumbnail thumbnail;
            std::cin >> thumbnail.format_id >> thumbnail.filename >> thumbnail.size;
            existing.push_back(std::move(thumbnail));
        }
        std::cin >> count;
        std::vector<ArtworkPreservedAsset> preserved;
        for (std::size_t i = 0; i < count; ++i) {
            ArtworkPreservedAsset entry;
            std::size_t thumbnails = 0;
            std::cin >> entry.key >> thumbnails;
            for (std::size_t j = 0; j < thumbnails; ++j) {
                ArtworkExistingThumbnail thumbnail;
                std::cin >> thumbnail.format_id >> thumbnail.filename >> thumbnail.size;
                entry.thumbnails.push_back(std::move(thumbnail));
            }
            preserved.push_back(std::move(entry));
        }
        std::cin >> count;
        std::vector<ArtworkShardPayload> additions;
        for (std::size_t i = 0; i < count; ++i) {
            std::uint32_t format_id = 0;
            std::size_t size = 0;
            std::cin >> format_id >> size;
            additions.push_back(payload(format_id, size));
        }
        if (!std::cin) break;
        try {
            const auto plan = plan_artwork_shards(existing, preserved, additions, max_bytes);
            std::cout << "{\"ok\":true,\"rewrite\":{";
            bool first = true;
            for (const auto& [format_id, name] : plan.rewrite_filename) {
                std::cout << (first ? "" : ",") << '"' << format_id << "\":\"" << name << '"';
                first = false;
            }
            std::cout << "},\"start\":{";
            first = true;
            for (const auto& [format_id, index] : plan.writable_start_index) {
                std::cout << (first ? "" : ",") << '"' << format_id << "\":" << index;
                first = false;
            }
            std::cout << "}}\n";
        } catch (const DatabaseError& error) {
            const auto kind = error.code() == DatabaseErrorCode::too_large ? "too_large" : "other";
            std::cout << "{\"ok\":false,\"error\":\"" << kind << "\"}\n";
        }
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--probe") return probe();
    try {
        checks();
        std::cout << "Validated artwork shard filenames, shard planning and shard writing\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
