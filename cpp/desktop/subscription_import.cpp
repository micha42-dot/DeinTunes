// SPDX-License-Identifier: MIT
#include "subscription_import.hpp"
#include "deintunes/ipod/aes.hpp"
#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStringDecoder>
#include <QStringList>
#include <QXmlStreamReader>
#include <zlib.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <set>
#include <string>

namespace deintunes::desktop::qt {
namespace {

// subscription_import.py:18-19: the reference refuses libraries above 256 MiB.
constexpr qint64 kMaxInput = 256LL * 1024 * 1024;

QString collect_track_url(const QHash<QString, QString>& fields) {
    // :98-100 - only explicit feed fields, in the reference's order.
    for (const char* key : {"Podcast URL", "Podcast Feed URL", "Feed URL"}) {
        const auto value = fields.value(QString::fromLatin1(key));
        if (!value.isEmpty()) return value;
    }
    return {};
}

QString collect_track_title(const QHash<QString, QString>& fields) {
    // :100 - "Album" first, then "Name".
    const auto album = fields.value(QStringLiteral("Album"));
    return album.isEmpty() ? fields.value(QStringLiteral("Name")) : album;
}

// ── binary library (subscription_import.py:111-173) ─────────────────────────
// :126 - every iTunes library body is AES-128-ECB encrypted with this fixed key.
constexpr std::array<std::uint8_t, 16> kItlKey{'B', 'H', 'U', 'I', 'L', 'u', 'i', 'l',
                                               'f', 'g', 'h', 'u', 'i', 'l', 'a', '3'};
// :124 - library format 10 and later encrypt only the leading part of the body.
constexpr std::size_t kItlEncryptedBytes = 102400;
// :19 - the decoded body stays in memory, so it carries its own limit.
constexpr std::size_t kMaxDecoded = 512u * 1024u * 1024u;
// std::string::npos, but for byte spans.
constexpr std::size_t kNotFound = static_cast<std::size_t>(-1);

std::uint32_t number_at(std::span<const std::uint8_t> bytes, std::size_t at, bool little) {
    // Callers validate the range first; a metadata number is always 32 bits.
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < 4; ++index) {
        const auto shift = little ? index : 3 - index;
        value |= static_cast<std::uint32_t>(bytes[at + index]) << (8 * shift);
    }
    return value;
}

bool has_container(std::span<const std::uint8_t> bytes) {
    // :127 - the record container is "hdsm" big-endian or "msdh" little-endian.
    if (bytes.size() < 4) return false;
    return std::memcmp(bytes.data(), "hdsm", 4) == 0 || std::memcmp(bytes.data(), "msdh", 4) == 0;
}

std::size_t find_bytes(std::span<const std::uint8_t> haystack, const char* needle,
                       std::size_t from, std::size_t length = 4) {
    if (from > haystack.size() || haystack.size() - from < length) return kNotFound;
    const auto* begin = reinterpret_cast<const char*>(haystack.data());
    const auto* end = begin + haystack.size();
    const auto* found = std::search(begin + static_cast<std::ptrdiff_t>(from), end, needle,
                                   needle + static_cast<std::ptrdiff_t>(length));
    return found == end ? kNotFound : static_cast<std::size_t>(found - begin);
}

// :154 - the four string encodings a feed record can declare. Python's codecs are
// strict, so an undefined position is a broken record and not a lossy string.
std::optional<QString> cp1252_text(std::span<const std::uint8_t> bytes) {
    static constexpr char16_t kHigh[32]{
        u'\u20AC', 0,         u'\u201A', u'\u0192', u'\u201E', u'\u2026', u'\u2020', u'\u2021',
        u'\u02C6', u'\u2030', u'\u0160', u'\u2039', u'\u0152', 0,         u'\u017D', 0,
        0,         u'\u2018', u'\u2019', u'\u201C', u'\u201D', u'\u2022', u'\u2013', u'\u2014',
        u'\u02DC', u'\u2122', u'\u0161', u'\u203A', u'\u0153', 0,         u'\u017E', u'\u0178'};
    QString text;
    text.reserve(static_cast<qsizetype>(bytes.size()));
    for (const auto byte : bytes) {
        if (byte >= 0x80 && byte < 0xA0) {
            if (const auto mapped = kHigh[byte - 0x80]) text.append(QChar(mapped));
            else return std::nullopt;
        } else {
            text.append(QChar(static_cast<char16_t>(byte)));
        }
    }
    return text;
}

std::optional<QString> utf16_text(std::span<const std::uint8_t> bytes, bool little) {
    if (bytes.size() % 2) return std::nullopt;
    QString text;
    text.reserve(static_cast<qsizetype>(bytes.size() / 2));
    for (std::size_t index = 0; index + 1 < bytes.size(); index += 2) {
        const auto low = little ? bytes[index] : bytes[index + 1];
        const auto high = little ? bytes[index + 1] : bytes[index];
        text.append(QChar(static_cast<char16_t>(low | (high << 8))));
    }
    return text;
}

std::optional<QString> feed_text(std::span<const std::uint8_t> bytes, std::uint32_t encoding,
                                 bool little) {
    switch (encoding) {
    case 0: // ascii
        for (const auto byte : bytes)
            if (byte > 0x7F) return std::nullopt;
        return QString::fromLatin1(reinterpret_cast<const char*>(bytes.data()),
                                   static_cast<qsizetype>(bytes.size()));
    case 1: return utf16_text(bytes, little);
    case 2: { // utf-8
        QStringDecoder decoder(QStringConverter::Utf8);
        auto text = decoder.decode(QByteArrayView(reinterpret_cast<const char*>(bytes.data()),
                                                  static_cast<qsizetype>(bytes.size())));
        if (decoder.hasError()) return std::nullopt;
        return text;
    }
    case 3: return cp1252_text(bytes);
    default: return std::nullopt;
    }
}

// :128-134 - one complete zlib stream, bounded by kMaxDecoded. Python separates a
// zlib error (unsupported/damaged) from a stream that simply never ends.
enum class Inflate { ok, damaged, incomplete };

Inflate inflate_body(const std::vector<std::uint8_t>& source, std::vector<std::uint8_t>& target) {
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK) return Inflate::damaged;
    struct Guard {
        z_stream* value;
        ~Guard() { inflateEnd(value); }
    } guard{&stream};
    target.clear();
    std::array<std::uint8_t, 32768> buffer{};
    std::size_t consumed = 0;
    while (true) {
        if (stream.avail_in == 0 && consumed < source.size()) {
            const auto count = std::min(source.size() - consumed, std::size_t{65536});
            stream.next_in = const_cast<Bytef*>(source.data() + consumed);
            stream.avail_in = static_cast<uInt>(count);
            consumed += count;
        }
        stream.next_out = buffer.data();
        stream.avail_out = static_cast<uInt>(buffer.size());
        const auto status = inflate(&stream, Z_NO_FLUSH);
        const auto written = buffer.size() - stream.avail_out;
        if (written > kMaxDecoded - target.size()) return Inflate::incomplete;
        target.insert(target.end(), buffer.begin(),
                      buffer.begin() + static_cast<std::ptrdiff_t>(written));
        if (status == Z_STREAM_END) return Inflate::ok;
        if (status != Z_OK && status != Z_BUF_ERROR) return Inflate::damaged;
        // Without input left and without progress the stream can never finish.
        if (written == 0 && stream.avail_in == 0 && consumed >= source.size())
            return Inflate::incomplete;
    }
}

