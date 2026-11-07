// SPDX-License-Identifier: MIT
#include "playlist_file.hpp"
#include "user_error.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <set>
#include <stdexcept>
#include <system_error>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace deintunes::desktop::qt {
namespace {

using Bytes = std::string;

// Paths are handled as UTF-8 everywhere; Windows APIs and argv are wide, so the
// conversion stays in one place instead of relying on the ANSI code page.
std::string path_text(const std::filesystem::path& path) {
    const auto bytes = path.u8string();
    return std::string(bytes.begin(), bytes.end());
}

// str(Path(...)) in the reference: separators use the platform's preferred form.
std::string preferred_text(const std::filesystem::path& path) {
    auto preferred = path;
    preferred.make_preferred();
    return path_text(preferred);
}

std::filesystem::path path_from_text(std::string_view text) {
#if defined(_WIN32)
    if (!text.empty()) {
        const auto size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        if (size > 0) {
            std::wstring wide(static_cast<std::size_t>(size), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
            return std::filesystem::path(wide);
        }
    }
#endif
    return std::filesystem::path(std::string(text));
}

Bytes read_file(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("Die Playlist konnte nicht gelesen werden.");
    return Bytes(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void write_file(const std::filesystem::path& file, const Bytes& bytes) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    if (!output) throw UserError("playlist/temporary-file",
                             "Die temporäre Playlist konnte nicht geschrieben werden.");
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    if (!output) throw UserError("playlist/temporary-file",
                             "Die temporäre Playlist konnte nicht geschrieben werden.");
}

bool valid_utf8(std::string_view text) {
    std::size_t at = 0;
    while (at < text.size()) {
        const auto byte = static_cast<unsigned char>(text[at]);
        if (byte < 0x80) { ++at; continue; }
        std::size_t extra = 0;
        if ((byte & 0xE0) == 0xC0 && byte >= 0xC2) extra = 1;
        else if ((byte & 0xF0) == 0xE0) extra = 2;
        else if ((byte & 0xF8) == 0xF0 && byte <= 0xF4) extra = 3;
        else return false;
        if (at + extra >= text.size()) return false;
        for (std::size_t index = 1; index <= extra; ++index)
            if ((static_cast<unsigned char>(text[at + index]) & 0xC0) != 0x80) return false;
        at += extra + 1;
    }
    return true;
}

std::string lower_ascii(std::string_view text) {
    std::string lower(text);
    for (auto& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return lower;
}

// Latin-1 or UTF-8 (BOM stripped) exactly like the reference reader.
std::string latin1_to_utf8(std::string_view bytes);
std::string read_playlist_text(const std::filesystem::path& file) {
    auto bytes = read_file(file);
    if (bytes.size() >= 3 && bytes.compare(0, 3, "\xEF\xBB\xBF") == 0) bytes.erase(0, 3);
    if (!valid_utf8(bytes)) bytes = latin1_to_utf8(bytes);
    return bytes;
}

// Local element name: "ns:tag" or "{ns}tag" -> tag.
std::string local_name(std::string_view tag) {
    if (const auto brace = tag.rfind('}'); brace != std::string_view::npos) tag.remove_prefix(brace + 1);
    if (const auto colon = tag.rfind(':'); colon != std::string_view::npos) tag.remove_prefix(colon + 1);
    return std::string(tag);
}

std::size_t skip_to(std::string_view text, std::size_t from, std::string_view end) {
    const auto at = text.find(end, from);
    return at == std::string_view::npos ? text.size() : at + end.size();
}

// latin-1 bytes decoded to UTF-8: the reference falls back to latin-1 when the
// file is not valid UTF-8.
std::string latin1_to_utf8(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const char ch : bytes) {
        const auto value = static_cast<unsigned char>(ch);
        if (value < 0x80) {
            out += ch;
        } else {
            out += static_cast<char>(0xC0 | (value >> 6));
            out += static_cast<char>(0x80 | (value & 0x3F));
        }
    }
    return out;
}

bool starts_with_ci(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && lower_ascii(text.substr(0, prefix.size())) == lower_ascii(prefix);
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

// urllib.parse.unquote: every well-formed %XX becomes one byte.
std::string unquote(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] == '%' && at + 2 < text.size()) {
            const auto high = hex_value(text[at + 1]), low = hex_value(text[at + 2]);
            if (high >= 0 && low >= 0) {
                out += static_cast<char>((high << 4) | low);
                at += 2;
                continue;
            }
        }
        out += text[at];
    }
    return out;
}

std::string trim(std::string_view text) {
    std::size_t begin = 0, end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return std::string(text.substr(begin, end - begin));
}

// Windows drive inside a file:// authority (file://C:%5C... forms).
std::size_t drive_in_text(std::string_view text) {
    for (std::size_t at = 0; at + 1 < text.size(); ++at) {
        if (std::isalpha(static_cast<unsigned char>(text[at])) && text[at + 1] == ':') return at;
    }
    return std::string_view::npos;
}

// _file_uri_path_part + _strip_windows_uri_drive_slash from the reference.
std::optional<std::string> file_uri_path(std::string_view rest) {
    std::string path_part;
    if (!rest.empty() && rest.front() == '/' && (rest.size() < 2 || rest[1] != '/')) {
        path_part = std::string(rest);
    } else {
        const auto authority = rest.substr(std::min<std::size_t>(2, rest.size()));
        const auto slash = authority.find('/');
        const auto netloc = std::string(authority.substr(0, slash));
        const auto path = slash == std::string_view::npos ? std::string{} : std::string(authority.substr(slash));
        if (!path.empty()) {
            path_part = path;
        } else if (starts_with_ci(netloc, "localhost") && netloc.size() > 9) {
            path_part = netloc.substr(9);
        } else if (const auto at = drive_in_text(netloc); at != std::string::npos) {
            path_part = netloc.substr(at);
        } else {
            return std::nullopt;
        }
    }
    if (path_part.size() > 2 && path_part.front() == '/' && path_part[2] == ':')
        path_part.erase(path_part.begin());
    if (path_part.empty()) return std::nullopt;
    return preferred_text(path_from_text(path_part));
}

} // namespace

