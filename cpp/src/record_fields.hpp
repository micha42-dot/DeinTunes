// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/ipod/record_codec.hpp"
#include "binary.hpp"
#include "generated_fields.hpp"

namespace deintunes::ipod::detail {
inline std::uint64_t record_unsigned(Bytes header, std::string_view name) {
    for (const auto& field : descriptors(magic_at(header, 0))) if (field.name == name) {
        if (field.minimum_header > header.size()) return 0;
        require_range(header, field.offset, field.size, header.size());
        switch (field.kind) {
        case FieldKind::u8: return header[field.offset];
        case FieldKind::u16: return read_le<std::uint16_t>(header, field.offset);
        case FieldKind::u32: return read_le<std::uint32_t>(header, field.offset);
        case FieldKind::u64: return read_le<std::uint64_t>(header, field.offset);
        default: throw std::invalid_argument("Expected unsigned record field");
        }
    }
    throw std::invalid_argument("Unknown record field");
}
inline void playlist_position(RecordDocument& entry, std::uint32_t value) {
    std::vector<std::uint8_t>* found = nullptr;
    for (auto& object : entry.metadata) if (read_le<std::uint32_t>(object, 12) == 100) {
        if (found) throw std::invalid_argument("Ambiguous playlist entry position");
        found = &object;
    }
    if (!found) entry.metadata.push_back(write_playlist_position(value));
    else {
        const auto offset = read_le<std::uint32_t>(*found, 4);
        require_range(*found, offset, 4, found->size());
        for (unsigned i = 0; i < 4; ++i) (*found)[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
}
} // namespace deintunes::ipod::detail
