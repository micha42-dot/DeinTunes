// SPDX-License-Identifier: MIT
// ID3v2 and MP4 ilst metadata. Reference: retained iOpenPod pc_library tag
// mapping (mutagen), native/LICENSE-iOpenPod.
#include "deintunes/ipod/media_transfer.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "text.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>

namespace deintunes::ipod {
namespace {
using Bytes = std::vector<std::uint8_t>;

void append_utf8(std::string& out, char32_t code) {
    if (code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) code = 0xfffd;
    if (code < 0x80) {
        out.push_back(static_cast<char>(code));
    } else if (code < 0x800) {
        out.push_back(static_cast<char>(0xc0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    } else if (code < 0x10000) {
        out.push_back(static_cast<char>(0xe0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    } else {
        out.push_back(static_cast<char>(0xf0 | (code >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
    }
}
std::string latin1(const std::uint8_t* data, std::size_t size) {
    std::string out;
    out.reserve(size);
    for (std::size_t i = 0; i < size; ++i) append_utf8(out, data[i]);
    return out;
}
std::string utf16(const std::uint8_t* data, std::size_t size, bool big_endian) {
    std::string out;
    std::size_t at = 0;
    while (at + 1 < size) {
        char32_t unit = big_endian ? (char32_t(data[at]) << 8 | data[at + 1])
                                   : (char32_t(data[at + 1]) << 8 | data[at]);
        at += 2;
        if (unit == 0) break;
        if (unit >= 0xd800 && unit <= 0xdbff && at + 1 < size) {
            const char32_t low = big_endian ? (char32_t(data[at]) << 8 | data[at + 1])
                                            : (char32_t(data[at + 1]) << 8 | data[at]);
            if (low >= 0xdc00 && low <= 0xdfff) {
                at += 2;
                unit = 0x10000 + ((unit - 0xd800) << 10) + (low - 0xdc00);
            }
        }
        append_utf8(out, unit);
    }
    return out;
}
// 0 latin-1, 1 UTF-16 with BOM, 2 UTF-16BE, 3 UTF-8 (ID3v2.4).
std::string id3_text(const std::uint8_t* data, std::size_t size, std::uint8_t encoding) {
    switch (encoding) {
    case 0: return latin1(data, size);
    case 1:
        if (size >= 2 && data[0] == 0xfe && data[1] == 0xff) return utf16(data + 2, size - 2, true);
        if (size >= 2 && data[0] == 0xff && data[1] == 0xfe) return utf16(data + 2, size - 2, false);
        return utf16(data, size, false);
    case 2: return utf16(data, size, true);
    case 3: {
        std::string out(reinterpret_cast<const char*>(data), size);
        while (!out.empty() && out.back() == '\0') out.pop_back();
        return out;
    }
    default: return {};
    }
}
// COMM/TXXX payload: encoding, NUL-terminated description, then the value.
std::pair<std::string, std::string> described(const std::uint8_t* data, std::size_t size, std::uint8_t encoding) {
    if (size == 0) return {};
    const auto step = (encoding == 1 || encoding == 2) ? std::size_t{2} : std::size_t{1};
    std::size_t at = 1; // skip the encoding byte
    const std::size_t start = at;
    bool found = false;
    while (at + step <= size) {
        if (step == 2 ? (data[at] == 0 && data[at + 1] == 0) : data[at] == 0) { found = true; break; }
        at += step;
    }
    const auto description = id3_text(data + start, (found ? at : size) - start, encoding);
    const auto value_at = found ? at + step : size;
    return {description, id3_text(data + value_at, size - value_at, encoding)};
}
// APIC (v2.3/2.4) and PIC (v2.2) each carry one embedded picture. The first
// frame wins; later ones never replace it. Bytes stay exactly as stored.
void read_id3_picture(MediaFileTags& tags, const std::uint8_t* data, std::size_t size,
                      std::uint8_t version) {
    if (size < 2 || !tags.cover_art.empty()) return;
    const auto encoding = data[0];
    std::size_t at = 1;
    std::string mime;
    if (version == 2) {
        if (at + 3 > size) return;
        const std::string format(reinterpret_cast<const char*>(data + at), 3);
        at += 3;
        if (format == "PNG") {
            mime = "image/png";
        } else if (format == "JPG") {
            mime = "image/jpeg";
        } else {
            mime = "image/";
            for (const char ch : format)
                mime.push_back(ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch);
        }
    } else {
        while (at < size && data[at] != 0) ++at;
        mime = latin1(data + 1, at - 1);
        if (at >= size) return;
        ++at; // MIME NUL
    }
    if (at >= size) return;
    ++at; // picture type
    // The description terminator is two bytes wide for UTF-16 text.
    const bool wide = encoding == 1 || encoding == 2;
    bool found = false;
    std::size_t scan = at;
    if (wide) {
        while (scan + 1 < size) {
            if (data[scan] == 0 && data[scan + 1] == 0) { found = true; break; }
            scan += 2;
        }
        at = scan + 2;
    } else {
        while (scan < size) {
            if (data[scan] == 0) { found = true; break; }
            ++scan;
        }
        at = scan + 1;
    }
    if (!found || at >= size) return;
    tags.cover_art_mime = mime.empty() ? "image/jpeg" : mime;
    tags.cover_art.assign(data + at, data + size);
}
// POPM/POP: e-mail (Latin-1, NUL terminated), rating byte, optional 32-bit
// play counter. The raw values are kept; the device rating is a later mapping.
void read_id3_popm(MediaFileTags& tags, const std::uint8_t* data, std::size_t size) {
    if (tags.has_rating || size < 2) return;
    std::size_t at = 0;
    while (at < size && data[at] != 0) ++at;
    if (at + 1 >= size) return;
    ++at; // e-mail NUL
    const auto rating = data[at++];
    std::uint32_t counter = 0;
    for (std::size_t taken = 0; at < size && taken < 4; ++taken) counter = (counter << 8) | data[at++];
    tags.has_rating = true;
    tags.rating = rating;
    tags.rating_counter = counter;
}
std::string upper(std::string_view value) {
    std::string out(value);
    for (auto& ch : out) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return out;
}
void year_from_text(MediaFileTags& tags, std::string_view value) {
    std::uint32_t year = 0;
    std::size_t digits = 0;
    while (digits < value.size() && digits < 4 && value[digits] >= '0' && value[digits] <= '9') {
        year = year * 10 + static_cast<std::uint32_t>(value[digits] - '0');
        ++digits;
    }
    if (digits == 4 && year >= 1000 && year <= 9999) tags.year = year;
}
void pair_from_text(std::uint32_t& first, std::uint32_t& second, std::string_view value) {
    std::size_t at = 0;
    const auto read = [&](std::uint32_t& target) {
        std::uint32_t number = 0;
        const auto start = at;
        while (at < value.size() && value[at] >= '0' && value[at] <= '9') {
            number = number * 10 + static_cast<std::uint32_t>(value[at] - '0');
            ++at;
        }
        if (at > start) target = number;
    };
    read(first);
    if (at < value.size() && value[at] == '/') { ++at; read(second); }
}
class File {
public:
    explicit File(const std::filesystem::path& path) : input_(path, std::ios::binary) {
        if (!input_.is_open()) throw std::runtime_error("Cannot open media file for tags: " + path.string());
        input_.seekg(0, std::ios::end);
        const auto end = input_.tellg();
        if (end < 0) throw std::runtime_error("Cannot size media file for tags");
        size_ = static_cast<std::uintmax_t>(end);
        input_.seekg(0);
    }
    std::uintmax_t size() const { return size_; }
    Bytes read(std::uint64_t offset, std::size_t count) {
        if (offset > size_) return {};
        count = static_cast<std::size_t>(std::min<std::uintmax_t>(count, size_ - offset));
        input_.clear();
        input_.seekg(static_cast<std::streamoff>(offset));
        Bytes bytes(count);
        if (count) input_.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(count));
        bytes.resize(static_cast<std::size_t>(input_.gcount()));
        return bytes;
    }
private:
    std::ifstream input_;
    std::uintmax_t size_ = 0;
};
std::uint32_t be32(const std::uint8_t* bytes) {
    return (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
           (std::uint32_t(bytes[2]) << 8) | std::uint32_t(bytes[3]);
}
std::uint32_t syncsafe(const std::uint8_t* bytes) {
    return (std::uint32_t(bytes[0] & 0x7f) << 21) | (std::uint32_t(bytes[1] & 0x7f) << 14) |
           (std::uint32_t(bytes[2] & 0x7f) << 7) | std::uint32_t(bytes[3] & 0x7f);
}
constexpr std::uintmax_t max_tag_bytes = 32ULL * 1024 * 1024;
constexpr std::size_t max_frames = 100000;
void apply_text(MediaFileTags& tags, std::string_view id, std::string_view value) {
    const auto text = std::string(value);
    if (id == "TIT2" || id == "TT2") tags.title = text;
    else if (id == "TPE1" || id == "TP1") tags.artist = text;
    else if (id == "TALB" || id == "TAL") tags.album = text;
    else if (id == "TPE2" || id == "TP2") tags.album_artist = text;
    else if (id == "TCON" || id == "TCO") tags.genre = text;
    else if (id == "TCOM" || id == "TCM") tags.composer = text;
    else if (id == "TIT1" || id == "TT1") tags.grouping = text;
    else if (id == "TCAT") tags.category = text;
    else if (id == "TRCK" || id == "TRK") pair_from_text(tags.track_number, tags.total_tracks, text);
    else if (id == "TPOS" || id == "TPA") pair_from_text(tags.disc_number, tags.total_discs, text);
    else if (id == "TYER" || id == "TYE" || id == "TDRC") year_from_text(tags, text);
}
void apply_described(MediaFileTags& tags, const std::string& description_in, const std::string& value) {
    if (value.empty()) return;
    const auto description = upper(description_in);
    if (description == "SHOW" || description == "TVSHOW") tags.show_name = value;
    else if (description == "DESCRIPTION") tags.description = value;
    else if (description == "SUBTITLE") tags.subtitle = value;
    else if (description == "EPISODE_ID") tags.episode_id = value;
    else if (description == "NETWORK" || description == "TVNETWORK") tags.network_name = value;
    else if (description == "SORT_SHOW" || description == "SHOWSORT") tags.sort_show = value;
    else if (description == "KEYWORDS") tags.keywords = value;
    else if (description == "SHOW_LOCALE" || description == "SHOWLOCALE") tags.show_locale = value;
    else if ((description == "COMMENT" || description.empty()) && tags.comment.empty()) tags.comment = value;
}
// --- Chapter markers ------------------------------------------------------
// Nero "chpl" chapters in MP4 containers and ID3v2 CHAP frames in MP3 files.
// Both sources are normalized the same way as the retained Python reader:
// strictly increasing millisecond starts, at most 500 entries, trimmed and
// NUL-free titles. One implausible marker drops the whole timeline instead of
// writing a guessed list to the device.
constexpr std::size_t max_chapters = 500;
constexpr std::uint32_t max_chapter_start_ms = 0xfffffffe;

bool suspicious_chapter_title(std::string_view title) {
    if (title.find('\0') != std::string_view::npos) return true;
    std::size_t characters = 0, replacement = 0;
    for (std::size_t at = 0; at < title.size(); ++at) {
        const auto value = static_cast<unsigned char>(title[at]);
        if ((value & 0xc0) != 0x80) ++characters;
        if (value < 32 && title[at] != '\t' && title[at] != '\r' && title[at] != '\n') return true;
        if (value == 0xef && at + 2 < title.size() && static_cast<unsigned char>(title[at + 1]) == 0xbd &&
            static_cast<unsigned char>(title[at + 2]) == 0xbd) { ++replacement; at += 2; }
    }
    return replacement > std::max<std::size_t>(1, characters / 10);
}
bool normalize_chapters(std::vector<MediaChapter>& chapters) {
    if (chapters.empty() || chapters.size() > max_chapters) return false;
    std::uint32_t previous = 0;
    bool first = true;
    for (std::size_t index = 0; index < chapters.size(); ++index) {
        auto& chapter = chapters[index];
        if (chapter.start_ms > max_chapter_start_ms || (!first && chapter.start_ms <= previous)) return false;
        auto title = trim_unicode_whitespace(chapter.title);
        if (suspicious_chapter_title(title)) return false;
        chapter.title = title.empty() ? "Chapter " + std::to_string(index + 1) : std::move(title);
        previous = chapter.start_ms;
        first = false;
    }
    return true;
}
// CHAP frames keep their title in an ordinary text sub-frame; the first text
// sub-frame wins, matching the retained Python reader.
std::string chap_title(const std::uint8_t* data, std::size_t size, std::uint8_t version) {
    const std::size_t id_size = version == 2 ? 3 : 4;
    const std::size_t frame_header = version == 2 ? 6 : 10;
    for (std::size_t at = 0; at + frame_header <= size;) {
        if (data[at] == 0) break;
        const std::string id(reinterpret_cast<const char*>(data + at), id_size);
        const std::uint32_t length = version == 2
            ? (std::uint32_t(data[at + 3]) << 16) | (std::uint32_t(data[at + 4]) << 8) | data[at + 5]
            : version == 4 ? syncsafe(data + at + 4) : be32(data + at + 4);
        const std::size_t payload = at + frame_header;
        if (length > size - payload) break;
        if (id[0] == 'T' && length > 1) {
            if (auto value = id3_text(data + payload + 1, length - 1, data[payload]); !value.empty()) return value;
        }
        at = payload + length;
    }
    return {};
}
MediaFileTags read_id3(File& file) {
    MediaFileTags tags;
    const auto header = file.read(0, 10);
    // An untagged file is not an error: the caller falls back to its own data.
    if (header.size() < 10 || std::memcmp(header.data(), "ID3", 3) != 0) return tags;
    const auto version = header[3];
    if (version < 2 || version > 4) throw std::runtime_error("Unsupported ID3v2 version");
    const bool unsynchronised = (header[5] & 0x80) != 0, extended = (header[5] & 0x40) != 0;
    const std::uint32_t size = syncsafe(header.data() + 6);
    if (size > max_tag_bytes) throw std::runtime_error("ID3v2 tag exceeds the byte budget");
    auto body = file.read(10, size);
    if (body.size() != size) throw std::runtime_error("ID3v2 tag is truncated");
    if (unsynchronised) {
        Bytes clean;
        clean.reserve(body.size());
        for (std::size_t i = 0; i < body.size(); ++i) {
            clean.push_back(body[i]);
            if (body[i] == 0xff && i + 1 < body.size() && body[i + 1] == 0x00) ++i;
        }
        body = std::move(clean);
    }
    std::size_t at = 0;
    const std::size_t id_size = version == 2 ? 3 : 4;
    const std::size_t frame_header = version == 2 ? 6 : 10;
    if (extended) {
        if (body.size() < 4) throw std::runtime_error("Truncated ID3v2 extended header");
        const auto length = version == 4 ? syncsafe(body.data()) : be32(body.data());
        if (length < 4 || length > body.size()) throw std::runtime_error("Invalid ID3v2 extended header");
        at = length;
    }
    std::size_t frames = 0;
    while (at + frame_header <= body.size()) {
        if (body[at] == 0) break; // padding
        if (++frames > max_frames) throw std::runtime_error("ID3v2 frame budget exceeded");
        const std::string id(reinterpret_cast<const char*>(body.data() + at), id_size);
        const std::uint32_t length = version == 2
            ? (std::uint32_t(body[at + 3]) << 16) | (std::uint32_t(body[at + 4]) << 8) | body[at + 5]
            : version == 4 ? syncsafe(body.data() + at + 4) : be32(body.data() + at + 4);
        const std::size_t payload = at + frame_header;
        if (length > body.size() - payload) throw std::runtime_error("ID3v2 frame exceeds the tag");
        if (id == "PCST") {
            // Apple writes this flag with an empty payload; presence is the value.
            tags.is_podcast = true;
        } else if (length) {
            const auto* data = body.data() + payload;
            if (id == "TXXX" || id == "TXX") {
                const auto parts = described(data, length, data[0]);
                if (!parts.first.empty()) apply_described(tags, parts.first, parts.second);
            } else if (id == "COMM" || id == "COM") {
                if (length > 4) {
                    const auto parts = described(data + 4, length - 4, data[0]);
                    apply_described(tags, parts.first, parts.second);
                }
            } else if (id == "WFED" || id == "WXX") {
                // URL frames are NUL-terminated inside a fixed frame length.
                auto url = latin1(data, length);
                while (!url.empty() && url.back() == '\0') url.pop_back();
                if (!url.empty()) tags.podcast_rss_url = url;
            } else if (id == "APIC" || id == "PIC") {
                read_id3_picture(tags, data, length, version);
            } else if (id == "POPM" || id == "POP") {
                read_id3_popm(tags, data, length);
            } else if (id == "CHAP") {
                // element_id (Latin-1, NUL-terminated) followed by four
                // big-endian fields: start, end, start offset, end offset.
                // The ordinary sub-frames after them carry the chapter title.
                if (const auto* zero = static_cast<const std::uint8_t*>(std::memchr(data, 0, length))) {
                    const auto element = static_cast<std::size_t>(zero - data) + 1;
                    if (element + 16 <= length) {
                        const auto start = be32(data + element);
                        tags.chapters.push_back(
                            {start, chap_title(data + element + 16, length - element - 16, version)});
                    }
                }
            } else if (!id.empty() && id[0] == 'T' && length > 1) {
                if (const auto value = id3_text(data + 1, length - 1, data[0]); !value.empty())
                    apply_text(tags, id, value);
            }
        }
        at = payload + length;
    }
    if (!tags.chapters.empty()) {
        std::stable_sort(tags.chapters.begin(), tags.chapters.end(),
            [](const MediaChapter& left, const MediaChapter& right) { return left.start_ms < right.start_ms; });
        if (!normalize_chapters(tags.chapters)) tags.chapters.clear();
    }
    return tags;
}
struct Box {
    std::uint64_t offset = 0, size = 0, header = 0;
    std::string type;
};
std::optional<Box> box_at(File& file, std::uint64_t offset, std::uint64_t end) {
    if (offset + 8 > end) return std::nullopt;
    const auto bytes = file.read(offset, 16);
    if (bytes.size() < 8) return std::nullopt;
    Box box;
    box.offset = offset;
    box.type.assign(reinterpret_cast<const char*>(bytes.data() + 4), 4);
    std::uint64_t size = be32(bytes.data());
    box.header = 8;
    if (size == 1) {
        if (bytes.size() < 16) return std::nullopt;
        size = (std::uint64_t(be32(bytes.data() + 8)) << 32) | be32(bytes.data() + 12);
        box.header = 16;
    } else if (size == 0) {
        size = end - offset;
    }
    if (size < box.header || size > end - offset) return std::nullopt;
    box.size = size;
    return box;
}
std::optional<Box> find_child(File& file, const Box& parent, std::string_view type) {
    auto offset = parent.offset + parent.header;
    const auto end = parent.offset + parent.size;
    while (offset + 8 <= end) {
        const auto box = box_at(file, offset, end);
        if (!box) return std::nullopt;
        if (box->type == type) return box;
        offset += box->size;
    }
    return std::nullopt;
}
std::uint64_t be64(const std::uint8_t* bytes) {
    return (std::uint64_t(be32(bytes)) << 32) | be32(bytes + 4);
}
// Nero chapters live in moov/udta/chpl. Version 1 counts with a 32-bit value,
// older writers with a single byte; start positions are 100 ns units.
void read_mp4_chapters(File& file, const Box& udta, std::vector<MediaChapter>& chapters) {
    const auto chpl = find_child(file, udta, "chpl");
    if (!chpl) return;
    const auto length = chpl->size - chpl->header;
    if (length < 5 || length > max_tag_bytes) return;
    const auto data = file.read(chpl->offset + chpl->header, static_cast<std::size_t>(length));
    if (data.size() != length) return;
    std::size_t at = 0;
    const auto version = data[at++];
    std::uint64_t count = 0;
    if (version == 1) {
        if (at + 4 > data.size()) return;
        count = be32(data.data() + at);
        at += 4;
    } else {
        count = data[at++];
    }
    if (!count || count > max_chapters) return;
    std::vector<MediaChapter> found;
    found.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t index = 0; index < count; ++index) {
        if (at + 9 > data.size()) return;
        const auto start = be64(data.data() + at) / 10000;
        const auto title_length = static_cast<std::size_t>(data[at + 8]);
        at += 9;
        if (title_length > data.size() - at || start > max_chapter_start_ms) return;
        found.push_back({static_cast<std::uint32_t>(start), detail::decode_text({data.data() + at, title_length}, true)});
        at += title_length;
    }
    if (!normalize_chapters(found)) return;
    chapters = std::move(found);
}
std::string mp4_text(const std::uint8_t* data, std::size_t size, std::uint32_t kind) {
    if (kind == 2) return utf16(data, size, true);
    std::string out(reinterpret_cast<const char*>(data), size);
    while (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}
void apply_mp4(MediaFileTags& tags, const std::string& type, std::uint32_t kind,
    const std::uint8_t* data, std::size_t size) {
    if (type == "trkn" || type == "disk") {
        if (size < 6) return;
        const auto first = (std::uint32_t(data[2]) << 8) | data[3];
        const auto second = (std::uint32_t(data[4]) << 8) | data[5];
        if (type == "trkn") { tags.track_number = first; tags.total_tracks = second; }
        else { tags.disc_number = first; tags.total_discs = second; }
        return;
    }
    if (type == "stik") {
        if (size >= 1) {
            tags.is_audiobook = data[0] == 2;
            tags.is_podcast = data[0] == 21;
            // 6 = music video, 9 = movie, 10 = TV show.
            if (data[0] == 6) tags.video_kind = "music_video";
            else if (data[0] == 9) tags.video_kind = "movie";
            else if (data[0] == 10) tags.video_kind = "tv_show";
        }
        return;
    }
    if (type == "pcst") { tags.is_podcast = true; return; }
    if (type == "covr") {
        // One shared picture for the whole item; the first entry wins. Data
        // types 14 (PNG) and 13 (JPEG) are the only ones iTunes writes.
        if (tags.cover_art.empty() && size) {
            tags.cover_art.assign(data, data + size);
            tags.cover_art_mime = kind == 14 ? "image/png" : "image/jpeg";
        }
        return;
    }
    if (type == "tvsn" || type == "tves") {
        if ((kind == 21 || kind == 22) && size <= sizeof(std::uint32_t)) {
            std::uint32_t value = 0;
            for (std::size_t at = 0; at < size; ++at) value = (value << 8) | data[at];
            (type == "tvsn" ? tags.tv_season : tags.tv_episode) = value;
        }
        return;
    }
    if (kind != 1 && kind != 2) return;
    const auto text = mp4_text(data, size, kind);
    if (text.empty()) return;
    // Adjacent literals keep the 0xA9 prefix from swallowing the following
    // hex-looking letters.
    if (type == "\xa9" "nam") tags.title = text;
    else if (type == "\xa9" "ART") tags.artist = text;
    else if (type == "aART") tags.album_artist = text;
    else if (type == "\xa9" "alb") tags.album = text;
    else if (type == "\xa9" "gen") tags.genre = text;
    else if (type == "\xa9" "wrt") tags.composer = text;
    else if (type == "\xa9" "cmt") tags.comment = text;
    else if (type == "\xa9" "grp") tags.grouping = text;
    else if (type == "\xa9" "day") year_from_text(tags, text);
    else if (type == "desc" || type == "ldes") tags.description = text;
    else if (type == "catg") tags.category = text;
    else if (type == "purl") tags.podcast_rss_url = text;
    else if (type == "tvsh") tags.show_name = text;
    else if (type == "tven") tags.episode_id = text;
    else if (type == "tvnn") tags.network_name = text;
    else if (type == "keyw") tags.keywords = text;
}
MediaFileTags read_mp4_tags(File& file) {
    MediaFileTags tags;
    std::optional<Box> moov;
    for (std::uint64_t offset = 0; offset + 8 <= file.size();) {
        const auto box = box_at(file, offset, file.size());
        if (!box) break;
        if (box->type == "moov") { moov = box; break; }
        offset += box->size;
    }
    if (!moov) throw std::runtime_error("MP4 file has no moov box");
    const auto udta = find_child(file, *moov, "udta");
    if (!udta) return tags;
    read_mp4_chapters(file, *udta, tags.chapters);
    const auto meta = find_child(file, *udta, "meta");
    if (!meta) return tags;
    if (meta->size < meta->header + 4) throw std::runtime_error("Truncated MP4 meta box");
    const Box content{meta->offset + meta->header + 4, meta->size - meta->header - 4, 0, {}};
    const auto ilst = find_child(file, content, "ilst");
    if (!ilst) return tags;
    if (ilst->size > max_tag_bytes) throw std::runtime_error("MP4 metadata exceeds the byte budget");
    std::size_t items = 0;
    for (auto offset = ilst->offset + ilst->header; offset + 8 <= ilst->offset + ilst->size;) {
        const auto item = box_at(file, offset, ilst->offset + ilst->size);
        if (!item) throw std::runtime_error("Invalid MP4 metadata item");
        offset += item->size;
        if (++items > max_frames) throw std::runtime_error("MP4 metadata item budget exceeded");
        const auto data = find_child(file, *item, "data");
        if (!data || data->size < data->header + 8) continue;
        const auto head = file.read(data->offset + data->header, 8);
        if (head.size() < 8) continue;
        const auto kind = be32(head.data()) & 0x00ffffff;
        const auto payload_size = static_cast<std::size_t>(data->size - data->header - 8);
        if (payload_size > max_tag_bytes) throw std::runtime_error("MP4 metadata value exceeds the byte budget");
        const auto payload = file.read(data->offset + data->header + 8, payload_size);
        apply_mp4(tags, item->type, kind, payload.data(), payload.size());
    }
    return tags;
}
} // namespace

MediaFileTags read_media_tags(const std::filesystem::path& file, std::uintmax_t max_bytes) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error)
        throw std::runtime_error("Media file is missing or not a regular file: " + file.string());
    const auto size = std::filesystem::file_size(file, error);
    if (error) throw std::runtime_error("Cannot size media file for tags");
    if (size > max_bytes) throw std::runtime_error("Media file exceeds the byte budget");
    File reader(file);
    std::string lower;
    for (const auto ch : file.extension().string())
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    if (lower == ".mp3") return read_id3(reader);
    if (lower == ".m4a" || lower == ".m4b" || lower == ".m4v" || lower == ".mp4") return read_mp4_tags(reader);
    throw std::runtime_error(
        "Unsupported media format for tags (expected MP3, M4A, M4B, MP4 or M4V)");
}
} // namespace deintunes::ipod