std::filesystem::path path_from_utf8(std::string_view text) { return path_from_text(text); }

std::string stable_path_key(const std::filesystem::path& path) {
    std::error_code error;
    auto absolute = std::filesystem::weakly_canonical(path, error);
    if (error) {
        error.clear();
        absolute = std::filesystem::absolute(path, error);
        if (error) absolute = path;
    }
    auto key = path_text(absolute);
    for (auto& ch : key) {
        if (ch == '/') ch = '\\';
        else ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return key;
}

std::optional<std::string> resolve_playlist_entry(std::string_view raw, const std::filesystem::path& base_dir) {
    auto text = trim(raw);
    const auto quote = [](char ch) { return ch == '"' || ch == '\''; };
    while (!text.empty() && quote(text.front())) text.erase(text.begin());
    while (!text.empty() && quote(text.back())) text.pop_back();
    if (text.empty()) return std::nullopt;
    // Streaming entries never become local files.
    if (starts_with_ci(text, "http://") || starts_with_ci(text, "https://")) return std::nullopt;
    text = unquote(text);
    if (starts_with_ci(text, "file://")) return file_uri_path(std::string_view(text).substr(7));
    const auto candidate = path_from_text(text);
    if (candidate.is_absolute()) return preferred_text(candidate);
    // Relative entries are made absolute without touching the filesystem, like
    // os.path.abspath(os.path.join(base_dir, raw)).
    std::error_code error;
    auto absolute = std::filesystem::absolute(base_dir / candidate, error);
    if (error) {
        error.clear();
        absolute = base_dir / candidate;
    }
    return preferred_text(absolute.lexically_normal());
}

std::vector<std::string> parse_m3u(const std::filesystem::path& file) {
    const auto extension = lower_ascii(path_text(file.extension()));
    if (extension != ".m3u" && extension != ".m3u8")
        throw std::invalid_argument("Unsupported playlist format: '" + extension + "'");
    auto bytes = read_playlist_text(file);
    const auto base = file.parent_path();
    std::vector<std::string> paths;
    std::size_t at = 0;
    while (at < bytes.size()) {
        const auto newline = bytes.find('\n', at);
        const auto stop = newline == Bytes::npos ? bytes.size() : newline;
        const auto line = trim(std::string_view(bytes).substr(at, stop - at));
        if (!line.empty() && line.front() != '#')
            if (auto resolved = resolve_playlist_entry(line, base)) paths.push_back(std::move(*resolved));
        if (newline == Bytes::npos) break;
        at = newline + 1;
    }
    return paths;
}

// ---------------------------------------------------------------------------
// PLS and XSPF, plus the shared dispatcher
// ---------------------------------------------------------------------------

std::vector<std::string> parse_pls(const std::filesystem::path& file) {
    const auto base = file.parent_path();
    const auto bytes = read_playlist_text(file);
    // FileN= entries, case-insensitive, returned in ascending entry order.
    std::map<std::int64_t, std::string> entries;
    std::size_t at = 0;
    while (at < bytes.size()) {
        const auto newline = bytes.find('\n', at);
        const auto stop = newline == Bytes::npos ? bytes.size() : newline;
        const auto line = trim(std::string_view(bytes).substr(at, stop - at));
        at = newline == Bytes::npos ? bytes.size() : newline + 1;
        if (!starts_with_ci(line, "file")) continue;
        std::size_t digits = 4;
        while (digits < line.size() && std::isdigit(static_cast<unsigned char>(line[digits]))) ++digits;
        if (digits == 4) continue;
        auto cursor = digits;
        while (cursor < line.size() && std::isspace(static_cast<unsigned char>(line[cursor]))) ++cursor;
        if (cursor >= line.size() || line[cursor] != '=') continue;
        ++cursor;
        while (cursor < line.size() && std::isspace(static_cast<unsigned char>(line[cursor]))) ++cursor;
        if (cursor >= line.size()) continue;
        if (auto resolved = resolve_playlist_entry(std::string_view(line).substr(cursor), base))
            entries[std::stoll(line.substr(4, digits - 4))] = *resolved;
    }
    std::vector<std::string> paths;
    paths.reserve(entries.size());
    for (auto& [number, path] : entries) paths.push_back(std::move(path));
    return paths;
}

struct Element {
    std::string name;
    std::size_t body_begin = 0, body_end = 0, next = 0;
};

// Minimal XML scan: finds the first start tag with this local name (namespace
// prefixes are ignored), skipping comments, CDATA and processing instructions,
// and returns its body plus the position after the end tag.
bool scan_element(std::string_view text, std::string_view wanted, std::size_t from, Element& out) {
    std::size_t at = from;
    while (at < text.size()) {
        const auto open = text.find('<', at);
        if (open == std::string_view::npos) return false;
        if (text.substr(open, 4) == "<!--") { at = skip_to(text, open + 4, "-->"); continue; }
        if (text.substr(open, 9) == "<![CDATA[") { at = skip_to(text, open + 9, "]]>"); continue; }
        if (text.substr(open, 2) == "<?") { at = skip_to(text, open + 2, "?>"); continue; }
        if (text.substr(open, 2) == "<!") { at = skip_to(text, open + 2, ">"); continue; }
        const auto close = text.find('>', open);
        if (close == std::string_view::npos) return false;
        auto tag = text.substr(open + 1, close - open - 1);
        const bool self_closing = !tag.empty() && tag.back() == '/';
        if (self_closing) tag.remove_suffix(1);
        if (tag.empty() || tag.front() == '/' || tag.front() == '?' || tag.front() == '!') {
            at = close + 1;
            continue;
        }
        const auto name_end = tag.find_first_of(" \t\r\n");
        const auto name = local_name(tag.substr(0, name_end == std::string_view::npos ? tag.size() : name_end));
        if (name != wanted) {
            at = close + 1;
            continue;
        }
        if (self_closing) {
            out = {name, close + 1, close + 1, close + 1};
            return true;
        }
        std::size_t depth = 1, cursor = close + 1;
        while (cursor < text.size()) {
            const auto next = text.find('<', cursor);
            if (next == std::string_view::npos) return false;
            if (text.substr(next, 4) == "<!--") { cursor = skip_to(text, next + 4, "-->"); continue; }
            if (text.substr(next, 9) == "<![CDATA[") { cursor = skip_to(text, next + 9, "]]>"); continue; }
            const auto tag_close = text.find('>', next);
            if (tag_close == std::string_view::npos) return false;
            auto inner = text.substr(next + 1, tag_close - next - 1);
            const bool closing = !inner.empty() && inner.front() == '/';
            if (closing) inner.remove_prefix(1);
            const bool selfc = !inner.empty() && inner.back() == '/';
            if (selfc) inner.remove_suffix(1);
            const auto end = inner.find_first_of(" \t\r\n");
            const auto inner_name =
                local_name(inner.substr(0, end == std::string_view::npos ? inner.size() : end));
            if (inner_name == wanted) {
                if (closing) {
                    if (--depth == 0) {
                        out = {name, close + 1, next, tag_close + 1};
                        return true;
                    }
                } else if (!selfc) {
                    ++depth;
                }
            }
            cursor = tag_close + 1;
        }
        return false;
    }
    return false;
}

// Text content of an element: one surrounding CDATA section is unwrapped and
// the XML entities an XSPF writer emits are decoded.
std::string element_text(std::string_view body) {
    auto text = trim(body);
    if (text.rfind("<![CDATA[", 0) == 0) {
        const auto end = text.find("]]>", 9);
        if (end != std::string::npos) text = text.substr(9, end - 9);
    }
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] != '&') {
            out += text[at];
            continue;
        }
        const auto semicolon = text.find(';', at + 1);
        if (semicolon == std::string::npos || semicolon - at > 10) {
            out += text[at];
            continue;
        }
        const auto entity = text.substr(at + 1, semicolon - at - 1);
        if (entity == "amp") out += '&';
        else if (entity == "lt") out += '<';
        else if (entity == "gt") out += '>';
        else if (entity == "quot") out += '"';
        else if (entity == "apos") out += '\'';
        else if (entity.size() > 1 && entity.front() == '#') {
            try {
                const auto value = entity[1] == 'x' || entity[1] == 'X'
                                       ? std::stoul(entity.substr(2), nullptr, 16)
                                       : std::stoul(entity.substr(1), nullptr, 10);
                if (value < 0x80) out += static_cast<char>(value);
                else if (value < 0x800) {
                    out += static_cast<char>(0xC0 | (value >> 6));
                    out += static_cast<char>(0x80 | (value & 0x3F));
                } else {
                    out += static_cast<char>(0xE0 | (value >> 12));
                    out += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
                    out += static_cast<char>(0x80 | (value & 0x3F));
                }
            } catch (const std::exception&) {
                out += text[at];
            }
        } else {
            out += text[at];
            continue;
        }
        at = semicolon;
    }
    return out;
}

