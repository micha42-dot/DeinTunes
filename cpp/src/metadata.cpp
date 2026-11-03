// SPDX-License-Identifier: MIT
#include "deintunes/ipod/metadata.hpp"
#include "binary.hpp"
#include "generated_fields.hpp"
#include "text.hpp"
#include <bit>
#include <limits>
#include <utility>

namespace deintunes::ipod {
namespace detail {

void utf8_append(std::string& text, std::uint32_t cp) {
    if (cp < 0x80) text.push_back(static_cast<char>(cp));
    else if (cp < 0x800) {
        text.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        text.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp < 0x10000) {
        text.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        text.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        text.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        text.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        text.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        text.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        text.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
}

std::string decode_text(Bytes bytes, bool utf8) {
    std::string result;
    result.reserve(bytes.size());
    for (std::size_t at = 0; at < bytes.size();) {
        if (!utf8) {
            if (bytes.size() - at < 2) { utf8_append(result, 0xfffd); break; }
            const auto word = read_le<std::uint16_t>(bytes, at);
            at += 2;
            if (word >= 0xd800 && word <= 0xdbff) {
                if (bytes.size() - at >= 2) {
                    const auto low = read_le<std::uint16_t>(bytes, at);
                    if (low >= 0xdc00 && low <= 0xdfff) {
                        utf8_append(result, 0x10000 + ((word - 0xd800U) << 10) + low - 0xdc00U);
                        at += 2;
                        continue;
                    }
                } else at = bytes.size(); // one truncated surrogate sequence
                utf8_append(result, 0xfffd);
            } else if (word >= 0xdc00 && word <= 0xdfff) utf8_append(result, 0xfffd);
            else utf8_append(result, word);
            continue;
        }
        const auto lead = bytes[at];
        if (lead < 0x80) { result.push_back(static_cast<char>(lead)); ++at; continue; }
        const unsigned length = lead >= 0xc2 && lead <= 0xdf ? 2 :
                                lead >= 0xe0 && lead <= 0xef ? 3 :
                                lead >= 0xf0 && lead <= 0xf4 ? 4 : 0;
        if (!length) { utf8_append(result, 0xfffd); ++at; continue; }
        unsigned consumed = 1;
        for (; consumed < length && at + consumed < bytes.size(); ++consumed) {
            const auto next = bytes[at + consumed];
            if (next < 0x80 || next > 0xbf) break;
            if (consumed == 1 && ((lead == 0xe0 && next < 0xa0) || (lead == 0xed && next > 0x9f) ||
                                  (lead == 0xf0 && next < 0x90) || (lead == 0xf4 && next > 0x8f))) break;
        }
        if (consumed == length)
            result.append(reinterpret_cast<const char*>(bytes.data() + at), length);
        else utf8_append(result, 0xfffd);
        at += consumed;
    }
    return result;
}

std::vector<std::uint8_t> encode_utf16be(std::string_view text) {
    const auto normalized = decode_text(Bytes(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()), true);
    std::vector<std::uint8_t> result;
    const auto append = [&](std::uint32_t word) {
        result.push_back(static_cast<std::uint8_t>(word >> 8));
        result.push_back(static_cast<std::uint8_t>(word));
    };
    for (std::size_t at = 0; at < normalized.size();) {
        const auto lead = static_cast<std::uint8_t>(normalized[at++]);
        std::uint32_t cp = lead;
        unsigned extra = 0;
        if (lead >= 0xf0) { cp &= 7; extra = 3; }
        else if (lead >= 0xe0) { cp &= 15; extra = 2; }
        else if (lead >= 0xc0) { cp &= 31; extra = 1; }
        while (extra--) cp = (cp << 6) | (static_cast<std::uint8_t>(normalized[at++]) & 63);
        if (cp < 0x10000) append(cp);
        else { cp -= 0x10000; append(0xd800 | (cp >> 10)); append(0xdc00 | (cp & 1023)); }
    }
    return result;
}
} // namespace detail
namespace {
using namespace detail;
void cancelled(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Database metadata parsing cancelled");
}
void validate_header(Bytes bytes, const RecordIndex& record) {
    const auto actual = chunk_at(bytes, record.offset, bytes.size());
    if (actual.magic != record.magic || actual.header_length != record.header_length || actual.total_length != record.total_length)
        throw DatabaseError(DatabaseErrorCode::invalid_header, record.offset, "Record descriptor differs from source");
    for (const auto& field : descriptors(record.magic)) {
        if (field.minimum_header > record.header_length) continue;
        if (field.offset > record.header_length || field.size > record.header_length - field.offset)
            throw DatabaseError(DatabaseErrorCode::invalid_header, record.offset, "Record header cuts a required field");
    }
}

HeaderValue read_field(Bytes bytes, const RecordIndex& record, const FieldDescriptor& field) {
    const auto at = record.offset + field.offset;
    switch (field.kind) {
    case FieldKind::u8: return std::uint64_t{bytes[at]};
    case FieldKind::u16: return std::uint64_t{read_le<std::uint16_t>(bytes, at)};
    case FieldKind::u32: return std::uint64_t{read_le<std::uint32_t>(bytes, at)};
    case FieldKind::u64: return read_le<std::uint64_t>(bytes, at);
    case FieldKind::i32: return std::int64_t{std::bit_cast<std::int32_t>(read_le<std::uint32_t>(bytes, at))};
    case FieldKind::f32:
        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        return std::bit_cast<float>(read_le<std::uint32_t>(bytes, at));
    case FieldKind::raw: return ByteRange{at, field.size};
    }
    throw DatabaseError(DatabaseErrorCode::invalid_header, at, "Unknown field kind");
}

MetadataObject read_object(Bytes bytes, const RecordIndex& record) {
    MetadataObject result{record, std::nullopt, std::nullopt};
    if (record.magic != "mhod") return result;
    if (record.header_length < 24)
        throw DatabaseError(DatabaseErrorCode::invalid_header, record.offset, "Incomplete MHOD header");
    const auto type = read_le<std::uint32_t>(bytes, record.offset + 12);
    result.type = type;
    const auto end = record.offset + record.total_length;
    if (type == 15 || type == 16) {
        auto text = bytes.subspan(record.offset + record.header_length, record.total_length - record.header_length);
        while (!text.empty() && text.back() == 0) text = text.first(text.size() - 1);
        result.text = decode_text(text, true);
    } else if (is_string_mhod(type)) {
        // Standard strings have a fixed subheader at 0x18. Extended MHOD
        // layouts are kept opaque rather than interpreted at guessed offsets.
        if (record.header_length != 24) return result;
        require_range(bytes, record.offset, 40, end);
        const auto encoding = read_le<std::uint32_t>(bytes, record.offset + 24);
        const auto length = read_le<std::uint32_t>(bytes, record.offset + 28);
        require_range(bytes, record.offset + 40, length, end);
        if (encoding <= 2)
            result.text = decode_text(bytes.subspan(record.offset + 40, length), encoding == 2);
    }
    return result;
}

std::uint32_t count_at(Bytes bytes, const RecordIndex& record, std::size_t offset) {
    require_range(bytes, record.offset + offset, 4, record.offset + record.header_length);
    return read_le<std::uint32_t>(bytes, record.offset + offset);
}

void read_objects(Bytes bytes, MediaRecord& record, std::uint32_t count, std::size_t& at, std::stop_token stop) {
    const auto end = record.chunk.offset + record.chunk.total_length;
    if (at > end || count > (end - at) / 12)
        throw DatabaseError(DatabaseErrorCode::invalid_count, at, "Impossible metadata count");
    for (std::uint32_t n = 0; n < count; ++n) {
        cancelled(stop);
        const auto child = chunk_at(bytes, at, end);
        record.metadata.push_back(read_object(bytes, child));
        at += child.total_length;
    }
}

MediaRecord read_media(Bytes bytes, const RecordIndex& chunk, std::stop_token stop) {
    validate_header(bytes, chunk);
    MediaRecord result{chunk, {}, {0, 0}};
    auto at = chunk.offset + chunk.header_length;
    read_objects(bytes, result, count_at(bytes, chunk, 12), at, stop);
    result.trailing_bytes = {at, chunk.offset + chunk.total_length - at};
    return result;
}

PlaylistRecord read_playlist(Bytes bytes, const RecordIndex& chunk, std::uint32_t dataset_type, std::stop_token stop) {
    validate_header(bytes, chunk);
    PlaylistRecord result{{chunk, {}, {0, 0}}, dataset_type, {}};
    auto at = chunk.offset + chunk.header_length;
    read_objects(bytes, result.record, count_at(bytes, chunk, 12), at, stop);
    const auto end = chunk.offset + chunk.total_length;
    const auto count = count_at(bytes, chunk, 16);
    if (count > (end - at) / 12)
        throw DatabaseError(DatabaseErrorCode::invalid_count, at, "Impossible playlist entry count");
    for (std::uint32_t n = 0; n < count; ++n) {
        cancelled(stop);
        const auto entry = chunk_at(bytes, at, end);
        expect(entry, "mhip");
        result.entries.push_back({read_media(bytes, entry, stop)});
        at += entry.total_length;
    }
    result.record.trailing_bytes = {at, end - at};
    return result;
}
} // namespace

DatabaseContent::DatabaseContent(std::vector<std::uint8_t> source, std::stop_token stop)
    : index(index_database(source, stop)), source_(std::make_shared<const std::vector<std::uint8_t>>(std::move(source))) {
    const auto input = bytes();
    for (const auto& dataset : index.datasets) {
        for (const auto& record : dataset.records) {
            cancelled(stop);
            if (dataset.type == 1) tracks.push_back(read_media(input, record, stop));
            else if (dataset.type == 4) albums.push_back(read_media(input, record, stop));
            else if (dataset.type == 8) artists.push_back(read_media(input, record, stop));
            else if (dataset.type == 2 || dataset.type == 3 || dataset.type == 5)
                playlists.push_back(read_playlist(input, record, dataset.type, stop));
        }
    }
    cancelled(stop);
}

std::span<const std::uint8_t> DatabaseContent::bytes(ByteRange range) const {
    require_range(bytes(), range.offset, range.length, source_->size());
    return bytes().subspan(range.offset, range.length);
}

std::vector<HeaderField> DatabaseContent::fields(const RecordIndex& record) const {
    validate_header(bytes(), record);
    std::vector<HeaderField> result;
    result.reserve(descriptors(record.magic).size());
    for (const auto& field : descriptors(record.magic))
        if (field.minimum_header <= record.header_length)
            result.push_back({field.name, read_field(bytes(), record, field)});
    return result;
}

std::optional<HeaderValue> DatabaseContent::field(const RecordIndex& record, std::string_view name) const {
    validate_header(bytes(), record);
    for (const auto& field : descriptors(record.magic))
        if (field.name == name && field.minimum_header <= record.header_length)
            return read_field(bytes(), record, field);
    return std::nullopt;
}

DatabaseContent read_database(std::vector<std::uint8_t> source, std::stop_token stop) { return DatabaseContent(std::move(source), stop); }
DatabaseContent read_database_file(const std::filesystem::path& file, std::uintmax_t max_bytes) {
    return read_database(detail::load_database_bytes(file, max_bytes));
}
} // namespace deintunes::ipod
