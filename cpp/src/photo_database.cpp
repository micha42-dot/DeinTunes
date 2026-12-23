// SPDX-License-Identifier: MIT
// Read-only summary of Photos/Photo Database. Reference: sync/photos.py.
#include "deintunes/ipod/photo_database.hpp"
#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace deintunes::ipod {
namespace {
constexpr std::size_t kMhfdHeader = 132;
constexpr std::size_t kHeaderSpan = 16; // magic + header_len + total_len + type
// mhba fixed fields the summary reads: the last is previous_album_id at +60..63.
constexpr std::size_t kMhbaFixed = 64;

std::uint32_t le32(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    // The Photo Database is untrusted device content: a scalar read past the
    // buffer must yield a value, never a read out of bounds (§102).
    if (at > bytes.size() || bytes.size() - at < 4) return 0;
    return static_cast<std::uint32_t>(bytes[at]) | (static_cast<std::uint32_t>(bytes[at + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[at + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[at + 3]) << 24);
}
std::uint16_t le16(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    if (at > bytes.size() || bytes.size() - at < 2) return 0;
    return static_cast<std::uint16_t>(bytes[at] | (bytes[at + 1] << 8));
}
bool magic(const std::vector<std::uint8_t>& bytes, std::size_t at, const char* text) {
    return at + 4 <= bytes.size() && bytes[at] == static_cast<std::uint8_t>(text[0]) &&
           bytes[at + 1] == static_cast<std::uint8_t>(text[1]) &&
           bytes[at + 2] == static_cast<std::uint8_t>(text[2]) &&
           bytes[at + 3] == static_cast<std::uint8_t>(text[3]);
}
[[noreturn]] void fail(std::vector<std::string>& errors, const char* message) {
    errors.emplace_back(message);
    throw std::runtime_error(message);
}
// MHOD body (photos.py:897-904): u32 byte length, u8 encoding (1 = UTF-8,
// 2 = UTF-16LE), seven reserved bytes, then the payload at +12.
std::string mhod_text(const std::vector<std::uint8_t>& bytes, std::size_t offset, std::size_t header_len,
                      std::size_t total_len) {
    if (header_len + 12 > total_len || offset + header_len + 12 > bytes.size()) return {};
    const auto length = le32(bytes, offset + header_len);
    const auto encoding = bytes[offset + header_len + 4];
    const auto start = offset + header_len + 12;
    if (length > total_len || start + length > bytes.size()) return {};
    std::string out;
    if (encoding == 2) {
        for (std::size_t i = 0; i + 1 < length; i += 2) {
            const auto code = le16(bytes, start + i);
            if (code == 0) break;
            if (code < 0x80) out.push_back(static_cast<char>(code));
            else if (code < 0x800) {
                out.push_back(static_cast<char>(0xc0 | (code >> 6)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
            } else {
                out.push_back(static_cast<char>(0xe0 | (code >> 12)));
                out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
                out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
            }
        }
    } else {
        out.assign(reinterpret_cast<const char*>(bytes.data() + start), length);
    }
    return out;
}
} // namespace
PhotoDatabaseSummary read_photo_database(const std::filesystem::path& device_root, std::uintmax_t max_bytes) {
    PhotoDatabaseSummary summary;
    const auto file = device_root / "Photos" / "Photo Database";
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return summary;
    summary.present = true;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > max_bytes) {
        summary.errors.emplace_back("The Photo Database exceeds the read budget");
        return summary;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    {
        std::ifstream input(file, std::ios::binary);
        if (!input) {
            summary.errors.emplace_back("The Photo Database could not be read");
            return summary;
        }
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (input.gcount() != static_cast<std::streamsize>(bytes.size())) {
            summary.errors.emplace_back("The Photo Database could not be read completely");
            return summary;
        }
    }
    try {
        if (bytes.size() < kMhfdHeader || !magic(bytes, 0, "mhfd"))
            fail(summary.errors, "The Photo Database is malformed or incomplete");
        const auto header_len = le32(bytes, 4);
        const auto total_len = le32(bytes, 8);
        if (header_len < kMhfdHeader || header_len > total_len || total_len > bytes.size())
            fail(summary.errors, "The Photo Database has invalid size fields");
        // mhfd header: unknown2 at +16, next image id at +28 (photos.py:1401).
        summary.model.mhfd_unknown2 = le32(bytes, 16);
        summary.model.next_image_id = le32(bytes, 28);
        for (std::size_t offset = header_len; offset + kHeaderSpan <= total_len;) {
            if (!magic(bytes, offset, "mhsd"))
                fail(summary.errors, "The Photo Database contains an invalid dataset");
            const auto dataset_header = le32(bytes, offset + 4);
            const auto dataset_total = le32(bytes, offset + 8);
            const auto dataset_type = le32(bytes, offset + 12);
            if (dataset_header < kHeaderSpan || dataset_header > dataset_total ||
                offset + dataset_total > total_len)
                fail(summary.errors, "The Photo Database contains invalid dataset sizes");
            const auto child = offset + dataset_header;
            if (dataset_type == 1) {
                if (!magic(bytes, child, "mhli")) fail(summary.errors, "The type-1 dataset is invalid");
                const auto list_header = le32(bytes, child + 4);
                const auto count = le32(bytes, child + 8);
                for (std::size_t at = child + list_header; summary.photos.size() < count;) {
                    if (!magic(bytes, at, "mhii") || at + 52 > bytes.size()) break;
                    const auto item_total = le32(bytes, at + 8);
                    if (item_total < kHeaderSpan || at + item_total > bytes.size()) break;
                    PhotoEntry entry;
                    entry.image_id = le32(bytes, at + 16);
                    entry.original_size = le32(bytes, at + 48);
                    // Thumbnails: mhod(2) -> mhni -> mhod(3) shard name.
                    for (std::size_t mhod_at = at + le32(bytes, at + 4);
                         mhod_at + 12 <= at + item_total;) {
                        const auto child_total = le32(bytes, mhod_at + 8);
                        if (child_total < 12 || mhod_at + child_total > at + item_total) break;
                        const auto block = mhod_at + le32(bytes, mhod_at + 4);
                        if (magic(bytes, mhod_at, "mhod") && block + 76 <= bytes.size() &&
                            magic(bytes, block, "mhni")) {
                            const auto mhod_type = le16(bytes, mhod_at + 12);
                            const auto format_id = static_cast<std::int32_t>(le32(bytes, block + 16));
                            if (mhod_type == 5 && format_id == 1) {
                                // The full-resolution block names the picture file.
                                entry.full_res_size = le32(bytes, block + 24);
                                for (std::size_t path = block + le32(bytes, block + 4);
                                     path + 12 <= mhod_at + child_total;) {
                                    const auto path_total = le32(bytes, path + 8);
                                    if (path_total < 12 || path + path_total > mhod_at + child_total) break;
                                    if (magic(bytes, path, "mhod") && le16(bytes, path + 12) == 3) {
                                        auto stored = mhod_text(bytes, path, le32(bytes, path + 4), path_total);
                                        if (!stored.empty() && stored.front() == ':') stored.erase(stored.begin());
                                        std::replace(stored.begin(), stored.end(), ':', '/');
                                        entry.full_res_path = std::move(stored);
                                        break;
                                    }
                                    path += path_total;
                                }
                            } else if (mhod_type == 2) {
                                PhotoThumbRecord thumb;
                                thumb.format_id = format_id;
                                thumb.offset = static_cast<std::int32_t>(le32(bytes, block + 20));
                                thumb.size = le32(bytes, block + 24);
                                thumb.vpad = static_cast<std::int16_t>(le16(bytes, block + 28));
                                thumb.hpad = static_cast<std::int16_t>(le16(bytes, block + 30));
                                thumb.height = le16(bytes, block + 32);
                                thumb.width = le16(bytes, block + 34);
                                thumb.filename = "F" + std::to_string(thumb.format_id) + "_1.ithmb";
                                if (thumb.format_id > 1) entry.thumbs.push_back(std::move(thumb));
                            }
                        }
                        mhod_at += child_total;
                    }
                    PhotoRecord record;
                    record.image_id = entry.image_id;
                    record.original_size = entry.original_size;
                    record.full_res_size = entry.full_res_size;
                    record.created_at = le32(bytes, at + 40);
                    record.digitized_at = le32(bytes, at + 44);
                    record.full_res_path = entry.full_res_path;
                    record.thumbs = entry.thumbs;
                    summary.model.photos.push_back(std::move(record));
                    summary.photos.push_back(std::move(entry));
                    at += item_total;
                }
            } else if (dataset_type == 2) {
                if (!magic(bytes, child, "mhla")) fail(summary.errors, "The type-2 dataset is invalid");
                const auto list_header = le32(bytes, child + 4);
                const auto count = le32(bytes, child + 8);
                for (std::size_t at = child + list_header; summary.albums.size() < count;) {
                    // mhba: the fixed part the summary reads reaches +63, so a
                    // record shorter than that must end the list, not the buffer.
                    if (!magic(bytes, at, "mhba") || at + kMhbaFixed > bytes.size()) break;
                    const auto album_header = le32(bytes, at + 4);
                    const auto album_total = le32(bytes, at + 8);
                    if (album_total < kMhbaFixed || at + album_total > bytes.size()) break;
                    PhotoAlbumEntry album;
                    album.album_id = le32(bytes, at + 20);
                    album.album_type = bytes[at + 30];
                    for (std::size_t member = at + album_header; member + 12 <= at + album_total;) {
                        const auto member_total = le32(bytes, member + 8);
                        if (member_total < 12 || member + member_total > at + album_total) break;
                        if (magic(bytes, member, "mhia") && member + 20 <= bytes.size())
                            album.members.push_back(le32(bytes, member + 16));
                        else if (magic(bytes, member, "mhod") && member + 14 <= bytes.size() &&
                                 le16(bytes, member + 12) == 1)
                            album.name = mhod_text(bytes, member, le32(bytes, member + 4), member_total);
                        member += member_total;
                    }
                    summary.albums.push_back(std::move(album));
                    PhotoAlbumRecord record;
                    record.album_id = summary.albums.back().album_id;
                    record.name = summary.albums.back().name;
                    record.album_type = summary.albums.back().album_type;
                    record.members = summary.albums.back().members;
                    record.playmusic = bytes[at + 31];
                    record.repeat = bytes[at + 32];
                    record.random = bytes[at + 33];
                    record.show_title = bytes[at + 34];
                    record.transition_direction = bytes[at + 35];
                    record.slide_duration = le32(bytes, at + 36);
                    record.transition_duration = le32(bytes, at + 40);
                    record.song_id = static_cast<std::uint64_t>(le32(bytes, at + 52)) |
                                     (static_cast<std::uint64_t>(le32(bytes, at + 56)) << 32);
                    record.previous_album_id = le32(bytes, at + 60);
                    summary.model.albums.push_back(std::move(record));
                    at += album_total;
                }
            } else if (dataset_type == 3) {
                if (!magic(bytes, child, "mhlf")) fail(summary.errors, "The type-3 dataset is invalid");
                // mhlf -> mhif: format id at +16, payload size at +20.
                const auto list_header = le32(bytes, child + 4);
                const auto count = le32(bytes, child + 8);
                const auto formats_end = std::min(offset + dataset_total, bytes.size());
                for (std::size_t at = child + list_header; at + 24 <= formats_end;) {
                    if (!magic(bytes, at, "mhif")) break;
                    const auto format_total = le32(bytes, at + 8);
                    if (format_total < 24 || format_total > formats_end - at) break;
                    summary.model.format_sizes.emplace_back(
                        static_cast<std::int32_t>(le32(bytes, at + 16)), le32(bytes, at + 20));
                    at += format_total;
                }
                (void)count;
            } else {
                fail(summary.errors, "The Photo Database contains an unsupported dataset type");
            }
            offset += dataset_total;
        }
        summary.valid = true;
    } catch (const std::runtime_error&) {
        summary.valid = false;
        summary.photos.clear();
        summary.albums.clear();
    }
    return summary;
}

// ── writer (photos.py:1222-1414) ──────────────────────────────────────────
namespace {
using Bytes = std::vector<std::uint8_t>;
constexpr std::size_t kMhsdHeader = 96;
constexpr std::size_t kMhliHeader = 92;
constexpr std::size_t kMhlaHeader = 92;
constexpr std::size_t kMhlfHeader = 92;
constexpr std::size_t kMhiiHeader = 152;
constexpr std::size_t kMhodHeader = 24;
constexpr std::size_t kMhniHeader = 76;
constexpr std::size_t kMhifHeader = 124;
constexpr std::size_t kMhbaHeader = 148;
constexpr std::size_t kMhiaHeader = 40;
constexpr std::size_t kBasenameMax = 180;

void put32(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
void put64(Bytes& bytes, std::size_t at, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
void put16(Bytes& bytes, std::size_t at, std::uint16_t value) {
    bytes[at] = static_cast<std::uint8_t>(value);
    bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
}
// magic, header length and total length; the caller sets the type fields.
Bytes record(const char* type, std::size_t header, const Bytes& children) {
    Bytes out(header, 0);
    for (std::size_t i = 0; i < 4; ++i) out[i] = static_cast<std::uint8_t>(type[i]);
    put32(out, 4, static_cast<std::uint32_t>(header));
    put32(out, 8, static_cast<std::uint32_t>(header + children.size()));
    out.insert(out.end(), children.begin(), children.end());
    return out;
}
// mhli/mhla/mhlf carry the child count at +8 instead of the total length.
Bytes list_record(const char* type, std::size_t header, std::uint32_t count, const Bytes& children) {
    Bytes out(header, 0);
    for (std::size_t i = 0; i < 4; ++i) out[i] = static_cast<std::uint8_t>(type[i]);
    put32(out, 4, static_cast<std::uint32_t>(header));
    put32(out, 8, count);
    out.insert(out.end(), children.begin(), children.end());
    return out;
}
// Python's str.encode("utf-16-le"), including surrogate pairs.
Bytes utf16le(const std::string& value) {
    Bytes out;
    for (std::size_t i = 0; i < value.size();) {
        const auto lead = static_cast<unsigned char>(value[i]);
        std::uint32_t code = lead;
        std::size_t length = 1;
        if (lead >= 0xF0) { code = lead & 0x07u; length = 4; }
        else if (lead >= 0xE0) { code = lead & 0x0Fu; length = 3; }
        else if (lead >= 0xC0) { code = lead & 0x1Fu; length = 2; }
        for (std::size_t k = 1; k < length && i + k < value.size(); ++k)
            code = (code << 6) | (static_cast<unsigned char>(value[i + k]) & 0x3Fu);
        i += length;
        if (code > 0xFFFF) {
            const auto rest = code - 0x10000;
            const auto high = static_cast<std::uint16_t>(0xD800 + (rest >> 10));
            const auto low = static_cast<std::uint16_t>(0xDC00 + (rest & 0x3FF));
            out.push_back(static_cast<std::uint8_t>(high));
            out.push_back(static_cast<std::uint8_t>(high >> 8));
            out.push_back(static_cast<std::uint8_t>(low));
            out.push_back(static_cast<std::uint8_t>(low >> 8));
        } else {
            out.push_back(static_cast<std::uint8_t>(code));
            out.push_back(static_cast<std::uint8_t>(code >> 8));
        }
    }
    return out;
}
// photos.py:1222-1238: type 3 stores UTF-16LE, everything else UTF-8.
Bytes mhod_string(std::uint16_t type, const std::string& value) {
    const Bytes encoded = type == 3 ? utf16le(value) : Bytes(value.begin(), value.end());
    const auto padding = (4 - (encoded.size() % 4)) % 4;
    Bytes body(12, 0);
    put32(body, 0, static_cast<std::uint32_t>(encoded.size()));
    body[4] = type == 3 ? 2 : 1;
    body.insert(body.end(), encoded.begin(), encoded.end());
    body.resize(body.size() + padding, 0);
    auto out = record("mhod", kMhodHeader, body);
    put16(out, 12, type);
    out[15] = static_cast<std::uint8_t>(padding);
    return out;
}
// photos.py:1260-1266: an MHOD that only wraps another record.
Bytes mhod_container(std::uint16_t type, const Bytes& child) {
    auto out = record("mhod", kMhodHeader, child);
    put16(out, 12, type);
    return out;
}
std::string five_digit(std::uint32_t value) {
    auto text = std::to_string(value);
    while (text.size() < 5) text.insert(text.begin(), '0');
    return text;
}
bool is_basename_character(char value) {
    return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z') ||
           (value >= '0' && value <= '9') || value == '.' || value == '_' || value == '-';
}
} // namespace

namespace {
// photos.py:1241-1257.
Bytes mhni(std::int32_t format_id, std::int32_t offset, std::uint16_t width, std::uint16_t height,
           std::uint32_t size, std::int16_t hpad, std::int16_t vpad, const std::string& storage_path) {
    auto out = record("mhni", kMhniHeader, mhod_string(3, photo_db_path_string(storage_path)));
    put32(out, 12, 1);
    put32(out, 16, static_cast<std::uint32_t>(format_id));
    put32(out, 20, static_cast<std::uint32_t>(offset));
    put32(out, 24, size);
    put16(out, 28, static_cast<std::uint16_t>(vpad));
    put16(out, 30, static_cast<std::uint16_t>(hpad));
    put16(out, 32, height);
    put16(out, 34, width);
    put32(out, 40, size);
    return out;
}
// photos.py:1328-1334.
Bytes mhia(std::uint32_t image_id) {
    auto out = record("mhia", kMhiaHeader, {});
    put32(out, 16, image_id);
    return out;
}
// photos.py:1337-1359.
Bytes mhba(const PhotoAlbumRecord& album) {
    Bytes children = mhod_string(1, album.name);
    for (const auto member : album.members) {
        const auto child = mhia(member);
        children.insert(children.end(), child.begin(), child.end());
    }
    auto out = record("mhba", kMhbaHeader, children);
    put32(out, 12, 1);
    put32(out, 16, static_cast<std::uint32_t>(album.members.size()));
    put32(out, 20, album.album_id);
    put16(out, 28, 0);
    out[30] = album.album_type;
    out[31] = album.playmusic;
    out[32] = album.repeat;
    out[33] = album.random;
    out[34] = album.show_title;
    out[35] = album.transition_direction;
    put32(out, 36, album.slide_duration);
    put32(out, 40, album.transition_duration);
    put64(out, 52, album.song_id);
    put32(out, 60, album.previous_album_id);
    return out;
}
// photos.py:1371-1379.
Bytes mhif(std::int32_t format_id, std::uint32_t image_size) {
    auto out = record("mhif", kMhifHeader, {});
    put32(out, 12, 0);
    put32(out, 16, static_cast<std::uint32_t>(format_id));
    put32(out, 20, image_size);
    return out;
}
// photos.py:471-475.
std::string sanitize_basename(const std::string& name, const std::string& fallback) {
    const auto strip = [](std::string text) {
        while (!text.empty() && (text.front() == '.' || text.front() == '_')) text.erase(text.begin());
        while (!text.empty() && (text.back() == '.' || text.back() == '_')) text.pop_back();
        return text;
    };
    auto stem = name;
    const auto separator = stem.find_last_of("/\\");
    if (separator != std::string::npos) stem.erase(0, separator + 1);
    const auto dot = stem.find_last_of('.');
    if (dot != std::string::npos && dot > 0) stem.erase(dot);
    if (stem.empty()) stem = fallback;
    std::string cleaned;
    for (const char value : stem) {
        if (is_basename_character(value)) cleaned.push_back(value);
        else if (cleaned.empty() || cleaned.back() != '_') cleaned.push_back('_');
    }
    cleaned = strip(std::move(cleaned));
    if (cleaned.size() > kBasenameMax) cleaned.resize(kBasenameMax);
    cleaned = strip(std::move(cleaned));
    if (!cleaned.empty()) return cleaned;
    auto alternative = fallback;
    if (alternative.size() > kBasenameMax) alternative.resize(kBasenameMax);
    return alternative;
}
} // namespace

std::string photo_db_path_string(const std::string& relative_path) {
    // photos.py:483-484: ":" + the path parts joined by ":".
    std::string out = ":";
    for (const char value : relative_path) out.push_back(value == '/' || value == '\\' ? ':' : value);
    return out;
}

std::string photo_full_res_path(const PhotoRecord& photo) {
    // photos.py:531-533 with the basename rules of _sanitize_photo_basename.
    const auto basename = sanitize_basename(photo.display_name, "photo" + five_digit(photo.image_id));
    return "Full Resolution/iOpenPod/" + basename + "_" + five_digit(photo.image_id) + ".jpg";
}

std::vector<std::uint8_t> build_photo_database(
    const std::vector<PhotoRecord>& photos, const std::vector<PhotoAlbumRecord>& albums,
    const std::vector<std::pair<std::int32_t, std::uint32_t>>& format_sizes,
    std::uint32_t next_image_id, std::uint32_t mhfd_unknown2) {
    // photos.py:1269-1325: one mhii per photo with an mhod(5) full-resolution
    // mhni and one mhod(2) per thumbnail in ascending format order.
    const auto mhii = [](const PhotoRecord& photo) {
        const auto full_res_path =
            photo.full_res_path.empty() ? photo_full_res_path(photo) : photo.full_res_path;
        const auto full_res_size = photo.full_res_size != 0 ? photo.full_res_size : photo.original_size;
        Bytes children = mhod_container(5, mhni(1, 0, 0, 0, full_res_size, 0, 0, full_res_path));
        auto thumbs = photo.thumbs;
        std::sort(thumbs.begin(), thumbs.end(),
                  [](const PhotoThumbRecord& left, const PhotoThumbRecord& right) {
                      return left.format_id < right.format_id;
                  });
        for (const auto& thumb : thumbs) {
            const auto name = thumb.filename.empty()
                                  ? "F" + std::to_string(thumb.format_id) + "_1.ithmb"
                                  : thumb.filename;
            const auto wrapper = mhod_container(
                2, mhni(thumb.format_id, thumb.offset, thumb.width, thumb.height, thumb.size, thumb.hpad,
                        thumb.vpad, "Thumbs/" + name));
            children.insert(children.end(), wrapper.begin(), wrapper.end());
        }
        auto out = record("mhii", kMhiiHeader, children);
        put32(out, 12, static_cast<std::uint32_t>(1 + thumbs.size()));
        put32(out, 16, photo.image_id);
        put32(out, 40, photo.created_at);
        put32(out, 44, photo.digitized_at);
        put32(out, 48, photo.original_size);
        return out;
    };
    Bytes photo_children;
    for (const auto& photo : photos) {
        const auto item = mhii(photo);
        photo_children.insert(photo_children.end(), item.begin(), item.end());
    }
    const auto photo_list = list_record("mhli", kMhliHeader, static_cast<std::uint32_t>(photos.size()),
                                        photo_children);
    Bytes album_children;
    for (const auto& album : albums) {
        const auto item = mhba(album);
        album_children.insert(album_children.end(), item.begin(), item.end());
    }
    const auto album_list = list_record("mhla", kMhlaHeader, static_cast<std::uint32_t>(albums.size()),
                                        album_children);
    auto sizes = format_sizes;
    std::sort(sizes.begin(), sizes.end(),
              [](const auto& left, const auto& right) { return left.first < right.first; });
    Bytes format_children;
    for (const auto& [format_id, image_size] : sizes) {
        const auto item = mhif(format_id, image_size);
        format_children.insert(format_children.end(), item.begin(), item.end());
    }
    const auto format_list = list_record("mhlf", kMhlfHeader, static_cast<std::uint32_t>(sizes.size()),
                                         format_children);
    const auto dataset = [](std::uint32_t type, const Bytes& child) {
        auto out = record("mhsd", kMhsdHeader, child);
        put32(out, 12, type);
        return out;
    };
    Bytes datasets;
    for (const auto& part : {dataset(1, photo_list), dataset(2, album_list), dataset(3, format_list)}) {
        datasets.insert(datasets.end(), part.begin(), part.end());
    }
    // photos.py:1401-1414.
    auto out = record("mhfd", kMhfdHeader, datasets);
    put32(out, 12, 0);
    put32(out, 16, mhfd_unknown2);
    put32(out, 20, 3);
    put32(out, 24, 0);
    put32(out, 28, next_image_id);
    put32(out, 48, 2);
    put32(out, 52, 0);
    return out;
}

std::optional<PhotoDatabaseModel> read_photo_model(const std::filesystem::path& device_root) {
    // The reader already collects the writer's structs while parsing.
    const auto summary = read_photo_database(device_root);
    if (!summary.valid) return std::nullopt;
    return summary.model;
}

std::vector<std::uint8_t> serialize_photo_model(const PhotoDatabaseModel& model) {
    // photos.py:merge_photo_sync_plan rebuilds through the same writers.
    return build_photo_database(model.photos, model.albums, model.format_sizes, model.next_image_id,
                                model.mhfd_unknown2);
}

namespace {

// Album names are compared and stored trimmed (photoBrowser.py:1836-1839).
std::string trimmed(const std::string& value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return {};
    const auto end = value.find_last_not_of(" \t\r\n");
    return value.substr(begin, end - begin + 1);
}

PhotoAlbumRecord* find_album(PhotoDatabaseModel& model, const std::string& name) {
    for (auto& album : model.albums)
        if (album.name == name) return &album;
    return nullptr;
}

bool has_photo(const PhotoDatabaseModel& model, std::uint32_t image_id) {
    for (const auto& photo : model.photos)
        if (photo.image_id == image_id) return true;
    return false;
}

} // namespace

bool create_photo_album(PhotoDatabaseModel& model, const std::string& name) {
    const auto cleaned = trimmed(name);
    // _MASTER_ALBUM_NAME belongs to the device, empty names make no sense.
    if (cleaned.empty() || cleaned == "Photo Library") return false;
    if (find_album(model, cleaned) != nullptr) return false;
    PhotoAlbumRecord album;
    std::uint32_t highest = 99; // _MIN_PHOTO_ID - 1
    for (const auto& existing : model.albums) highest = std::max(highest, existing.album_id);
    album.album_id = highest + 1;
    album.name = cleaned;
    album.album_type = 2; // _DEFAULT_NON_MASTER_ALBUM_TYPE
    model.albums.push_back(std::move(album));
    return true;
}

bool add_photo_to_album(PhotoDatabaseModel& model, std::uint32_t image_id, const std::string& album) {
    auto* target = find_album(model, trimmed(album));
    if (target == nullptr || !has_photo(model, image_id)) return false;
    if (std::find(target->members.begin(), target->members.end(), image_id) != target->members.end())
        return true; // already a member: nothing to do
    target->members.push_back(image_id);
    return true;
}

bool remove_photo_from_album(PhotoDatabaseModel& model, std::uint32_t image_id, const std::string& album) {
    auto* target = find_album(model, trimmed(album));
    if (target == nullptr) return false;
    const auto before = target->members.size();
    target->members.erase(std::remove(target->members.begin(), target->members.end(), image_id),
                          target->members.end());
    // The picture file and the photo record stay untouched.
    return target->members.size() != before;
}

bool remove_photo(PhotoDatabaseModel& model, std::uint32_t image_id) {
    // photoBrowser.py:287-303: the record leaves the database and every album
    // drops the membership; nothing else in the model changes.
    const auto before = model.photos.size();
    model.photos.erase(std::remove_if(model.photos.begin(), model.photos.end(),
                                      [image_id](const PhotoRecord& photo) {
                                          return photo.image_id == image_id;
                                      }),
                       model.photos.end());
    if (model.photos.size() == before) return false;
    for (auto& album : model.albums)
        album.members.erase(std::remove(album.members.begin(), album.members.end(), image_id),
                            album.members.end());
    return true;
}

bool add_photo(PhotoDatabaseModel& model, PhotoRecord record) {
    // photoBrowser.py:287-303 in reverse: a new record joins the database and
    // every master album. An id that is already taken stays untouched.
    if (record.image_id == 0) return false;
    if (has_photo(model, record.image_id)) return false;
    const auto image_id = record.image_id;
    model.photos.push_back(std::move(record));
    for (auto& album : model.albums)
        if (album.album_type == 1 &&
            std::find(album.members.begin(), album.members.end(), image_id) == album.members.end())
            album.members.push_back(image_id);
    return true;
}

std::vector<std::string> available_album_targets(const PhotoDatabaseModel& model, std::uint32_t image_id) {
    std::vector<std::string> names;
    for (const auto& album : model.albums) {
        // The master album always holds every photo; only real albums can grow.
        if (album.album_type == 1 || album.name.empty()) continue;
        if (std::find(album.members.begin(), album.members.end(), image_id) != album.members.end()) continue;
        names.push_back(album.name);
    }
    return names;
}

PhotoCommitResult commit_photo_model(const std::filesystem::path& device_root,
                                     const PhotoDatabaseModel& model) {
    // photos.py:_commit_photo_metadata replaces the file durably and keeps a
    // backup of the previous state next to it.
    const auto directory = device_root / "Photos";
    const auto target = directory / "Photo Database";
    const auto backup = directory / "Photo Database.backup";
    std::error_code error;
    if (std::filesystem::is_symlink(directory, error))
        throw std::runtime_error("Photos must not be a link");
    error.clear();
    if (std::filesystem::is_symlink(target, error))
        throw std::runtime_error("Photo Database must not be a link");
    error.clear();
    std::filesystem::create_directories(directory, error);
    if (error) throw std::runtime_error("Cannot create the Photos directory");
    PhotoCommitResult result;
    if (std::filesystem::is_regular_file(target, error)) {
        std::filesystem::copy_file(target, backup, std::filesystem::copy_options::overwrite_existing, error);
        if (error) throw std::runtime_error("Cannot back up the Photo Database");
        result.backup = backup;
    }
    const auto bytes = serialize_photo_model(model);
    const auto temporary = directory / "Photo Database.deintunes-tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) throw std::runtime_error("Cannot create the Photo Database temp file");
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) throw std::runtime_error("Cannot write the Photo Database temp file");
    }
    error.clear();
    std::filesystem::rename(temporary, target, error);
    if (error) {
        // A filesystem without replacing rename: rewrite in place.
        std::filesystem::remove(target, error);
        error.clear();
        std::filesystem::rename(temporary, target, error);
        if (error) {
            std::filesystem::remove(temporary, error);
            throw std::runtime_error("Cannot replace the Photo Database");
        }
    }
    result.bytes = bytes.size();
    return result;
}

} // namespace deintunes::ipod
