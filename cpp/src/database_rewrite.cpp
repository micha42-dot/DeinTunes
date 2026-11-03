// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database_rewrite.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include "binary.hpp"
#include <algorithm>
#include <limits>

namespace deintunes::ipod {
DatabaseRecordRewrite rewrite_database_records(std::span<const std::uint8_t> source,
                                               std::span<const RecordReplacement> replacements,
                                               std::uintmax_t max_bytes) {
    using namespace detail;
    const auto maximum = std::min<std::uintmax_t>(max_bytes, std::numeric_limits<std::uint32_t>::max());
    if (source.size() > maximum)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Source database exceeds rewrite limit");
    const auto index = index_database(source);
    std::size_t record_count = 0;
    for (const auto& dataset : index.datasets) record_count += dataset.records.size();
    if (replacements.size() > record_count) throw std::invalid_argument("Too many record replacements");
    std::vector<const RecordReplacement*> edits;
    edits.reserve(replacements.size());
    for (const auto& edit : replacements) edits.push_back(&edit);
    std::sort(edits.begin(), edits.end(), [](auto left, auto right) { return left->source_offset < right->source_offset; });
    for (std::size_t i = 1; i < edits.size(); ++i)
        if (edits[i - 1]->source_offset == edits[i]->source_offset) throw std::invalid_argument("Duplicate record replacement");
    std::size_t cursor = 0;
    std::uintmax_t retained_size = source.size(), added_size = 0;
    bool changed = false;
    for (const auto& dataset : index.datasets) {
        for (const auto& record : dataset.records) {
            if (cursor == edits.size() || edits[cursor]->source_offset > record.offset) continue;
            const auto& edit = *edits[cursor++];
            if (edit.source_offset != record.offset) throw std::invalid_argument("Replacement does not target a complete source record");
            const auto replacement = chunk_at(edit.bytes, 0, edit.bytes.size());
            if (replacement.magic != record.magic) throw std::invalid_argument("Replacement changes the record type");
            (void)read_record(edit.bytes); // bounds, header layout, child counts
            retained_size -= record.total_length;
            if (edit.bytes.size() > maximum - added_size)
                throw DatabaseError(DatabaseErrorCode::too_large, record.offset, "Rewritten database exceeds size limit");
            added_size += edit.bytes.size();
            const auto original = source.subspan(record.offset, record.total_length);
            changed |= !std::equal(original.begin(), original.end(), edit.bytes.begin(), edit.bytes.end());
        }
    }
    if (cursor != edits.size()) throw std::invalid_argument("Replacement does not target a complete source record");
    if (added_size > maximum - retained_size)
        throw DatabaseError(DatabaseErrorCode::too_large, 8, "Rewritten database exceeds size limit");
    const auto final_size = retained_size + added_size;
    DatabaseRecordRewrite result{{}, changed, index.hashing_scheme};
    result.bytes.reserve(static_cast<std::size_t>(final_size));
    result.bytes.insert(result.bytes.end(), source.begin(), source.begin() + index.header_length);
    const auto put_length = [&](std::size_t at, std::size_t size) {
        for (unsigned i = 0; i < 4; ++i) result.bytes.at(at + i) = static_cast<std::uint8_t>(size >> (8 * i));
    };
    const auto copy = [&](std::size_t at, std::size_t length) {
        const auto bytes = source.subspan(at, length);
        result.bytes.insert(result.bytes.end(), bytes.begin(), bytes.end());
    };
    cursor = 0;
    for (const auto& dataset : index.datasets) {
        const auto output_at = result.bytes.size();
        auto source_at = dataset.chunk.offset;
        for (const auto& record : dataset.records) {
            if (cursor == edits.size() || edits[cursor]->source_offset != record.offset) continue;
            copy(source_at, record.offset - source_at);
            const auto& bytes = edits[cursor++]->bytes;
            result.bytes.insert(result.bytes.end(), bytes.begin(), bytes.end());
            source_at = record.offset + record.total_length;
        }
        copy(source_at, dataset.chunk.offset + dataset.chunk.total_length - source_at);
        put_length(output_at + 8, result.bytes.size() - output_at);
    }
    put_length(8, result.bytes.size());
    if (result.bytes.size() != final_size) throw std::logic_error("Database rewrite size mismatch");
    (void)index_database(result.bytes);
    return result;
}
} // namespace deintunes::ipod