// :157 - the stored strings are NUL terminated; the reference strips that tail.
QString without_terminator(QString value) {
    while (value.endsWith(QChar(u'\0'))) value.chop(1);
    return value;
}

// :137-172 - every "hohm"/"mhoh" record either names a feed URL or keeps a typed
// URL atom. The container's magic decides the byte order of all of its numbers.
bool read_itl_records(const std::vector<std::uint8_t>& body,
                      std::vector<SubscriptionReference>& out, QString& error) {
    const auto bytes = std::span<const std::uint8_t>(body);
    const bool little = std::memcmp(body.data(), "msdh", 4) == 0;
    const char record_marker[4] = {'m', 'h', 'o', 'h'};
    const char wide_marker[4] = {'h', 'o', 'h', 'm'};
    const char record_atom[4] = {' ', 'l', 'r', 'u'};
    const char wide_atom[4] = {'u', 'r', 'l', ' '};
    const auto* marker = little ? record_marker : wide_marker;
    std::size_t offset = 0;
    while (true) {
        const auto found = find_bytes(bytes, marker, offset);
        if (found == kNotFound) return true;
        offset = found;
        if (offset + 16 > bytes.size()) {
            error = QStringLiteral("Abgeschnittene ITL-Metadaten.");
            return false;
        }
        const auto header = number_at(bytes, offset + 4, little);
        const auto size = number_at(bytes, offset + 8, little);
        const auto kind = number_at(bytes, offset + 12, little);
        if (header < 16 || size < header || offset + size > bytes.size()) {
            error = QStringLiteral("Ungültiger ITL-Metadatensatz.");
            return false;
        }
        const auto record = bytes.subspan(offset, size);
        if (kind == 0x25 || kind == 0x131) {
            // :149-159 - encoding and byte length at 24/28, the address from 40 on.
            if (record.size() < 40) {
                error = QStringLiteral("Abgeschnittener ITL-Feed-Datensatz.");
                return false;
            }
            const auto encoding = number_at(record, 24, little);
            const auto length = number_at(record, 28, little);
            if (encoding > 3 || 40 + length > record.size()) {
                error = QStringLiteral("Nicht unterstützte ITL-Feed-Zeichenkette.");
                return false;
            }
            const auto text = feed_text(record.subspan(40, length), encoding, little);
            if (!text) {
                error = QStringLiteral("Nicht unterstützte ITL-Feed-Zeichenkette.");
                return false;
            }
            const auto url = without_terminator(*text);
            if (!url.isEmpty()) out.push_back({url, {}});
        } else if (kind == 0x67) {
            // :160-171 - older podcast playlist records keep a typed "url " atom:
            // its size sits four bytes before the tag, the text 16 bytes behind it.
            const auto position = find_bytes(record, little ? record_atom : wide_atom, 16);
            if (position != kNotFound && position >= 4) {
                const auto length = number_at(record, position - 4, little);
                const std::size_t end = position - 4 + length;
                if (length < 20 || end > record.size()) {
                    error = QStringLiteral("Ungültiges ITL-Podcast-URL-Atom.");
                    return false;
                }
                const auto text =
                    feed_text(record.subspan(position + 16, end - position - 16), 2, little);
                if (!text) {
                    error = QStringLiteral("Ungültiges ITL-Podcast-URL-Atom.");
                    return false;
                }
                const auto url = without_terminator(*text);
                if (!url.isEmpty()) out.push_back({url, {}});
            }
        }
        offset += size;
    }
}

