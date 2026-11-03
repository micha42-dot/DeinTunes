// SPDX-License-Identifier: MIT
// Format reference: retained iOpenPod parsers/writers, native/LICENSE-iOpenPod.
#include "deintunes/ipod/record_codec.hpp"
#include "binary.hpp"
#include "generated_fields.hpp"
#include <algorithm>
#include <bit>
#include <limits>

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr std::size_t max_record = 16 * 1024 * 1024, max_children = 100000;
void budget(std::size_t size) {
    if (size > max_record) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Record resource limit exceeded");
}
void append(std::vector<std::uint8_t>& output, Bytes value) {
    if (value.size() > max_record - output.size())
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Record resource limit exceeded");
    output.insert(output.end(), value.begin(), value.end());
}
void put(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint64_t value, std::size_t size = 4) {
    require_range(bytes, at, size, bytes.size());
    for (std::size_t i = 0; i < size; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
std::string validate_header(Bytes header) {
    budget(header.size());
    require_range(header, 0, 16, header.size());
    const auto magic = magic_at(header, 0);
    const auto fields = descriptors(magic);
    if (fields.empty()) throw DatabaseError(DatabaseErrorCode::unexpected_chunk, 0, "Unsupported editable record type");
    for (const auto& field : fields) {
        if (field.minimum_header > header.size()) continue;
        require_range(header, field.offset, field.size, header.size());
    }
    return magic;
}
const FieldDescriptor& writable_field(const RecordDocument& document, std::string_view name) {
    const auto magic = validate_header(document.header);
    for (const auto& field : descriptors(magic)) {
        if (field.name != name) continue;
        if (field.minimum_header > document.header.size()) throw std::invalid_argument("Field is absent in this record version");
        if (field.offset == 12 || (magic == "mhyp" && (field.offset == 16 || field.offset == 40)))
            throw std::invalid_argument("Record counts are managed by the serializer");
        return field;
    }
    throw std::invalid_argument("Unknown record field");
}
std::uint32_t metadata_type(Bytes value) {
    budget(value.size());
    const auto chunk = chunk_at(value, 0, value.size()); expect(chunk, "mhod");
    if (chunk.header_length < 24 || chunk.total_length != value.size())
        throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "Invalid metadata object in record");
    return read_le<std::uint32_t>(value, 12);
}
RecordDocument parse_record(Bytes bytes, bool entry, std::size_t& nodes) {
    budget(bytes.size());
    const auto chunk = chunk_at(bytes, 0, bytes.size());
    if (chunk.total_length != bytes.size())
        throw DatabaseError(DatabaseErrorCode::invalid_length, 8, "Record length differs from buffer");
    const auto magic = validate_header(bytes.first(chunk.header_length));
    if (entry && magic != "mhip") throw DatabaseError(DatabaseErrorCode::unexpected_chunk, 0, "Expected playlist entry");
    if (++nodes > max_children) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Record node budget exceeded");
    RecordDocument result;
    result.header.assign(bytes.begin(), bytes.begin() + chunk.header_length);
    const auto count = read_le<std::uint32_t>(bytes, 12);
    auto at = static_cast<std::size_t>(chunk.header_length);
    if (count > max_children - nodes || count > (bytes.size() - at) / 24)
        throw DatabaseError(DatabaseErrorCode::invalid_count, 12, "Impossible metadata count");
    std::size_t string_count = 0;
    result.metadata.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto child = chunk_at(bytes, at, bytes.size());
        const auto object = bytes.subspan(at, child.total_length);
        string_count += is_string_mhod(metadata_type(object));
        result.metadata.emplace_back(object.begin(), object.end()); at += child.total_length; ++nodes;
    }
    if (magic == "mhyp") {
        result.playlist_string_count_bias = static_cast<std::int32_t>(read_le<std::uint16_t>(bytes, 40)) - static_cast<std::int32_t>(string_count);
        const auto entries = read_le<std::uint32_t>(bytes, 16);
        if (entries > max_children - nodes || entries > (bytes.size() - at) / 12)
            throw DatabaseError(DatabaseErrorCode::invalid_count, 16, "Impossible playlist entry count");
        result.entries.reserve(entries);
        for (std::uint32_t i = 0; i < entries; ++i) {
            const auto child = chunk_at(bytes, at, bytes.size());
            result.entries.push_back(parse_record(bytes.subspan(at, child.total_length), true, nodes));
            at += child.total_length;
        }
    }
    result.trailing_bytes.assign(bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.end());
    return result;
}
std::vector<std::uint8_t> encode_record(const RecordDocument& document, bool entry, std::size_t& nodes) {
    const auto magic = validate_header(document.header);
    if (entry && magic != "mhip") throw DatabaseError(DatabaseErrorCode::unexpected_chunk, 0, "Expected playlist entry");
    if (++nodes > max_children || document.metadata.size() > max_children - nodes)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Record node budget exceeded");
    if ((magic != "mhyp" && (!document.entries.empty() || document.playlist_string_count_bias)) ||
        (entry && !document.entries.empty())) throw std::invalid_argument("Unexpected nested record fields");
    auto output = document.header;
    put(output, 4, output.size()); put(output, 12, document.metadata.size());
    std::size_t string_count = 0;
    for (const auto& object : document.metadata) {
        string_count += is_string_mhod(metadata_type(object)); append(output, object); ++nodes;
    }
    if (magic == "mhyp") {
        if (document.entries.size() > max_children - nodes)
            throw DatabaseError(DatabaseErrorCode::too_large, 16, "Record node budget exceeded");
        const auto strings = static_cast<std::int64_t>(string_count) + document.playlist_string_count_bias;
        if (strings < 0 || strings > 65535) throw std::out_of_range("Playlist string count exceeds u16");
        put(output, 40, static_cast<std::uint64_t>(strings), 2); put(output, 16, document.entries.size());
        for (const auto& child : document.entries) append(output, encode_record(child, true, nodes));
    }
    append(output, document.trailing_bytes); put(output, 8, output.size());
    return output;
}
}
RecordDocument read_record(std::span<const std::uint8_t> record) {
    std::size_t nodes = 0; return parse_record(record, false, nodes);
}
std::vector<std::uint8_t> write_record(const RecordDocument& record) {
    std::size_t nodes = 0; return encode_record(record, false, nodes);
}
void set_record_unsigned(RecordDocument& record, std::string_view name, std::uint64_t value) {
    const auto& field = writable_field(record, name);
    if (field.kind != FieldKind::u8 && field.kind != FieldKind::u16 && field.kind != FieldKind::u32 && field.kind != FieldKind::u64)
        throw std::invalid_argument("Field is not an unsigned integer");
    if (field.size < 8 && value >= (std::uint64_t{1} << (field.size * 8))) throw std::out_of_range("Record field overflow");
    put(record.header, field.offset, value, field.size);
}
void set_record_signed(RecordDocument& record, std::string_view name, std::int64_t value) {
    const auto& field = writable_field(record, name);
    if (field.kind != FieldKind::i32) throw std::invalid_argument("Field is not a signed integer");
    if (value < std::numeric_limits<std::int32_t>::min() || value > std::numeric_limits<std::int32_t>::max())
        throw std::out_of_range("Record field overflow");
    put(record.header, field.offset, std::bit_cast<std::uint32_t>(static_cast<std::int32_t>(value)), 4);
}
void set_record_float(RecordDocument& record, std::string_view name, float value) {
    const auto& field = writable_field(record, name);
    if (field.kind != FieldKind::f32) throw std::invalid_argument("Field is not a float");
    put(record.header, field.offset, std::bit_cast<std::uint32_t>(value), 4);
}
void set_record_bytes(RecordDocument& record, std::string_view name, std::span<const std::uint8_t> value) {
    const auto& field = writable_field(record, name);
    if (field.kind != FieldKind::raw) throw std::invalid_argument("Field is not an opaque byte field");
    if (value.size() != field.size) throw std::invalid_argument("Opaque record field has wrong size");
    // memmove semantics are required if a caller passes part of this header.
    const std::vector<std::uint8_t> copy(value.begin(), value.end());
    std::copy(copy.begin(), copy.end(), record.header.begin() + static_cast<std::ptrdiff_t>(field.offset));
}
std::vector<std::uint8_t> write_playlist_position(std::uint32_t position) {
    std::vector<std::uint8_t> result(44);
    std::copy_n("mhod", 4, result.begin());
    put(result, 4, 24); put(result, 8, result.size()); put(result, 12, 100); put(result, 24, position);
    return result;
}
std::vector<std::uint8_t> write_playlist_entry(const PlaylistEntryValues& values, const DeviceTimeContext& time) {
    RecordDocument record;
    record.header.resize(detail::mhip_header_size);
    std::copy_n("mhip", 4, record.header.begin());
    set_record_unsigned(record, "track_id", values.track_id);
    set_record_unsigned(record, "group_id", values.group_id);
    set_record_unsigned(record, "podcast_group_flag", values.podcast_group_flag);
    set_record_unsigned(record, "group_id_ref", values.group_id_ref);
    set_record_unsigned(record, "timestamp", time.unix_to_mac(values.timestamp_unix));
    set_record_unsigned(record, "track_persistent_id", values.track_persistent_id);
    set_record_unsigned(record, "mhip_persistent_id", values.entry_persistent_id);
    record.metadata.push_back(write_playlist_position(values.position));
    return write_record(record);
}
} // namespace deintunes::ipod
