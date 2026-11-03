// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database_compression.hpp"
#include "binary.hpp"
#include <zlib.h>
#include <algorithm>
#include <array>
#include <limits>

namespace deintunes::ipod {
namespace {
using namespace detail;
void cancelled(const std::stop_token& stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Database compression operation cancelled");
}
void put(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value, unsigned width = 4) {
    require_range(bytes, at, width, bytes.size());
    for (unsigned i = 0; i < width; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
std::size_t header(Bytes source, std::uintmax_t limit) {
    if (source.size() > limit || source.size() > std::numeric_limits<std::uint32_t>::max())
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Database envelope exceeds input budget");
    const auto chunk = chunk_at(source, 0, source.size()); expect(chunk, "mhbd");
    if (chunk.total_length != source.size()) throw DatabaseError(DatabaseErrorCode::invalid_length, 8, "Database envelope size mismatch");
    require_range(source, 0, 16, chunk.header_length); return chunk.header_length;
}
std::vector<std::uint8_t> transform(Bytes source, std::size_t head, bool encode, int level,
                                   std::uintmax_t limit, const std::stop_token& stop) {
    struct Stream {
        z_stream value{}; bool encode, ready = false;
        explicit Stream(bool compression) : encode(compression) {}
        ~Stream() { if (ready) { if (encode) deflateEnd(&value); else inflateEnd(&value); } }
    } stream(encode);
    const auto init = encode ? deflateInit(&stream.value, level) : inflateInit(&stream.value);
    if (init != Z_OK) throw std::runtime_error("Could not initialize zlib stream");
    stream.ready = true;
    std::vector<std::uint8_t> output(source.begin(), source.begin() + static_cast<std::ptrdiff_t>(head));
    std::array<std::uint8_t, 32768> buffer{};
    auto remaining = source.subspan(head);
    while (true) {
        cancelled(stop);
        if (!stream.value.avail_in && !remaining.empty()) {
            const auto count = std::min(remaining.size(), buffer.size());
            stream.value.next_in = const_cast<Bytef*>(remaining.data()); stream.value.avail_in = static_cast<uInt>(count); remaining = remaining.subspan(count);
        }
        stream.value.next_out = buffer.data(); stream.value.avail_out = static_cast<uInt>(buffer.size());
        const auto input_before = stream.value.avail_in;
        const int status = encode ? deflate(&stream.value, remaining.empty() ? Z_FINISH : Z_NO_FLUSH) : inflate(&stream.value, Z_NO_FLUSH);
        const auto written = buffer.size() - stream.value.avail_out;
        if (written > limit - output.size()) throw DatabaseError(DatabaseErrorCode::too_large, head, "Database output budget exceeded");
        output.insert(output.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(written));
        if (status == Z_STREAM_END) {
            if (stream.value.avail_in || !remaining.empty()) throw DatabaseError(DatabaseErrorCode::invalid_length, head, "Trailing bytes after zlib stream");
            break;
        }
        if (status != Z_OK && status != Z_BUF_ERROR) throw DatabaseError(DatabaseErrorCode::invalid_header, head, "Invalid compressed database payload");
        if (!written && stream.value.avail_in == input_before)
            throw DatabaseError(DatabaseErrorCode::truncated, head, "Truncated or stalled database stream");
    }
    cancelled(stop); return output;
}
}
DecodedDatabase decode_itunes_database(std::span<const std::uint8_t> source, std::uintmax_t max_bytes, std::stop_token stop) {
    cancelled(stop); const auto limit = std::min<std::uintmax_t>(max_bytes, std::numeric_limits<std::uint32_t>::max());
    const auto head = header(source, limit); const auto flag = read_le<std::uint32_t>(source, 12);
    const auto cdb = head >= 170 ? read_le<std::uint16_t>(source, 168) : 0;
    if (flag > 2 || cdb > 1 || ((flag == 2) != (cdb == 1))) throw DatabaseError(DatabaseErrorCode::invalid_header, 12, "Inconsistent database compression flags");
    if (flag != 2) { (void)index_database(source, stop); cancelled(stop); return {{source.begin(), source.end()}, false}; }
    auto bytes = transform(source, head, false, 0, limit, stop);
    put(bytes, 8, static_cast<std::uint32_t>(bytes.size())); put(bytes, 12, 1); put(bytes, 168, 0, 2);
    (void)index_database(bytes, stop); cancelled(stop); return {std::move(bytes), true};
}
std::vector<std::uint8_t> encode_itunescdb(std::span<const std::uint8_t> source, int level, std::uintmax_t max_bytes, std::stop_token stop) {
    cancelled(stop);
    if (level < 0 || level > 9) throw std::invalid_argument("Compression level must be 0..9");
    const auto limit = std::min<std::uintmax_t>(max_bytes, std::numeric_limits<std::uint32_t>::max()); const auto head = header(source, limit);
    if (head < 170 || read_le<std::uint16_t>(source, 168)) throw DatabaseError(DatabaseErrorCode::invalid_header, 168, "Expected uncompressed CDB-capable header");
    (void)index_database(source, stop);
    auto result = transform(source, head, true, level, limit, stop);
    put(result, 8, static_cast<std::uint32_t>(result.size())); put(result, 12, 2); put(result, 168, 1, 2);
    cancelled(stop); return result;
}
} // namespace deintunes::ipod
