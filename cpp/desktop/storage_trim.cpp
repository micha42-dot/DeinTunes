// SPDX-License-Identifier: MIT
#include "storage_trim.hpp"
#include "deintunes/ipod/database_rewrite.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <algorithm>
#include <string>
#include <variant>

namespace deintunes::desktop::qt {
namespace {

// The MHOD type is the little-endian word at offset 12 (record_codec layout).
std::uint32_t object_type(const std::vector<std::uint8_t>& object) {
    if (object.size() < 16) return 0;
    return static_cast<std::uint32_t>(object[12]) |
           (static_cast<std::uint32_t>(object[13]) << 8) |
           (static_cast<std::uint32_t>(object[14]) << 16) |
           (static_cast<std::uint32_t>(object[15]) << 24);
}

std::size_t payload_bytes(std::uint32_t mhod_type, const QString& text) {
    // The writer is the authority: empty text produces no MHOD at all.
    return ipod::write_mhod_text(mhod_type, text.toStdString()).size();
}

bool flag_is_set(const ipod::DatabaseContent& database, const ipod::RecordIndex& record,
                 std::string_view name) {
    const auto value = database.field(record, name);
    if (!value || !std::holds_alternative<std::uint64_t>(*value)) return false;
    return std::get<std::uint64_t>(*value) != 0;
}

} // namespace

QString truncate_utf16_to_bytes(const QString& text, std::size_t max_bytes) {
    // database_storage.py:284-299 in UTF-16LE units: the reference cuts the
    // encoded bytes and backs off until the prefix decodes, which is the same as
    // dropping a high surrogate that lost its partner.
    if (max_bytes == 0) return {};
    const auto limit = static_cast<int>(max_bytes / 2);
    if (text.size() <= limit) return text;
    auto units = limit;
    if (units > 0 && text.at(units - 1).isHighSurrogate()) --units;
    return text.left(units);
}

StorageTrimPlan plan_storage_trim(const ipod::DatabaseContent& database,
                                 std::uint32_t mhod_type, std::size_t max_bytes) {
    // database_storage.py:247-281 with the catalogue as the source of truth.
    StorageTrimPlan plan;
    plan.mhod_type = mhod_type;
    plan.max_bytes = max_bytes;
    if (!is_truncatable_mhod_type(mhod_type)) return plan;

    for (const auto& track : database.tracks) {
        // One value per track, like the reference's TrackInfo attribute.
        const ipod::MetadataObject* object = nullptr;
        for (const auto& candidate : track.metadata)
            if (candidate.type && *candidate.type == mhod_type) {
                object = &candidate;
                break;
            }
        const QString before =
            object && object->text ? QString::fromStdString(*object->text) : QString{};
        const QString after = truncate_utf16_to_bytes(before, max_bytes);
        if (object) plan.bytes_before += object->chunk.total_length;
        plan.bytes_after += payload_bytes(mhod_type, after);

        // Lyrics keep a header flag in step with the text.
        bool clears_flag = false;
        if (mhod_type == 10)
            clears_flag = after.isEmpty() && flag_is_set(database, track.chunk, "lyrics_flag");

        if (after == before && !clears_flag) continue;
        StorageTrimChange change;
        change.record = track.chunk;
        change.before = before;
        change.after = after;
        change.clears_lyrics_flag = clears_flag;
        plan.changes.push_back(std::move(change));
    }
    return plan;
}

StorageTrimDraft apply_storage_trim(const ipod::DatabaseContent& database,
                                    const StorageTrimPlan& plan) {
    StorageTrimDraft result;
    std::vector<ipod::RecordReplacement> replacements;
    replacements.reserve(plan.changes.size());
    for (const auto& change : plan.changes) {
        const auto& chunk = change.record;
        if (chunk.magic != "mhit" || chunk.total_length == 0) continue;
        // Edit the record the plan named, not a guessed one.
        ipod::RecordDocument document =
            ipod::read_record(database.bytes({chunk.offset, chunk.total_length}));
        const auto bytes = ipod::write_mhod_text(plan.mhod_type, change.after.toStdString());
        bool replaced = false;
        for (auto& object : document.metadata) {
            if (object_type(object) != plan.mhod_type) continue;
            object = bytes;
            replaced = true;
            break;
        }
        if (!replaced && !bytes.empty()) document.metadata.push_back(bytes);
        // A field shortened to nothing leaves no MHOD behind.
        document.metadata.erase(
            std::remove_if(document.metadata.begin(), document.metadata.end(),
                           [](const std::vector<std::uint8_t>& object) { return object.empty(); }),
            document.metadata.end());
        if (change.clears_lyrics_flag)
            ipod::set_record_unsigned(document, "lyrics_flag", 0);
        replacements.push_back({chunk.offset, ipod::write_record(document)});
    }
    result.rewritten_records = replacements.size();
    auto rewrite = ipod::rewrite_database_records(database.bytes(), replacements);
    result.bytes = std::move(rewrite.bytes);
    result.content_changed = rewrite.content_changed;
    return result;
}

} // namespace deintunes::desktop::qt
