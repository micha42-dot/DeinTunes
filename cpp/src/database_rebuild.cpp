// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database_rebuild.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include "binary.hpp"
#include <algorithm>
#include <limits>
#include <map>
#include <set>

namespace deintunes::ipod {
namespace {
using namespace detail;
void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Database rebuild cancelled");
}
bool known(std::uint32_t type) {
    switch (type) { case 1: case 2: case 3: case 4: case 5: case 6: case 8: case 10: return true; default: return false; }
}
const char* record_magic(std::uint32_t type) {
    switch (type) {
    case 1: case 6: case 10: return "mhit";
    case 2: case 3: case 5: return "mhyp";
    case 4: return "mhia";
    case 8: return "mhii";
    default: throw std::logic_error("No record type for opaque dataset");
    }
}
// List magic of a dataset type; only the types a caller may create are known.
const char* list_magic(std::uint32_t type) {
    switch (type) {
    case 1: return "mhlt";
    case 2: case 3: case 5: return "mhlp";
    case 4: return "mhla";
    case 8: return "mhli";
    default: throw std::invalid_argument("This dataset type cannot be created");
    }
}
// Enforce node budgets before index_database allocates vectors for records.
void preflight(Bytes source, DatabaseRebuildLimits limits, std::stop_token stop) {
    const auto root = chunk_at(source, 0, source.size()); expect(root, "mhbd");
    if (root.header_length < 34 || root.total_length != source.size()) throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "Invalid rebuild source container");
    if (read_le<std::uint32_t>(source, 12) == 2) throw DatabaseError(DatabaseErrorCode::compressed_unsupported, 12, "Decode iTunesCDB before rebuilding lists");
    const auto count = read_le<std::uint32_t>(source, 20);
    if (count > limits.datasets) throw DatabaseError(DatabaseErrorCode::too_large, 20, "Source dataset budget exceeded");
    std::size_t at = root.header_length, records = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        check(stop);
        const auto dataset = chunk_at(source, at, source.size()); expect(dataset, "mhsd");
        if (dataset.header_length < 16) throw DatabaseError(DatabaseErrorCode::invalid_header, at, "Incomplete dataset header");
        if (known(read_le<std::uint32_t>(source, at + 12))) {
            const auto list = chunk_at(source, at + dataset.header_length, at + dataset.total_length, true);
            if (list.total_length > limits.records - records) throw DatabaseError(DatabaseErrorCode::too_large, list.offset + 8, "Source record budget exceeded");
            records += list.total_length;
        }
        at += dataset.total_length;
    }
}
void put(std::vector<std::uint8_t>& bytes, std::size_t offset, std::size_t value) {
    if (value > std::numeric_limits<std::uint32_t>::max()) throw std::logic_error("Rebuild length exceeds uint32");
    for (unsigned i = 0; i < 4; ++i) bytes.at(offset + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
}
DatabaseListRebuild rebuild_database_lists(std::span<const std::uint8_t> source,
    std::span<const DatabaseListEdit> edits, std::span<const DatabaseListAddition> additions,
    DatabaseRebuildLimits limits, std::stop_token stop) {
    check(stop);
    const auto maximum = std::min<std::uintmax_t>(limits.output_bytes, std::numeric_limits<std::uint32_t>::max());
    if (source.size() > std::min<std::uintmax_t>(limits.source_bytes, std::numeric_limits<std::uint32_t>::max()))
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Source database exceeds rebuild limit");
    preflight(source, limits, stop);
    const auto index = index_database(source, stop);
    // New containers: validate the supplied empty dataset and its records before
    // anything is composed, so a bad addition never yields a draft.
    std::size_t addition_bytes = 0, addition_records = 0;
    if (index.datasets.size() + additions.size() > limits.datasets)
        throw DatabaseError(DatabaseErrorCode::too_large, 20, "Rebuilt dataset budget exceeded");
    for (const auto& addition : additions) {
        check(stop);
        const auto dataset = chunk_at(addition.empty_dataset, 0, addition.empty_dataset.size());
        expect(dataset, "mhsd");
        if (dataset.header_length < 16 || dataset.total_length != addition.empty_dataset.size())
            throw std::invalid_argument("Empty dataset container is not one complete mhsd chunk");
        if (read_le<std::uint32_t>(addition.empty_dataset, 12) != addition.dataset_type)
            throw std::invalid_argument("Empty dataset container type does not match the addition");
        // Inside a list chunk the third header field is the record count, so the
        // chunk is read without a total length here.
        const auto list = chunk_at(addition.empty_dataset, dataset.header_length, dataset.total_length, true);
        expect(list, list_magic(addition.dataset_type));
        if (list.total_length != 0)
            throw std::invalid_argument("Empty dataset container already holds records");
        if (static_cast<std::size_t>(dataset.header_length) + list.header_length != addition.empty_dataset.size())
            throw std::invalid_argument("Empty dataset container is not one header plus an empty list");
        addition_bytes += addition.empty_dataset.size();
        for (const auto& record : addition.records) {
            check(stop);
            const auto chunk = chunk_at(record, 0, record.size());
            expect(chunk, record_magic(addition.dataset_type));
            (void)read_record(record);
            addition_bytes += record.size();
            ++addition_records;
        }
    }
    if (addition_records > limits.records) throw DatabaseError(DatabaseErrorCode::too_large, 8, "Rebuilt record budget exceeded");
    if (edits.size() > index.datasets.size()) throw std::invalid_argument("Too many dataset list edits");
    std::map<std::size_t, const DatabaseListEdit*> requested;
    for (const auto& edit : edits) {
        check(stop);
        if (!requested.emplace(edit.dataset_source_offset, &edit).second) throw std::invalid_argument("Duplicate dataset list edit");
    }
    struct Prepared {
        const DatasetIndex* dataset;
        std::size_t prefix, output_size;
        std::vector<Bytes> records;
    };
    std::vector<Prepared> prepared; prepared.reserve(edits.size());
    DatabaseListRebuild result{{{}, false, index.hashing_scheme}, {}};
    std::uintmax_t retained = source.size(), added = 0;
    std::size_t output_records = 0;
    for (const auto& dataset : index.datasets) {
        check(stop);
        const auto found = requested.find(dataset.chunk.offset);
        const auto count = found == requested.end() ? dataset.records.size() : found->second->records.size();
        if (count > limits.records - output_records || count > std::numeric_limits<std::uint32_t>::max())
            throw DatabaseError(DatabaseErrorCode::too_large, dataset.chunk.offset, "Output record budget exceeded");
        output_records += count;
        if (found == requested.end()) continue;
        if (!dataset.list_magic) throw std::invalid_argument("Cannot rebuild an opaque dataset");
        const auto& edit = *found->second;
        const auto list = chunk_at(source, dataset.chunk.offset + dataset.chunk.header_length, dataset.chunk.offset + dataset.chunk.total_length, true);
        Prepared output{&dataset, dataset.chunk.header_length + list.header_length, 0, {}};
        output.output_size = output.prefix; output.records.reserve(count);
        DatabaseListDelta delta{dataset.chunk.offset, dataset.type, dataset.records.size(), count, 0, {}};
        std::map<std::size_t, const RecordIndex*> available;
        for (const auto& record : dataset.records) { check(stop); available.emplace(record.offset, &record); }
        std::set<std::size_t> used;
        for (const auto& entry : edit.records) {
            check(stop);
            Bytes bytes;
            if (const auto ref = std::get_if<ExistingDatabaseRecord>(&entry)) {
                const auto record = available.find(ref->source_offset);
                if (record == available.end() || !used.insert(ref->source_offset).second) throw std::invalid_argument("Record reference is missing, repeated or belongs to another dataset");
                bytes = source.subspan(record->second->offset, record->second->total_length);
            } else {
                bytes = std::get<std::vector<std::uint8_t>>(entry);
                const auto record = chunk_at(bytes, 0, bytes.size()); expect(record, record_magic(dataset.type));
                (void)read_record(bytes);
                ++delta.inserted_records;
            }
            if (output.output_size > maximum || bytes.size() > maximum - output.output_size)
                throw DatabaseError(DatabaseErrorCode::too_large, dataset.chunk.offset, "Rebuilt dataset exceeds byte budget");
            output.output_size += bytes.size(); output.records.push_back(bytes);
        }
        for (const auto& record : dataset.records) {
            check(stop); if (!used.contains(record.offset)) delta.removed_source_offsets.push_back(record.offset);
        }
        retained -= dataset.chunk.total_length;
        if (output.output_size > maximum - added) throw DatabaseError(DatabaseErrorCode::too_large, dataset.chunk.offset, "Rebuilt database exceeds byte budget");
        added += output.output_size;
        prepared.push_back(std::move(output)); result.lists.push_back(std::move(delta)); requested.erase(found);
    }
    if (!requested.empty()) throw std::invalid_argument("List edit does not target an existing source dataset");
    if (addition_bytes > maximum || retained > maximum - addition_bytes ||
        added > maximum - retained - addition_bytes)
        throw DatabaseError(DatabaseErrorCode::too_large, 8, "Rebuilt database exceeds byte budget");
    const auto final_size = static_cast<std::size_t>(retained + added + addition_bytes);
    result.draft.bytes.reserve(final_size);
    const auto append = [&](Bytes bytes) {
        while (!bytes.empty()) {
            check(stop); const auto count = std::min<std::size_t>(bytes.size(), 65536);
            result.draft.bytes.insert(result.draft.bytes.end(), bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(count));
            bytes = bytes.subspan(count);
        }
    };
    append(source.first(index.header_length));
    std::size_t next = 0;
    for (const auto& dataset : index.datasets) {
        check(stop);
        if (next == prepared.size() || prepared[next].dataset != &dataset) { append(source.subspan(dataset.chunk.offset, dataset.chunk.total_length)); continue; }
        const auto& output = prepared[next++]; const auto at = result.draft.bytes.size();
        append(source.subspan(dataset.chunk.offset, output.prefix));
        for (const auto bytes : output.records) append(bytes);
        put(result.draft.bytes, at + 8, output.output_size);
        put(result.draft.bytes, at + dataset.chunk.header_length + 8, output.records.size());
    }
    for (const auto& addition : additions) {
        check(stop);
        const auto at = result.draft.bytes.size();
        append(addition.empty_dataset);
        for (const auto& record : addition.records) append(record);
        put(result.draft.bytes, at + 8, result.draft.bytes.size() - at);
        put(result.draft.bytes, at + read_le<std::uint32_t>(addition.empty_dataset, 4) + 8,
            addition.records.size());
    }
    if (!additions.empty()) put(result.draft.bytes, 20, index.datasets.size() + additions.size());
    put(result.draft.bytes, 8, final_size);
    if (result.draft.bytes.size() != final_size) throw std::logic_error("Database rebuild size mismatch");
    result.draft.content_changed = !std::equal(source.begin(), source.end(), result.draft.bytes.begin(), result.draft.bytes.end());
    (void)index_database(result.draft.bytes, stop); check(stop); return result;
}

DatabaseListRebuild rebuild_database_lists(std::span<const std::uint8_t> source,
    std::span<const DatabaseListEdit> edits, DatabaseRebuildLimits limits, std::stop_token stop) {
    return rebuild_database_lists(source, edits, std::span<const DatabaseListAddition>{}, limits, stop);
}
}
