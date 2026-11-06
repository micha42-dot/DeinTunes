// SPDX-License-Identifier: MIT
#include "file_tags.hpp"
#include <array>
#include <optional>
#include <set>
#include <string_view>

namespace deintunes::desktop::qt {
namespace {

constexpr std::size_t k_tag_header = 10;
constexpr std::size_t k_frame_header = 10;
// Padding keeps a small edit from rewriting the whole file next time.
constexpr std::size_t k_padding = 1024;

// The frames this writer owns: they are replaced, never kept.
bool is_owned_frame(std::string_view id) {
    static const std::set<std::string_view> owned = {
        "TIT2", "TPE1", "TALB", "TPE2", "TCON", "TCOM", "TYER", "TDRC",
        "TRCK", "TPOS", "COMM",
    };
    return owned.count(id) != 0;
}

std::uint32_t read_syncsafe(std::span<const std::uint8_t> bytes, std::size_t at) {
    return (static_cast<std::uint32_t>(bytes[at] & 0x7F) << 21) |
           (static_cast<std::uint32_t>(bytes[at + 1] & 0x7F) << 14) |
           (static_cast<std::uint32_t>(bytes[at + 2] & 0x7F) << 7) |
           (static_cast<std::uint32_t>(bytes[at + 3] & 0x7F));
}

std::uint32_t read_u32(std::span<const std::uint8_t> bytes, std::size_t at) {
    return static_cast<std::uint32_t>(bytes[at]) |
           (static_cast<std::uint32_t>(bytes[at + 1]) << 8) |
           (static_cast<std::uint32_t>(bytes[at + 2]) << 16) |
           (static_cast<std::uint32_t>(bytes[at + 3]) << 24);
}

std::array<std::uint8_t, 4> as_syncsafe(std::uint32_t value) {
    return {static_cast<std::uint8_t>((value >> 21) & 0x7F),
            static_cast<std::uint8_t>((value >> 14) & 0x7F),
            static_cast<std::uint8_t>((value >> 7) & 0x7F),
            static_cast<std::uint8_t>(value & 0x7F)};
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index)
        out.push_back(static_cast<std::uint8_t>(value >> (index * 8)));
}

// UTF-16LE behind a byte order mark: encoding byte 1 of ID3v2.3, which every
// iPod-era player reads.
std::vector<std::uint8_t> utf16_payload(const QString& text) {
    std::vector<std::uint8_t> out;
    if (text.isEmpty()) return out;
    out.push_back(0xFF);
    out.push_back(0xFE);
    for (const auto unit : text) {
        const auto value = static_cast<std::uint32_t>(unit.unicode());
        out.push_back(static_cast<std::uint8_t>(value & 0xFF));
        out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    }
    return out;
}

struct Frame {
    std::string id;
    std::vector<std::uint8_t> payload; // without the ten-byte frame header
};

struct ParsedTag {
    std::size_t total = 0; // header plus body; 0 when the file carries no tag
    std::vector<Frame> frames;
    // An ID3v2.2 or unsynchronised body is kept untouched instead of dropping
    // frames the port cannot read.
    bool unsupported = false;
};

bool is_frame_id(std::string_view id) {
    if (id.size() != 4) return false;
    for (const auto character : id)
        if (!((character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9')))
            return false;
    return true;
}

ParsedTag parse_tag(std::span<const std::uint8_t> file) {
    ParsedTag parsed;
    if (file.size() < k_tag_header) return parsed;
    if (file[0] != 'I' || file[1] != 'D' || file[2] != '3') return parsed;
    const auto version = file[3];
    const auto flags = file[5];
    const auto body = read_syncsafe(file, 6);
    const auto total = k_tag_header + static_cast<std::size_t>(body);
    if (total > file.size()) return parsed; // a broken size reads like no tag
    parsed.total = total;
    if (version < 3 || (flags & 0x80) != 0 || (flags & 0x40) != 0) {
        parsed.unsupported = true;
        return parsed;
    }

    std::size_t at = k_tag_header;
    while (at + k_frame_header <= total) {
        const auto id = std::string(reinterpret_cast<const char*>(file.data() + at), 4);
        if (id[0] == '\0') break; // padding follows
        if (!is_frame_id(id)) break;
        const auto size = version >= 4 ? read_syncsafe(file, at + 4) : read_u32(file, at + 4);
        if (size == 0 || at + k_frame_header + size > total) break;
        Frame frame;
        frame.id = id;
        frame.payload.assign(file.begin() + static_cast<std::ptrdiff_t>(at + k_frame_header),
                             file.begin() +
                                 static_cast<std::ptrdiff_t>(at + k_frame_header + size));
        parsed.frames.push_back(std::move(frame));
        at += k_frame_header + size;
    }
    return parsed;
}
QString counter_text(std::uint32_t number, std::uint32_t total) {
    if (number == 0) return {};
    if (total == 0) return QString::number(number);
    return QStringLiteral("%1/%2").arg(number).arg(total);
}

QString decode_payload(const std::vector<std::uint8_t>& payload) {
    if (payload.empty()) return {};
    const auto encoding = payload[0];
    const auto* body = payload.data() + 1;
    const auto size = payload.size() - 1;
    QString text;
    if (encoding == 0) {
        text = QString::fromLatin1(reinterpret_cast<const char*>(body), static_cast<int>(size));
    } else if (encoding == 3) {
        text = QString::fromUtf8(reinterpret_cast<const char*>(body), static_cast<int>(size));
    } else {
        std::size_t at = 0;
        bool little_endian = encoding == 1;
        if (encoding == 1 && size >= 2 && body[0] == 0xFF && body[1] == 0xFE) {
            at = 2;
        } else if (encoding == 1 && size >= 2 && body[0] == 0xFE && body[1] == 0xFF) {
            at = 2;
            little_endian = false;
        }
        for (; at + 1 < size; at += 2) {
            const auto unit = little_endian
                                  ? static_cast<char16_t>(body[at] | (body[at + 1] << 8))
                                  : static_cast<char16_t>((body[at] << 8) | body[at + 1]);
            text.append(QChar(unit));
        }
    }
    while (!text.isEmpty() && text.back() == QChar(u'\0')) text.chop(1);
    return text;
}

void append_frame(std::vector<std::uint8_t>& out, const Frame& frame) {
    for (const auto character : frame.id) out.push_back(static_cast<std::uint8_t>(character));
    append_u32(out, static_cast<std::uint32_t>(frame.payload.size()));
    out.push_back(0); // flags
    out.push_back(0);
    out.insert(out.end(), frame.payload.begin(), frame.payload.end());
}

// ── MP4 ────────────────────────────────────────────────────────────────────
// An MP4 file is a tree of atoms: [size u32][type 4 bytes][payload], where the
// size includes the eight header bytes. The metadata lives in
// moov/udta/meta/ilst, and `meta` carries four bytes of version/flags before
// its children.

struct Mp4Atom {
    std::string type;
    std::size_t offset = 0;
    std::size_t size = 0; // including the header
};

void append_be32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        out.push_back(static_cast<std::uint8_t>(value >> shift));
}

std::uint32_t read_be32(std::span<const std::uint8_t> bytes, std::size_t at) {
    return (static_cast<std::uint32_t>(bytes[at]) << 24) |
           (static_cast<std::uint32_t>(bytes[at + 1]) << 16) |
           (static_cast<std::uint32_t>(bytes[at + 2]) << 8) |
           static_cast<std::uint32_t>(bytes[at + 3]);
}

// The children between `begin` and `end`, stopping at the first atom that does
// not fit or that uses a 64-bit size the port does not rewrite.
std::vector<Mp4Atom> mp4_children(std::span<const std::uint8_t> bytes, std::size_t begin,
                                  std::size_t end) {
    std::vector<Mp4Atom> result;
    std::size_t at = begin;
    while (at + 8 <= end) {
        const auto size = read_be32(bytes, at);
        if (size < 8 || size == 1 || at + size > end) break;
        Mp4Atom atom;
        atom.type.assign(reinterpret_cast<const char*>(bytes.data() + at + 4), 4);
        atom.offset = at;
        atom.size = size;
        result.push_back(atom);
        at += size;
    }
    return result;
}

std::optional<Mp4Atom> mp4_find(const std::vector<Mp4Atom>& atoms, std::string_view type) {
    for (const auto& atom : atoms)
        if (atom.type == type) return atom;
    return std::nullopt;
}

// ©nam and friends: the first byte is 0xA9, which is a single byte in an atom.
std::string mp4_at_name(const char* rest) {
    std::string name(1, static_cast<char>(0xA9));
    name.append(rest);
    return name;
}

std::vector<std::uint8_t> mp4_atom(const std::string& type,
                                   const std::vector<std::uint8_t>& payload) {
    std::vector<std::uint8_t> out;
    append_be32(out, static_cast<std::uint32_t>(8 + payload.size()));
    out.insert(out.end(), type.begin(), type.begin() + 4);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

void append_atom(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& atom) {
    out.insert(out.end(), atom.begin(), atom.end());
}

// A `data` atom: four bytes of type flags, four bytes of locale, then the value.
std::vector<std::uint8_t> mp4_data_text(const QString& text) {
    std::vector<std::uint8_t> payload;
    append_be32(payload, 1); // UTF-8
    append_be32(payload, 0); // locale
    const auto utf8 = text.toUtf8();
    payload.insert(payload.end(), utf8.begin(), utf8.end());
    return mp4_atom("data", payload);
}

std::vector<std::uint8_t> mp4_data_pair(std::uint32_t number, std::uint32_t total,
                                        bool track) {
    std::vector<std::uint8_t> payload;
    append_be32(payload, 0); // binary
    append_be32(payload, 0); // locale
    payload.push_back(0);
    payload.push_back(0);
    payload.push_back(static_cast<std::uint8_t>(number >> 8));
    payload.push_back(static_cast<std::uint8_t>(number & 0xFF));
    payload.push_back(static_cast<std::uint8_t>(total >> 8));
    payload.push_back(static_cast<std::uint8_t>(total & 0xFF));
    if (track) {
        payload.push_back(0);
        payload.push_back(0);
    }
    return mp4_atom("data", payload);
}

// The handler an `meta` container needs when the port has to create it.
std::vector<std::uint8_t> mp4_handler() {
    std::vector<std::uint8_t> payload;
    append_be32(payload, 0); // version and flags
    append_be32(payload, 0); // predefined
    for (const char letter : std::string_view("mdir")) payload.push_back(letter);
    for (const char letter : std::string_view("appl")) payload.push_back(letter);
    for (int index = 0; index < 9; ++index) payload.push_back(0);
    return mp4_atom("hdlr", payload);
}

QString mp4_text_of(const std::vector<std::uint8_t>& payload) {
    if (payload.size() < 8) return {};
    return QString::fromUtf8(reinterpret_cast<const char*>(payload.data() + 8),
                             static_cast<int>(payload.size() - 8));
}

// trkn/disk: two reserved bytes, number, total, two reserved bytes.
QString mp4_pair_text_of(const std::vector<std::uint8_t>& payload) {
    if (payload.size() < 12) return {};
    const auto number = static_cast<unsigned>((payload[10] << 8) | payload[11]);
    const auto total = payload.size() >= 14
                           ? static_cast<unsigned>((payload[12] << 8) | payload[13])
                           : 0U;
    return counter_text(number, total);
}

} // namespace

bool FileTagSet::empty() const noexcept {
    return title.isEmpty() && artist.isEmpty() && album.isEmpty() && album_artist.isEmpty() &&
           genre.isEmpty() && composer.isEmpty() && comment.isEmpty() && year == 0 &&
           track_number == 0 && total_tracks == 0 && disc_number == 0 && total_discs == 0;
}

FileTagSet file_tags_from_fields(const std::vector<TrackFieldValue>& values) {
    const auto text_of = [&values](const char* key) -> QString {
        for (const auto& value : values)
            if (value.key == QLatin1String(key)) return value.text;
        return {};
    };
    const auto number_of = [&text_of](const char* key) -> std::uint32_t {
        bool parsed = false;
        const auto number = text_of(key).trimmed().toUInt(&parsed);
        return parsed ? number : 0U;
    };
    FileTagSet tags;
    tags.title = text_of("Title");
    tags.artist = text_of("Artist");
    tags.album = text_of("Album");
    tags.album_artist = text_of("Album Artist");
    tags.genre = text_of("Genre");
    tags.composer = text_of("Composer");
    tags.comment = text_of("Comment");
    tags.year = number_of("year");
    tags.track_number = number_of("track_number");
    tags.total_tracks = number_of("total_tracks");
    tags.disc_number = number_of("disc_number");
    tags.total_discs = number_of("total_discs");
    return tags;
}


FileTagWriteResult write_id3v2_tag(std::span<const std::uint8_t> file, const FileTagSet& tags) {
    FileTagWriteResult result;
    const auto parsed = parse_tag(file);
    if (parsed.unsupported) {
        // Leave a tag the port cannot read exactly as it is.
        result.bytes.assign(file.begin(), file.end());
        return result;
    }

    // The frames the reference writes, in its order (jobs.py:1697-1730).
    std::vector<Frame> ours;
    const auto add_text = [&ours](const char* id, const QString& text) {
        if (text.isEmpty()) return;
        Frame frame;
        frame.id = id;
        frame.payload.push_back(1); // UTF-16 with a byte order mark
        const auto body = utf16_payload(text);
        frame.payload.insert(frame.payload.end(), body.begin(), body.end());
        ours.push_back(std::move(frame));
    };
    add_text("TIT2", tags.title);
    add_text("TPE1", tags.artist);
    add_text("TALB", tags.album);
    add_text("TPE2", tags.album_artist);
    add_text("TCON", tags.genre);
    add_text("TCOM", tags.composer);
    if (tags.year != 0) add_text("TYER", QString::number(tags.year));
    add_text("TRCK", counter_text(tags.track_number, tags.total_tracks));
    add_text("TPOS", counter_text(tags.disc_number, tags.total_discs));
    if (!tags.comment.isEmpty()) {
        // COMM carries an encoding byte, a language and an empty description in
        // front of the text.
        Frame frame;
        frame.id = "COMM";
        frame.payload.push_back(1);
        for (const char letter : std::string_view("eng"))
            frame.payload.push_back(static_cast<std::uint8_t>(letter));
        frame.payload.push_back(0); // empty description
        frame.payload.push_back(0);
        const auto body = utf16_payload(tags.comment);
        frame.payload.insert(frame.payload.end(), body.begin(), body.end());
        ours.push_back(std::move(frame));
    }

    std::size_t replaced = 0;
    for (const auto& frame : parsed.frames)
        if (is_owned_frame(frame.id)) ++replaced;
    if (ours.empty() && replaced == 0 && parsed.total == 0) {
        // Nothing to write and no tag to add: the file stays as it is.
        result.bytes.assign(file.begin(), file.end());
        return result;
    }

    std::vector<std::uint8_t> body;
    std::size_t kept = 0;
    for (const auto& frame : parsed.frames) {
        if (is_owned_frame(frame.id)) continue;
        append_frame(body, frame);
        ++kept;
    }
    for (const auto& frame : ours) append_frame(body, frame);
    body.resize(body.size() + k_padding, 0);

    std::vector<std::uint8_t> out;
    out.push_back('I');
    out.push_back('D');
    out.push_back('3');
    out.push_back(3); // ID3v2.3: plain frame sizes, TYER instead of TDRC
    out.push_back(0);
    out.push_back(0); // no unsynchronisation, no extended header
    const auto size = as_syncsafe(static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), size.begin(), size.end());
    out.insert(out.end(), body.begin(), body.end());
    // The audio data behind the old tag is copied byte for byte.
    out.insert(out.end(), file.begin() + static_cast<std::ptrdiff_t>(parsed.total), file.end());

    result.bytes = std::move(out);
    result.changed = true;
    result.frames_written = ours.size();
    result.frames_kept = kept;
    return result;
}

std::map<std::string, QString> read_id3v2_text_frames(std::span<const std::uint8_t> file) {
    std::map<std::string, QString> frames;
    for (const auto& frame : parse_tag(file).frames) {
        if (frame.id == "COMM") {
            // Encoding byte, three language letters, then a terminated
            // description and the text. The description is empty here, but a
            // foreign tag may carry one.
            if (frame.payload.size() < 4) continue;
            const auto encoding = frame.payload[0];
            const std::size_t step = (encoding == 1 || encoding == 2) ? 2 : 1;
            std::size_t at = 4;
            while (at + step <= frame.payload.size()) {
                const bool terminator =
                    step == 2 ? (frame.payload[at] == 0 && frame.payload[at + 1] == 0)
                              : (frame.payload[at] == 0);
                at += step;
                if (terminator) break;
            }
            if (at >= frame.payload.size()) continue;
            std::vector<std::uint8_t> text{static_cast<std::uint8_t>(encoding)};
            text.insert(text.end(), frame.payload.begin() + static_cast<std::ptrdiff_t>(at),
                        frame.payload.end());
            frames.emplace(frame.id, decode_payload(text));
            continue;
        }
        frames.emplace(frame.id, decode_payload(frame.payload));
    }
    return frames;
}

Mp4TagWriteResult write_mp4_tags(std::span<const std::uint8_t> file, const FileTagSet& tags) {
    Mp4TagWriteResult result;
    const auto top = mp4_children(file, 0, file.size());
    const auto moov = mp4_find(top, "moov");
    if (!moov) {
        result.note = "no moov atom";
        result.bytes.assign(file.begin(), file.end());
        return result;
    }

    const auto copy_range = [file](std::size_t from, std::size_t to,
                                   std::vector<std::uint8_t>& out) {
        out.insert(out.end(), file.begin() + static_cast<std::ptrdiff_t>(from),
                   file.begin() + static_cast<std::ptrdiff_t>(to));
    };
    const auto our_name = [](const std::string& type) {
        static const std::set<std::string> names = {
            mp4_at_name("nam"), mp4_at_name("ART"), mp4_at_name("alb"), "aART",
            mp4_at_name("gen"), mp4_at_name("wrt"), mp4_at_name("day"), "trkn",
            "disk", mp4_at_name("cmt")};
        return names.count(type) != 0;
    };

    // The atoms the reference writes, in its order (jobs.py:1749-1800).
    std::vector<std::vector<std::uint8_t>> ours;
    const auto add_text = [&ours](const std::string& name, const QString& text) {
        if (text.isEmpty()) return;
        std::vector<std::uint8_t> payload;
        append_atom(payload, mp4_data_text(text));
        ours.push_back(mp4_atom(name, payload));
    };
    add_text(mp4_at_name("nam"), tags.title);
    add_text(mp4_at_name("ART"), tags.artist);
    add_text(mp4_at_name("alb"), tags.album);
    add_text("aART", tags.album_artist);
    add_text(mp4_at_name("gen"), tags.genre);
    add_text(mp4_at_name("wrt"), tags.composer);
    if (tags.year != 0) add_text(mp4_at_name("day"), QString::number(tags.year));
    if (tags.track_number != 0) {
        std::vector<std::uint8_t> payload;
        append_atom(payload, mp4_data_pair(tags.track_number, tags.total_tracks, true));
        ours.push_back(mp4_atom("trkn", payload));
    }
    if (tags.disc_number != 0) {
        std::vector<std::uint8_t> payload;
        append_atom(payload, mp4_data_pair(tags.disc_number, tags.total_discs, false));
        ours.push_back(mp4_atom("disk", payload));
    }
    add_text(mp4_at_name("cmt"), tags.comment);

    if (ours.empty()) {
        // Nothing to write: the file stays as it is.
        result.bytes.assign(file.begin(), file.end());
        return result;
    }

    // What stays, collected before the chain is rebuilt upwards.
    std::vector<std::uint8_t> meta_rest; // meta children that are not ilst
    std::vector<std::uint8_t> ilst_rest; // ilst children that are not ours
    std::vector<std::uint8_t> udta_rest; // udta children that are not meta
    bool have_handler = false;
    if (const auto udta = mp4_find(
            mp4_children(file, moov->offset + 8, moov->offset + moov->size), "udta")) {
        for (const auto& child : mp4_children(file, udta->offset + 8,
                                              udta->offset + udta->size)) {
            if (child.type != "meta") {
                copy_range(child.offset, child.offset + child.size, udta_rest);
                continue;
            }
            // `meta` is a full atom: four bytes of version and flags first.
            for (const auto& entry : mp4_children(file, child.offset + 8 + 4,
                                                  child.offset + child.size)) {
                if (entry.type == "hdlr") have_handler = true;
                if (entry.type == "ilst") {
                    for (const auto& value : mp4_children(file, entry.offset + 8,
                                                          entry.offset + entry.size))
                        if (!our_name(value.type))
                            copy_range(value.offset, value.offset + value.size, ilst_rest);
                    continue;
                }
                copy_range(entry.offset, entry.offset + entry.size, meta_rest);
            }
        }
    }

    // ilst inside meta inside udta inside moov, each size recomputed.
    std::vector<std::uint8_t> ilst_payload = ilst_rest;
    for (const auto& atom : ours) append_atom(ilst_payload, atom);

    std::vector<std::uint8_t> meta_payload;
    append_be32(meta_payload, 0); // version and flags
    if (!have_handler) append_atom(meta_payload, mp4_handler());
    meta_payload.insert(meta_payload.end(), meta_rest.begin(), meta_rest.end());
    append_atom(meta_payload, mp4_atom("ilst", ilst_payload));

    std::vector<std::uint8_t> udta_payload = udta_rest;
    append_atom(udta_payload, mp4_atom("meta", meta_payload));

    // moov: its children with the udta replaced or appended.
    std::vector<std::uint8_t> moov_payload;
    bool wrote_udta = false;
    for (const auto& child : mp4_children(file, moov->offset + 8, moov->offset + moov->size)) {
        if (child.type == "udta") {
            append_atom(moov_payload, mp4_atom("udta", udta_payload));
            wrote_udta = true;
            continue;
        }
        copy_range(child.offset, child.offset + child.size, moov_payload);
    }
    if (!wrote_udta) append_atom(moov_payload, mp4_atom("udta", udta_payload));

    std::vector<std::uint8_t> out;
    for (const auto& atom : top) {
        if (atom.type == "moov" && atom.offset == moov->offset) {
            append_atom(out, mp4_atom("moov", moov_payload));
            continue;
        }
        copy_range(atom.offset, atom.offset + atom.size, out);
    }
    // A tail the walk did not reach is copied as it is.
    const auto covered = top.empty() ? std::size_t{0} : top.back().offset + top.back().size;
    if (covered < file.size()) copy_range(covered, file.size(), out);

    result.bytes = std::move(out);
    result.changed = true;
    result.atoms_written = ours.size();
    return result;
}

std::map<std::string, QString> read_mp4_text_tags(std::span<const std::uint8_t> file) {
    std::map<std::string, QString> values;
    const auto top = mp4_children(file, 0, file.size());
    const auto moov = mp4_find(top, "moov");
    if (!moov) return values;
    const auto udta =
        mp4_find(mp4_children(file, moov->offset + 8, moov->offset + moov->size), "udta");
    if (!udta) return values;
    const auto meta =
        mp4_find(mp4_children(file, udta->offset + 8, udta->offset + udta->size), "meta");
    if (!meta) return values;
    const auto ilst =
        mp4_find(mp4_children(file, meta->offset + 8 + 4, meta->offset + meta->size), "ilst");
    if (!ilst) return values;
    for (const auto& entry : mp4_children(file, ilst->offset + 8, ilst->offset + ilst->size)) {
        const auto data =
            mp4_find(mp4_children(file, entry.offset + 8, entry.offset + entry.size), "data");
        if (!data) continue;
        std::vector<std::uint8_t> payload(
            file.begin() + static_cast<std::ptrdiff_t>(data->offset + 8),
            file.begin() + static_cast<std::ptrdiff_t>(data->offset + data->size));
        if (entry.type == "trkn" || entry.type == "disk") {
            values.emplace(entry.type, mp4_pair_text_of(payload));
            continue;
        }
        values.emplace(entry.type, mp4_text_of(payload));
    }
    return values;
}

} // namespace deintunes::desktop::qt

