// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database.hpp"
#include "binary.hpp"

#include <fstream>
#include <limits>
#include <utility>

namespace deintunes::ipod {

DatabaseError::DatabaseError(DatabaseErrorCode code, std::size_t offset, const std::string& message)
    : std::runtime_error(message + " at byte " + std::to_string(offset)), code_(code), offset_(offset) {}

namespace {
using namespace detail;

std::pair<std::string, std::string> list_types(std::uint32_t type) {
    switch (type) {
    case 1: case 6: case 10: return {"mhlt", "mhit"};
    case 2: case 3: case 5: return {"mhlp", "mhyp"};
    case 4: return {"mhla", "mhia"};
    case 8: return {"mhli", "mhii"};
    default: return {};
    }
}
} // namespace

DatabaseIndex index_database(std::span<const std::uint8_t> bytes, std::stop_token stop) {
    using namespace detail;
    const auto cancelled = [&] {
        if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Database indexing cancelled");
    };
    cancelled();
    // Check the format marker before interpreting its remaining fields.
    require_range(bytes, 0, 12, bytes.size());
    if (magic_at(bytes, 0) != "mhbd")
        throw DatabaseError(DatabaseErrorCode::unexpected_chunk, 0, "Expected mhbd database");
    const auto root = chunk_at(bytes, 0, bytes.size());
    if (root.header_length < 34)
        throw DatabaseError(DatabaseErrorCode::invalid_header, 4, "Incomplete mhbd metadata");
    const auto compressed = read_le<std::uint32_t>(bytes, 12);
    if (compressed == 2)
        throw DatabaseError(DatabaseErrorCode::compressed_unsupported, 12,
                            "Decode the iTunesCDB envelope before indexing its normalized snapshot");
    if (root.total_length != bytes.size())
        throw DatabaseError(DatabaseErrorCode::invalid_length, 8, "Database length differs from file length");
    DatabaseIndex result{root.header_length, root.total_length, compressed,
                         read_le<std::uint32_t>(bytes, 16), read_le<std::uint64_t>(bytes, 24),
                         read_le<std::uint16_t>(bytes, 32), std::nullopt, {}};
    if (root.header_length >= 50)
        result.hashing_scheme = read_le<std::uint16_t>(bytes, 48);
    const auto count = read_le<std::uint32_t>(bytes, 20);
    auto at = static_cast<std::size_t>(root.header_length);
    if (count > (bytes.size() - at) / 16)
        throw DatabaseError(DatabaseErrorCode::invalid_count, 20, "Impossible dataset count");
    for (std::uint32_t n = 0; n < count; ++n) {
        cancelled();
        const auto record = chunk_at(bytes, at, root.total_length);
        expect(record, "mhsd");
        if (record.header_length < 16)
            throw DatabaseError(DatabaseErrorCode::invalid_header, at, "Incomplete mhsd metadata");
        DatasetIndex dataset{record, read_le<std::uint32_t>(bytes, at + 12), std::nullopt, {}};
        const auto [list_magic, item_magic] = list_types(dataset.type);
        if (!list_magic.empty()) {
            const auto end = at + record.total_length;
            const auto list = chunk_at(bytes, at + record.header_length, end, true);
            expect(list, list_magic);
            dataset.list_magic = list.magic;
            // The list's third word is the number of records, not a length.
            const auto item_count = list.total_length;
            auto child_at = list.offset + list.header_length;
            if (item_count > (end - child_at) / 12)
                throw DatabaseError(DatabaseErrorCode::invalid_count, list.offset + 8, "Impossible record count");
            for (std::uint32_t i = 0; i < item_count; ++i) {
                cancelled();
                const auto child = chunk_at(bytes, child_at, end);
                expect(child, item_magic);
                dataset.records.push_back(child);
                child_at += child.total_length;
            }
            if (child_at != end)
                throw DatabaseError(DatabaseErrorCode::invalid_length, child_at, "Unaccounted list payload");
        }
        // Unknown datasets remain explicitly opaque. Their verified byte range
        // is indexed, never rewritten, discarded or interpreted as an empty list.
        result.datasets.push_back(std::move(dataset));
        at += record.total_length;
    }
    if (at != root.total_length)
        throw DatabaseError(DatabaseErrorCode::invalid_length, at, "Unaccounted database payload");
    cancelled(); return result;
}

std::vector<std::uint8_t> detail::load_database_bytes(const std::filesystem::path& file, std::uintmax_t max_bytes) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) throw DatabaseError(DatabaseErrorCode::io, 0, "Cannot open database for reading");
    const auto position = input.tellg();
    if (position < 0) throw DatabaseError(DatabaseErrorCode::io, 0, "Cannot determine database length");
    const auto size = static_cast<std::uintmax_t>(position);
    if (size > max_bytes || size > std::numeric_limits<std::uint32_t>::max() ||
        size > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()) ||
        size > std::numeric_limits<std::size_t>::max())
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Database exceeds configured size limit");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (size && !input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
        throw DatabaseError(DatabaseErrorCode::io, 0, "Database changed or could not be read completely");
    if (input.peek() != std::char_traits<char>::eof())
        throw DatabaseError(DatabaseErrorCode::io, 0, "Database grew while reading");
    return bytes;
}

DatabaseIndex index_database_file(const std::filesystem::path& file, std::uintmax_t max_bytes) {
    return index_database(detail::load_database_bytes(file, max_bytes));
}
} // namespace deintunes::ipod
