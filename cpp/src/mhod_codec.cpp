// SPDX-License-Identifier: MIT
// Format reference: retained iOpenPod mhod_writer/mhod_parser, native/LICENSE-iOpenPod.
#include "deintunes/ipod/mhod_codec.hpp"
#include "binary.hpp"
#include "generated_fields.hpp"
#include "text.hpp"
#include <algorithm>

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr std::size_t max_blob = 16 * 1024 * 1024, max_atoms = 4096, max_depth = 16;
void budget(std::size_t size) {
    if (size > max_blob) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Metadata resource limit exceeded");
}
void append(std::vector<std::uint8_t>& output, Bytes bytes) {
    if (bytes.size() > max_blob - output.size())
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Metadata resource limit exceeded");
    output.insert(output.end(), bytes.begin(), bytes.end());
}
std::uint32_t big(Bytes bytes, std::size_t at, std::size_t size = 4) {
    require_range(bytes, at, size, bytes.size());
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < size; ++i) value = (value << 8) | bytes[at + i];
    return value;
}
void put(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value, bool be = false, std::size_t size = 4) {
    require_range(bytes, at, size, bytes.size());
    for (std::size_t i = 0; i < size; ++i)
        bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * (be ? size - 1 - i : i)));
}
std::vector<std::uint8_t> header(std::uint32_t type, std::size_t size, TextMetadataOptions options) {
    budget(size);
    std::vector<std::uint8_t> result(24);
    std::copy_n("mhod", 4, result.begin());
    put(result, 4, 24); put(result, 8, static_cast<std::uint32_t>(size)); put(result, 12, type);
    put(result, 16, options.header_unknown_16); put(result, 20, options.header_unknown_20);
    return result;
}
std::string utf8_text(std::string_view text) {
    budget(text.size());
    return decode_text(Bytes{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()}, true);
}
std::string decode_big_text(Bytes bytes) {
    std::vector<std::uint8_t> little(bytes.begin(), bytes.end());
    for (std::size_t i = 0; i + 1 < little.size(); i += 2) std::swap(little[i], little[i + 1]);
    return decode_text(little, false);
}
// mhod_writer.py:74-124: the reference clamps a string MHOD to 4096 UTF-16 bytes, to 8192
// for comment, description and lyrics, and drops a dangling high surrogate. Podcast notes
// are regularly longer than that, so the clamp is the normal path, not an error. The
// result is the payload as it is stored: UTF-16 little-endian, never a view of a local.
std::vector<std::uint8_t> text_payload(std::uint32_t type, std::string_view utf8) {
    auto data = encode_utf16be(utf8);
    const auto limit = type == 8 || type == 10 || type == 14 ? 8192U : 4096U;
    if (data.size() > limit) {
        data.resize(limit);
        // Python's bounded text writer discards an incomplete surrogate pair.
        const auto last = big(data, data.size() - 2, 2);
        if (last >= 0xd800 && last <= 0xdbff) data.resize(data.size() - 2);
    }
    for (std::size_t i = 0; i < data.size(); i += 2) std::swap(data[i], data[i + 1]);
    return data;
}
bool container(std::string_view type) { return type == "sean" || type == "chap"; }
std::size_t atom_header_size(std::string_view type) { return container(type) ? 20 : type == "name" ? 22 : 8; }
ChapterAtom parse_atom(Bytes bytes, std::size_t depth, std::size_t& nodes) {
    if (depth > max_depth || ++nodes > max_atoms)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Chapter atom budget exceeded");
    require_range(bytes, 0, 8, bytes.size());
    const auto size = big(bytes, 0);
    const std::string type(reinterpret_cast<const char*>(bytes.data() + 4), 4);
    const auto prefix = atom_header_size(type);
    if (size < prefix) throw DatabaseError(DatabaseErrorCode::invalid_length, 0, "Chapter atom shorter than its header");
    require_range(bytes, 0, size, bytes.size());
    bytes = bytes.first(size);
    ChapterAtom result;
    result.type = type;
    result.source_header.assign(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(prefix));
    auto at = prefix;
    if (container(type)) {
        if (type == "chap") result.start_ms = big(bytes, 8);
        const auto count = big(bytes, 12);
        if (count > max_atoms - nodes || count > (bytes.size() - at) / 8)
            throw DatabaseError(DatabaseErrorCode::invalid_count, 12, "Impossible chapter atom count");
        result.children.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            auto child = parse_atom(bytes.subspan(at), depth + 1, nodes);
            const auto length = big(bytes, at);
            result.children.push_back(std::move(child)); at += length;
        }
    } else if (type == "name") {
        const auto length = static_cast<std::size_t>(big(bytes, 20, 2)) * 2;
        require_range(bytes, at, length, bytes.size());
        const auto data = bytes.subspan(at, length);
        result.payload.assign(data.begin(), data.end()); result.text = decode_big_text(data);
        at += length;
    } else {
        result.payload.assign(bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.end());
        at = bytes.size();
    }
    result.trailing_bytes.assign(bytes.begin() + static_cast<std::ptrdiff_t>(at), bytes.end());
    return result;
}
std::vector<std::uint8_t> encode_atom(const ChapterAtom& atom, std::size_t depth, std::size_t& nodes) {
    if (depth > max_depth || ++nodes > max_atoms)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Chapter atom budget exceeded");
    if (atom.type.size() != 4)
        throw DatabaseError(DatabaseErrorCode::invalid_header, 4, "Invalid chapter atom type");
    const auto prefix = atom_header_size(atom.type);
    if (!atom.source_header.empty() && atom.source_header.size() != prefix)
        throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "Unexpected chapter atom header size");
    auto output = atom.source_header;
    if (output.empty()) {
        output.resize(prefix);
        if (atom.type == "sean" || atom.type == "name") put(output, 8, 1, true);
    }
    std::copy(atom.type.begin(), atom.type.end(), output.begin() + 4);
    if (container(atom.type)) {
        if (atom.text || !atom.payload.empty() || (atom.type == "sean" && atom.start_ms))
            throw std::invalid_argument("Unexpected chapter container fields");
        if (atom.children.size() > max_atoms - nodes)
            throw DatabaseError(DatabaseErrorCode::too_large, 12, "Chapter atom budget exceeded");
        put(output, 12, static_cast<std::uint32_t>(atom.children.size()), true);
        if (atom.type == "chap" && atom.start_ms) put(output, 8, *atom.start_ms, true);
        for (const auto& child : atom.children) append(output, encode_atom(child, depth + 1, nodes));
    } else if (atom.type == "name") {
        if (!atom.children.empty() || atom.start_ms) throw std::invalid_argument("Unexpected chapter title fields");
        budget(atom.payload.size());
        std::vector<std::uint8_t> edited;
        Bytes payload = atom.payload;
        if (atom.text) {
            budget(atom.text->size());
            if (*atom.text != decode_big_text(payload)) {
                edited = encode_utf16be(*atom.text);
                if (edited.size() > 65535 * 2) edited.resize(65535 * 2);
                payload = edited;
            }
        }
        if (payload.size() % 2 || payload.size() > 65535 * 2)
            throw DatabaseError(DatabaseErrorCode::invalid_length, 20, "Invalid chapter title size");
        put(output, 20, static_cast<std::uint32_t>(payload.size() / 2), true, 2);
        append(output, payload);
    } else {
        if (!atom.children.empty() || atom.text || atom.start_ms) throw std::invalid_argument("Opaque chapter atom has interpreted fields");
        append(output, atom.payload);
    }
    append(output, atom.trailing_bytes);
    put(output, 0, static_cast<std::uint32_t>(output.size()), true);
    return output;
}
}
std::vector<std::uint8_t> write_mhod_text(std::uint32_t type, std::string_view utf8, TextMetadataOptions options) {
    if (utf8.empty()) return {};
    if (!is_string_mhod(type)) throw std::invalid_argument("MHOD type is not a standard text type");
    budget(utf8.size());
    auto data = text_payload(type, utf8);
    if (data.empty()) return {};
    auto output = header(type, 40 + data.size(), options);
    output.resize(40);
    put(output, 24, 1); put(output, 28, static_cast<std::uint32_t>(data.size()));
    put(output, 32, options.string_unknown_32); put(output, 36, options.string_unknown_36);
    append(output, data);
    return output;
}
std::string mhod_text_as_stored(std::uint32_t type, std::string_view utf8) {
    if (utf8.empty()) return {};
    budget(utf8.size());
    return detail::decode_text(text_payload(type, utf8), false);
}
std::vector<std::uint8_t> write_mhod_url(std::uint32_t type, std::string_view utf8, TextMetadataOptions options) {
    if (utf8.empty()) return {};
    if (type != 15 && type != 16) throw std::invalid_argument("Podcast URL MHOD must have type 15 or 16");
    auto text = utf8_text(utf8);
    if (text.size() > 4096) {
        std::size_t end = 4096;
        while (end && (static_cast<unsigned char>(text[end]) & 0xc0) == 0x80) --end;
        text.resize(end);
    }
    auto output = header(type, 24 + text.size(), options);
    append(output, Bytes{reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    return output;
}
ChapterDocument read_chapter_data(std::span<const std::uint8_t> mhod) {
    budget(mhod.size());
    const auto chunk = chunk_at(mhod, 0, mhod.size()); expect(chunk, "mhod");
    if (chunk.header_length < 24 || chunk.total_length != mhod.size() || read_le<std::uint32_t>(mhod, 12) != 17)
        throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "Expected chapter MHOD 17");
    auto result = read_chapter_blob(mhod.subspan(chunk.header_length));
    result.source_header.assign(mhod.begin(), mhod.begin() + chunk.header_length);
    return result;
}
ChapterDocument read_chapter_blob(std::span<const std::uint8_t> body) {
    budget(body.size());
    require_range(body, 0, 12, body.size());
    ChapterDocument result;
    for (std::size_t i = 0; i < 3; ++i) result.preamble[i] = read_le<std::uint32_t>(body, i * 4);
    std::size_t nodes = 0;
    result.root = parse_atom(body.subspan(12), 0, nodes);
    if (result.root.type != "sean") throw DatabaseError(DatabaseErrorCode::unexpected_chunk, 16, "Expected sean chapter root");
    const auto end = 12 + big(body, 12);
    result.trailing_bytes.assign(body.begin() + end, body.end());
    return result;
}
std::vector<std::uint8_t> write_chapter_blob(const ChapterDocument& document) {
    if (document.root.type != "sean") throw std::invalid_argument("Chapter root must be sean");
    std::size_t nodes = 0;
    std::vector<std::uint8_t> output(12);
    for (std::size_t i = 0; i < 3; ++i) put(output, i * 4, document.preamble[i]);
    append(output, encode_atom(document.root, 0, nodes));
    append(output, document.trailing_bytes);
    return output;
}
std::vector<std::uint8_t> write_chapter_data(const ChapterDocument& document) {
    const auto size = document.source_header.empty() ? std::size_t{24} : document.source_header.size();
    if (size < 24 || size > max_blob)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Invalid chapter metadata size");
    const auto body = write_chapter_blob(document);
    if (body.size() > max_blob - size)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Invalid chapter metadata size");
    auto output = document.source_header;
    if (output.empty()) output = header(17, size + body.size(), {});
    std::copy_n("mhod", 4, output.begin());
    put(output, 4, static_cast<std::uint32_t>(size)); put(output, 8, static_cast<std::uint32_t>(size + body.size())); put(output, 12, 17);
    append(output, body);
    return output;
}
std::vector<std::uint8_t> write_chapter_data(std::span<const Chapter> chapters, std::array<std::uint32_t, 3> preamble) {
    if (chapters.empty()) return {};
    if (chapters.size() > 500) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many chapters to author");
    std::size_t input_size = 0;
    for (const auto& chapter : chapters) {
        if (chapter.title.size() > max_blob - input_size)
            throw DatabaseError(DatabaseErrorCode::too_large, 0, "Chapter text budget exceeded");
        input_size += chapter.title.size();
    }
    ChapterDocument document;
    document.preamble = preamble; document.root.type = "sean";
    for (const auto& chapter : chapters) {
        ChapterAtom name; name.type = "name"; name.text = chapter.title;
        ChapterAtom entry; entry.type = "chap"; entry.start_ms = chapter.start_ms;
        entry.children.push_back(std::move(name)); document.root.children.push_back(std::move(entry));
    }
    ChapterAtom terminator;
    terminator.type = "hedr"; terminator.payload.resize(20);
    put(terminator.payload, 0, 1, true); put(terminator.payload, 16, 1, true);
    document.root.children.push_back(std::move(terminator));
    return write_chapter_data(document);
}
} // namespace deintunes::ipod