std::vector<std::string> parse_xspf(const std::filesystem::path& file) {
    const auto base = file.parent_path();
    const auto text = read_playlist_text(file);
    Element playlist, list;
    if (!scan_element(text, "playlist", 0, playlist))
        throw std::invalid_argument("XSPF parse error: no playlist root");
    std::vector<std::string> paths;
    if (!scan_element(text.substr(0, playlist.body_end), "trackList", playlist.body_begin, list)) return paths;
    std::size_t at = list.body_begin;
    while (at < list.body_end) {
        Element track;
        if (!scan_element(text.substr(0, list.body_end), "track", at, track)) break;
        std::size_t inner = track.body_begin;
        while (inner < track.body_end) {
            Element location;
            if (!scan_element(text.substr(0, track.body_end), "location", inner, location)) break;
            const auto value = element_text(
                std::string_view(text).substr(location.body_begin, location.body_end - location.body_begin));
            if (auto resolved = resolve_playlist_entry(value, base)) paths.push_back(std::move(*resolved));
            inner = location.next;
        }
        at = track.next;
    }
    return paths;
}

std::vector<std::string> parse_playlist(const std::filesystem::path& file) {
    const auto extension = lower_ascii(path_text(file.extension()));
    if (extension == ".m3u" || extension == ".m3u8") return parse_m3u(file);
    if (extension == ".pls") return parse_pls(file);
    if (extension == ".xspf") return parse_xspf(file);
    throw std::invalid_argument("Unsupported playlist format: '" + extension + "'");
}