bool read_itl(const QByteArray& raw, std::vector<SubscriptionReference>& out, QString& error) {
    // :112-122 - header: "hdfm" carries big-endian numbers, "mfdh" little-endian ones.
    const auto bytes = std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(raw.constData()),
        static_cast<std::size_t>(raw.size()));
    const bool header_little = raw.left(4) == QByteArrayLiteral("mfdh");
    if (bytes.size() < 32) {
        error = QStringLiteral("Abgeschnittener ITL-Kopf.");
        return false;
    }
    const auto header_size = number_at(bytes, 4, header_little);
    const auto file_size = number_at(bytes, 8, header_little);
    const auto version_length = static_cast<std::size_t>(bytes[16]);
    if (header_size < 32 || header_size > bytes.size() || file_size != bytes.size() ||
        17 + version_length > header_size) {
        error = QStringLiteral(
            "Ungültige ITL-Größe. Beende iTunes und wähle eine vollständige Mediathekdatei.");
        return false;
    }
    const std::string version(reinterpret_cast<const char*>(bytes.data() + 17), version_length);
    const auto major_text = version.substr(0, version.find('.'));
    const bool digits = !major_text.empty() && major_text.size() <= 6 &&
                        std::all_of(major_text.begin(), major_text.end(), [](unsigned char character) {
                            return std::isdigit(character) != 0;
                        });
    if (!digits) {
        error = QStringLiteral("Nicht unterstützte ITL-Version.");
        return false;
    }
    unsigned long major = 0;
    for (const auto character : major_text) major = major * 10 + static_cast<unsigned long>(character - '0');
    // :123-126 - the body is decrypted over its leading, whole 16-byte blocks.
    std::vector<std::uint8_t> body(bytes.begin() + static_cast<std::ptrdiff_t>(header_size),
                                   bytes.end());
    auto encrypted =
        major >= 10 ? std::min<std::size_t>(body.size(), kItlEncryptedBytes) : body.size();
    encrypted -= encrypted % 16;
    if (encrypted) {
        const auto plain = ipod::aes128_ecb(std::span<const std::uint8_t>(body.data(), encrypted),
                                            kItlKey, false);
        std::copy(plain.begin(), plain.end(), body.begin());
    }
    // :127-136 - the records are zlib compressed unless they already carry the container magic.
    if (!has_container(body)) {
        std::vector<std::uint8_t> inflated;
        switch (inflate_body(body, inflated)) {
        case Inflate::damaged:
            error = QStringLiteral(
                "Nicht unterstützte oder beschädigte ITL-Datei. Exportiere die Mediathek in iTunes "
                "als XML.");
            return false;
        case Inflate::incomplete:
            error = QStringLiteral("Unvollständige oder zu große ITL-Daten.");
            return false;
        case Inflate::ok: break;
        }
        body = std::move(inflated);
    }
    if (!has_container(body)) {
        error = QStringLiteral("Nicht unterstütztes ITL-Datensatzformat.");
        return false;
    }
    return read_itl_records(body, out, error);
}

} // namespace