namespace {

// latin-1 holds only code points up to U+00FF; the reference raises instead of
// writing mojibake when a new file name does not fit the file's encoding.
std::string encode_latin1(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size());
    std::size_t at = 0;
    while (at < utf8.size()) {
        const auto byte = static_cast<unsigned char>(utf8[at]);
        std::uint32_t value = 0;
        std::size_t extra = 0;
        if (byte < 0x80) value = byte;
        else if ((byte & 0xE0) == 0xC0) { value = byte & 0x1F; extra = 1; }
        else if ((byte & 0xF0) == 0xE0) { value = byte & 0x0F; extra = 2; }
        else if ((byte & 0xF8) == 0xF0) { value = byte & 0x07; extra = 3; }
        else throw std::invalid_argument("Der Dateiname passt nicht zur Zeichenkodierung der M3U-Datei. Bitte die Playlist zuerst als UTF-8/M3U8 speichern.");
        if (at + extra >= utf8.size())
            throw std::invalid_argument("Der Dateiname passt nicht zur Zeichenkodierung der M3U-Datei. Bitte die Playlist zuerst als UTF-8/M3U8 speichern.");
        for (std::size_t index = 1; index <= extra; ++index)
            value = (value << 6) | (static_cast<unsigned char>(utf8[at + index]) & 0x3F);
        if (value > 0xFF)
            throw std::invalid_argument("Der Dateiname passt nicht zur Zeichenkodierung der M3U-Datei. Bitte die Playlist zuerst als UTF-8/M3U8 speichern.");
        out += static_cast<char>(value);
        at += extra + 1;
    }
    return out;
}

// splitlines(keepends=True); the last line keeps its missing terminator.
std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < text.size()) {
        const auto newline = text.find('\n', at);
        const auto stop = newline == std::string::npos ? text.size() : newline + 1;
        lines.push_back(text.substr(at, stop - at));
        at = stop;
    }
    return lines;
}

bool ends_with_newline(const std::string& line) {
    return !line.empty() && (line.back() == '\n' || line.back() == '\r');
}

} // namespace

std::vector<std::string> edit_m3u(const std::filesystem::path& file,
                                  const std::vector<std::filesystem::path>& add,
                                  const std::vector<std::filesystem::path>& remove) {
    const auto extension = lower_ascii(path_text(file.extension()));
    if (extension != ".m3u" && extension != ".m3u8")
        throw std::invalid_argument("Nur M3U- und M3U8-Dateien können direkt bearbeitet werden.");

    const auto original = read_file(file);
    const bool bom = original.size() >= 3 && original.compare(0, 3, "\xEF\xBB\xBF") == 0;
    const auto content = bom ? original.substr(3) : original;
    // The reference decodes UTF-8 (BOM stripped) and falls back to latin-1,
    // which is byte-wise here; new names must then fit latin-1 too.
    const bool latin1 = !valid_utf8(content);
    const std::string newline = content.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    const auto base = file.parent_path();

    std::set<std::string> removed_keys;
    for (const auto& value : remove) removed_keys.insert(stable_path_key(value));

    std::vector<std::string> result, pending;
    std::set<std::string> existing;
    for (const auto& line : split_lines(content)) {
        const auto raw = trim(line);
        const auto value = latin1 ? latin1_to_utf8(raw) : raw;
        auto upper = raw;
        for (auto& ch : upper) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        // Group tags belong to the entry that follows; they travel with it.
        if (upper.rfind("#EXTINF:", 0) == 0 || upper.rfind("#EXTGRP:", 0) == 0 ||
            upper.rfind("#EXTVLCOPT:", 0) == 0) {
            pending.push_back(line);
            continue;
        }
        if (!value.empty() && value.front() != '#') {
            if (const auto resolved = resolve_playlist_entry(value, base)) {
                const auto key = stable_path_key(path_from_text(*resolved));
                if (removed_keys.count(key)) {
                    pending.clear();
                    continue;
                }
                existing.insert(key);
            }
        }
        for (auto& tag : pending) result.push_back(std::move(tag));
        pending.clear();
        result.push_back(line);
    }
    for (auto& tag : pending) result.push_back(std::move(tag));

    for (const auto& value : add) {
        std::error_code error;
        const auto local = std::filesystem::canonical(value, error);
        if (error || !std::filesystem::is_regular_file(local, error))
            throw std::invalid_argument("Ungültiger Dateipfad für diese Playlist.");
        const auto text = path_text(local);
        if (text.find('\r') != std::string::npos || text.find('\n') != std::string::npos)
            throw std::invalid_argument("Ungültiger Dateipfad für diese Playlist.");
        const auto key = stable_path_key(local);
        if (existing.count(key)) continue;
        if (!result.empty() && !ends_with_newline(result.back())) result.push_back(newline);
        result.push_back((latin1 ? encode_latin1(text) : text) + newline);
        existing.insert(key);
    }

    std::string updated;
    for (const auto& line : result) updated += line;
    const auto encoded = (bom ? std::string("\xEF\xBB\xBF") : std::string()) + updated;
    if (encoded == original) return parse_m3u(file);

    // Write next to the playlist, then re-read and replace: an editor that saved
    // in between must not lose its change.
    std::random_device device;
    const auto temporary =
        base / (".podsync-playlist-" + std::to_string(device()) + std::to_string(device()) + ".tmp");
    write_file(temporary, encoded);
    if (read_file(file) != original) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::invalid_argument(
            "Die Playlist wurde zwischenzeitlich geändert. Bitte neu einlesen und erneut versuchen.");
    }
    std::error_code error;
    std::filesystem::rename(temporary, file, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        throw std::runtime_error("Die Playlist konnte nicht ersetzt werden: " + error.message());
    }
    return parse_m3u(file);
}