std::optional<QString> feed_key(const QString& value, QString* error) {
    // :28-36: preserve path/query case and private-feed tokens; normalize scheme/host.
    const auto invalid = [error] {
        if (error) *error = QStringLiteral("Invalid HTTP(S) podcast feed address");
        return std::optional<QString>{};
    };
    const auto trimmed = value.trimmed();
    for (const auto character : trimmed)
        if (character.unicode() < 32) return invalid();
    const auto scheme_end = trimmed.indexOf(QStringLiteral("://"));
    if (scheme_end <= 0) return invalid();
    const auto scheme = trimmed.left(scheme_end).toLower();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https")) return invalid();
    auto rest = trimmed.mid(scheme_end + 3);
    const auto fragment = rest.indexOf(QLatin1Char('#'));
    if (fragment >= 0) rest.truncate(fragment);
    auto authority_end = rest.indexOf(QLatin1Char('/'));
    const auto query = rest.indexOf(QLatin1Char('?'));
    if (query >= 0 && (authority_end < 0 || query < authority_end)) authority_end = query;
    const auto authority = authority_end < 0 ? rest : rest.left(authority_end);
    auto path_and_query = authority_end < 0 ? QString{} : rest.mid(authority_end);
    if (authority.isEmpty()) return invalid();
    // Userinfo (private tokens) keeps its case; the host is folded.
    const auto at = authority.lastIndexOf(QLatin1Char('@'));
    const auto userinfo = at >= 0 ? authority.left(at + 1) : QString{};
    const auto host = at >= 0 ? authority.mid(at + 1) : authority;
    if (host.isEmpty()) return invalid();
    if (path_and_query.isEmpty()) path_and_query = QStringLiteral("/");
    else if (!path_and_query.startsWith(QLatin1Char('/')) &&
             !path_and_query.startsWith(QLatin1Char('?')))
        path_and_query.prepend(QLatin1Char('/'));
    return scheme + QStringLiteral("://") + userinfo + host.toLower() + path_and_query;
}

namespace {

// :51-55 - unique by feed_key, the first title wins; invalid addresses are dropped.
// Both readers (binary library and XML/OPML) end here, like the reference does.
std::vector<SubscriptionReference> unique_references(std::vector<SubscriptionReference> references) {
    std::vector<SubscriptionReference> unique;
    std::set<QString> seen;
    for (const auto& reference : references) {
        const auto key = feed_key(reference.url);
        if (!key || !seen.insert(*key).second) continue;
        unique.push_back({*key, reference.title});
    }
    return unique;
}

} // namespace

std::vector<SubscriptionReference> read_subscriptions(const std::filesystem::path& path,
                                                      QString& error) {
    // :39-55
    QFile file(QString::fromStdWString(path.wstring()));
    const QFileInfo info(file);
    const auto size = info.size();
    if (size > kMaxInput) {
        error = QStringLiteral("Die Mediathek überschreitet die 256-MiB-Grenze.");
        return {};
    }
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Die Datei konnte nicht gelesen werden.");
        return {};
    }
    const auto raw = file.readAll();
    if (raw.left(4) == QByteArrayLiteral("hdfm") || raw.left(4) == QByteArrayLiteral("mfdh")) {
        // :45-46 - a binary library is read, not refused: the body is AES-ECB
        // encrypted and zlib compressed (:111-173).
        std::vector<SubscriptionReference> references;
        if (!read_itl(raw, references, error)) return {};
        return unique_references(std::move(references));
    }
    if (info.suffix().compare(QStringLiteral("itl"), Qt::CaseInsensitive) == 0) {
        // :47-48 - the .itl suffix without the container magic is not a library.
        error = QStringLiteral("Unbekannter ITL-Kopf. Exportiere die Mediathek in iTunes als XML "
                               "und wähle diese Datei.");
        return {};
    }
    if (raw.contains("<!ENTITY") || raw.contains('\0')) {
        // :59-60
        error = QStringLiteral("Nicht unterstützte XML-Kodierung oder Entity-Deklaration.");
        return {};
    }
    QXmlStreamReader reader(raw);
    std::vector<SubscriptionReference> result;
    QStringList stack;
    QString root;
    QString pending_key;
    bool has_library = false;
    bool tracks_open = false;
    int tracks_depth = -1;
    bool in_track = false;
    int track_depth = -1;
    QHash<QString, QString> track;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const auto name = reader.name().toString();
            if (stack.isEmpty()) {
                // :69-71
                root = name;
                if (root != QStringLiteral("opml") && root != QStringLiteral("plist")) {
                    error = QStringLiteral("Wähle eine iTunes-Mediathek-XML oder einen "
                                           "OPML-Abo-Export.");
                    return {};
                }
            } else if (root == QStringLiteral("plist")) {
                if (stack.size() == 1 && name != QStringLiteral("dict")) {
                    error = QStringLiteral("Ungültige iTunes-Mediathek-XML.");
                    return {};
                }
                if (stack.size() == 1) has_library = true;
            }
            if (root == QStringLiteral("opml") && name == QStringLiteral("outline")) {
                // :84-85 - "xmlUrl" with title, else text.
                const auto attributes = reader.attributes();
                auto url = attributes.value(QStringLiteral("xmlUrl")).toString();
                if (url.isEmpty()) url = attributes.value(QStringLiteral("xmlurl")).toString();
                if (!url.isEmpty()) {
                    auto title = attributes.value(QStringLiteral("title")).toString();
                    if (title.isEmpty()) title = attributes.value(QStringLiteral("text")).toString();
                    result.push_back({url, title});
                }
            }
            if (root == QStringLiteral("plist") && !in_track && name == QStringLiteral("dict") &&
                stack.size() == 2 && pending_key == QStringLiteral("Tracks")) {
                // :77-80 - the Tracks dictionary.
                tracks_open = true;
                tracks_depth = static_cast<int>(stack.size());
            } else if (tracks_open && !in_track && name == QStringLiteral("dict") &&
                       static_cast<int>(stack.size()) == tracks_depth + 1) {
                // :88-89 - one track dictionary.
                in_track = true;
                track_depth = static_cast<int>(stack.size());
                track.clear();
            } else if (in_track && static_cast<int>(stack.size()) == track_depth + 1 &&
                       name == QStringLiteral("key")) {
                pending_key = reader.readElementText();
                continue;
            } else if (in_track && static_cast<int>(stack.size()) == track_depth + 1 &&
                       name == QStringLiteral("string")) {
                track.insert(pending_key, reader.readElementText());
                continue;
            } else if (root == QStringLiteral("plist") && !in_track &&
                       name == QStringLiteral("key")) {
                // :86-87 - a plist key names the next value; the track id key between
                // the Tracks dictionary and a track dictionary must not join the stack.
                pending_key = reader.readElementText();
                continue;
            }
            stack.append(name);
            continue;
        }
        if (token == QXmlStreamReader::EndElement) {
            const auto name = reader.name().toString();
            if (in_track && name == QStringLiteral("dict") &&
                static_cast<int>(stack.size()) == track_depth + 1) {
                const auto url = collect_track_url(track);
                if (!url.isEmpty()) result.push_back({url, collect_track_title(track)});
                in_track = false;
                track.clear();
            } else if (tracks_open && name == QStringLiteral("dict") &&
                       static_cast<int>(stack.size()) == tracks_depth + 1) {
                tracks_open = false;
            }
            if (!stack.isEmpty()) stack.removeLast();
            continue;
        }
    }


    if (reader.hasError()) {
        error = QStringLiteral("Die Datei ist kein gültiges XML: ") + reader.errorString();
        return {};
    }
    if (root == QStringLiteral("plist") && !has_library) {
        // :106-107
        error = QStringLiteral("Ungültige iTunes-Mediathek-XML.");
        return {};
    }
    return unique_references(std::move(result));
}

} // namespace deintunes::desktop::qt