namespace {

struct UriParts {
    std::string scheme, netloc, path;
};

UriParts split_uri(std::string_view text) {
    UriParts parts;
    const auto scheme_end = text.find("://");
    if (scheme_end == std::string_view::npos) {
        parts.path = std::string(text);
        return parts;
    }
    parts.scheme = lower_ascii(text.substr(0, scheme_end));
    const auto rest = text.substr(scheme_end + 3);
    const auto slash = rest.find('/');
    parts.netloc = std::string(rest.substr(0, slash));
    parts.path = slash == std::string_view::npos ? std::string{} : std::string(rest.substr(slash));
    return parts;
}

// _path_candidates from the reference: plain text, percent-decoded text, the
// file URI path and the UNC spelling of a netloc, in that order.
std::vector<std::string> path_candidates(std::string_view raw) {
    std::vector<std::string> candidates;
    std::set<std::string> seen;
    const auto add = [&](std::string text) {
        text = trim(text);
        if (text.empty() || seen.contains(text)) return;
        seen.insert(text);
        candidates.push_back(std::move(text));
    };
    auto text = trim(raw);
    const auto quote = [](char ch) { return ch == '"' || ch == '\''; };
    while (!text.empty() && quote(text.front())) text.erase(text.begin());
    while (!text.empty() && quote(text.back())) text.pop_back();
    if (text.empty()) return candidates;
    add(text);
    const auto decoded = unquote(text);
    if (decoded != text) add(decoded);
    if (text.find("://") == std::string_view::npos) return candidates;
    const auto parts = split_uri(text);
    if (parts.scheme == "http" || parts.scheme == "https") return {};
    const auto decoded_path = unquote(parts.path);
    const auto add_unc = [&](std::string value) {
        for (auto& ch : value)
            if (ch == '/') ch = '\\';
        add(std::move(value));
    };
    if (parts.scheme == "file") {
        // file_uri_path expects the already decoded URI text, like the reference
        // (_file_uri_path_part unquotes both the path and the netloc).
        if (const auto path = file_uri_path(std::string_view(decoded).substr(decoded.find("://") + 3))) add(*path);
        if (!parts.netloc.empty() && lower_ascii(parts.netloc) != "localhost" && !parts.path.empty() &&
            !decoded_path.empty())
            add_unc("\\\\" + parts.netloc + decoded_path);
        return candidates;
    }
    if (!parts.netloc.empty() && !decoded_path.empty()) add_unc("\\\\" + parts.netloc + decoded_path);
    return candidates;
}

} // namespace

std::optional<std::string> resolve_existing_playlist_path(std::string_view raw) {
    for (const auto& candidate : path_candidates(raw)) {
        std::error_code error;
        const auto path = path_from_text(candidate);
        if (std::filesystem::is_regular_file(path, error) && !error) return preferred_text(path);
    }
    return std::nullopt;
}

} // namespace deintunes::desktop::qt