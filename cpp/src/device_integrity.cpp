// SPDX-License-Identifier: MIT
// Read-only device consistency check. Reference: retained iOpenPod
// sync/integrity.py, sync/ipod_track_paths.py and sync/mapping.py.
#include "deintunes/ipod/device_integrity.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <stdexcept>

namespace deintunes::ipod {
namespace {
void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Integrity check cancelled");
}
std::string ascii_lower(std::string_view text) {
    std::string out(text);
    for (auto& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}
bool iequals(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(left[i])) !=
            std::tolower(static_cast<unsigned char>(right[i])))
            return false;
    return true;
}
// UTF-8 text (MHOD strings are decoded to UTF-8) -> native filesystem path.
std::filesystem::path path_from_utf8(std::string_view text) {
    const auto* bytes = reinterpret_cast<const char8_t*>(text.data());
    return std::filesystem::path(std::u8string(bytes, text.size()));
}
// os.path.normcase(str(path)): separators unified, then lowered on Windows.
std::string path_key(const std::filesystem::path& path) {
    std::error_code error;
    auto absolute = std::filesystem::absolute(path, error);
    if (error) absolute = path;
    std::string text = absolute.lexically_normal().generic_string();
#ifdef _WIN32
    for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
#endif
    return text;
}
// sync/_formats.py MEDIA_EXTENSIONS (audio + video, iTunes-supported or not).
bool media_extension(std::string_view suffix) {
    static constexpr std::string_view extensions[] = {
        ".mp3", ".m4a", ".m4p", ".m4b", ".aac", ".flac", ".wav", ".aif", ".aiff",
        ".ogg", ".opus", ".wma", ".aa", ".aax",
        ".m4v", ".mp4", ".mov", ".mkv", ".avi", ".webm", ".wmv", ".mpg", ".mpeg",
        ".3gp", ".3g2", ".flv", ".mts", ".m2ts", ".ts", ".ogv"};
    const auto lower = ascii_lower(suffix);
    return std::any_of(std::begin(extensions), std::end(extensions),
                       [&lower](std::string_view entry) { return entry == lower; });
}
bool is_appledouble_sidecar(const std::filesystem::path& path) {
    const auto name = path.filename().string();
    return name.size() >= 2 && name[0] == '.' && name[1] == '_';
}
bool is_music_folder(std::string_view name) {
    if (name.size() < 2 || name[0] != 'F') return false;
    return std::all_of(name.begin() + 1, name.end(),
                       [](char ch) { return ch >= '0' && ch <= '9'; });
}
void append_utf8(std::string& out, std::uint32_t code) {
    if (code <= 0x7f) { out.push_back(static_cast<char>(code)); return; }
    if (code <= 0x7ff) {
        out.push_back(static_cast<char>(0xc0 | (code >> 6)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        return;
    }
    if (code <= 0xffff) {
        out.push_back(static_cast<char>(0xe0 | (code >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
        return;
    }
    out.push_back(static_cast<char>(0xf0 | (code >> 18)));
    out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3f)));
    out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
    out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
}

// Bounded recursive-descent reader for the mapping file only. It keeps nothing
// but the fingerprint keys and their db_track_id values, so unknown members and
// nested aggregate metadata stay untouched instead of being interpreted.
class JsonReader {
public:
    explicit JsonReader(std::string_view text) : text_(text) {}
    std::vector<MappingIds> mapping_ids(std::size_t max_entries) {
        std::vector<MappingIds> result;
        skip_ws();
        expect('{');
        skip_ws();
        if (peek() == '}') { ++at_; return result; }
        while (true) {
            const auto key = parse_string();
            skip_ws();
            expect(':');
            skip_ws();
            if (key == "tracks") read_tracks(result, max_entries);
            else skip_value(0);
            skip_ws();
            if (peek() == ',') { ++at_; skip_ws(); continue; }
            expect('}');
            break;
        }
        skip_ws();
        if (at_ != text_.size()) fail("trailing data");
        return result;
    }
private:
    [[noreturn]] void fail(const char* what) {
        throw std::runtime_error(std::string("iOpenPod.json: ") + what);
    }
    bool eof() const { return at_ >= text_.size(); }
    char peek() {
        if (eof()) fail("unexpected end");
        return text_[at_];
    }
    void skip_ws() {
        while (!eof()) {
            const auto ch = text_[at_];
            if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') { ++at_; continue; }
            break;
        }
    }
    void expect(char ch) {
        if (eof() || text_[at_] != ch) fail("unexpected token");
        ++at_;
    }
    std::uint32_t hex4() {
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            if (eof()) fail("truncated escape");
            const auto ch = text_[at_++];
            value <<= 4;
            if (ch >= '0' && ch <= '9') value |= static_cast<std::uint32_t>(ch - '0');
            else if (ch >= 'a' && ch <= 'f') value |= static_cast<std::uint32_t>(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') value |= static_cast<std::uint32_t>(ch - 'A' + 10);
            else fail("invalid escape");
        }
        return value;
    }
    std::string parse_string() {
        expect('"');
        std::string out;
        while (true) {
            if (eof()) fail("unterminated string");
            const auto ch = text_[at_++];
            if (ch == '"') break;
            if (ch != '\\') { out.push_back(ch); continue; }
            if (eof()) fail("truncated escape");
            const auto esc = text_[at_++];
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                auto code = hex4();
                if (code >= 0xd800 && code <= 0xdbff && at_ + 1 < text_.size() &&
                    text_[at_] == '\\' && text_[at_ + 1] == 'u') {
                    at_ += 2;
                    const auto low = hex4();
                    if (low >= 0xdc00 && low <= 0xdfff)
                        code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
                    else
                        fail("broken surrogate pair");
                }
                append_utf8(out, code);
                break;
            }
            default: fail("invalid escape");
            }
        }
        return out;
    }
    std::int64_t parse_integer() {
        bool negative = false;
        if (!eof() && (text_[at_] == '-' || text_[at_] == '+')) {
            negative = text_[at_] == '-';
            ++at_;
        }
        if (eof() || !std::isdigit(static_cast<unsigned char>(text_[at_]))) fail("expected a number");
        std::int64_t value = 0;
        while (!eof() && std::isdigit(static_cast<unsigned char>(text_[at_]))) {
            if (value > (INT64_MAX - 9) / 10) fail("number out of range");
            value = value * 10 + (text_[at_++] - '0');
        }
        if (!eof() && (text_[at_] == '.' || text_[at_] == 'e' || text_[at_] == 'E'))
            fail("expected an integer");
        return negative ? -value : value;
    }
    // Unknown members may carry floats (source_mtime), so skipping must accept
    // the full JSON number form while db_track_id stays strictly integral.
    void skip_number() {
        if (!eof() && (text_[at_] == '-' || text_[at_] == '+')) ++at_;
        bool digits = false;
        while (!eof() && std::isdigit(static_cast<unsigned char>(text_[at_]))) { ++at_; digits = true; }
        if (!digits) fail("expected a number");
        if (!eof() && text_[at_] == '.') {
            ++at_;
            bool fraction = false;
            while (!eof() && std::isdigit(static_cast<unsigned char>(text_[at_]))) { ++at_; fraction = true; }
            if (!fraction) fail("invalid number");
        }
        if (!eof() && (text_[at_] == 'e' || text_[at_] == 'E')) {
            ++at_;
            if (!eof() && (text_[at_] == '-' || text_[at_] == '+')) ++at_;
            bool exponent = false;
            while (!eof() && std::isdigit(static_cast<unsigned char>(text_[at_]))) { ++at_; exponent = true; }
            if (!exponent) fail("invalid number");
        }
    }
    void literal(std::string_view word) {
        if (text_.substr(at_, word.size()) != word) fail("invalid literal");
        at_ += word.size();
    }
    void skip_value(int depth) {
        if (depth > 64) fail("nesting too deep");
        skip_ws();
        switch (peek()) {
        case '{':
            ++at_;
            skip_ws();
            if (peek() == '}') { ++at_; return; }
            while (true) {
                (void)parse_string();
                skip_ws();
                expect(':');
                skip_value(depth + 1);
                skip_ws();
                if (peek() == ',') { ++at_; skip_ws(); continue; }
                expect('}');
                return;
            }
        case '[':
            ++at_;
            skip_ws();
            if (peek() == ']') { ++at_; return; }
            while (true) {
                skip_value(depth + 1);
                skip_ws();
                if (peek() == ',') { ++at_; skip_ws(); continue; }
                expect(']');
                return;
            }
        case '"': (void)parse_string(); return;
        case 't': literal("true"); return;
        case 'f': literal("false"); return;
        case 'n': literal("null"); return;
        default: skip_number(); return;
        }
    }
    // One mapping entry: prefer "db_track_id", fall back to the legacy "db_id".
    std::uint64_t read_entry_id() {
        std::uint64_t id = 0;
        bool found = false;
        skip_ws();
        expect('{');
        skip_ws();
        if (peek() == '}') { ++at_; return 0; }
        while (true) {
            const auto key = parse_string();
            skip_ws();
            expect(':');
            skip_ws();
            if (key == "db_track_id" || (key == "db_id" && !found)) {
                const auto value = parse_integer();
                if (value < 0) fail("negative db_track_id");
                id = static_cast<std::uint64_t>(value);
                found = true;
            } else {
                skip_value(0);
            }
            skip_ws();
            if (peek() == ',') { ++at_; skip_ws(); continue; }
            expect('}');
            return id;
        }
    }
    void read_tracks(std::vector<MappingIds>& result, std::size_t max_entries) {
        skip_ws();
        expect('{');
        skip_ws();
        if (peek() == '}') { ++at_; return; }
        std::size_t entries = 0;
        while (true) {
            MappingIds ids;
            ids.fingerprint = parse_string();
            skip_ws();
            expect(':');
            skip_ws();
            expect('[');
            skip_ws();
            if (peek() == ']') {
                ++at_;
            } else {
                while (true) {
                    if (++entries > max_entries) fail("too many mapping entries");
                    const auto id = read_entry_id();
                    if (id) ids.db_track_ids.push_back(id);
                    skip_ws();
                    if (peek() == ',') { ++at_; skip_ws(); continue; }
                    expect(']');
                    break;
                }
            }
            result.push_back(std::move(ids));
            skip_ws();
            if (peek() == ',') { ++at_; skip_ws(); continue; }
            expect('}');
            return;
        }
    }
    std::string_view text_;
    std::size_t at_ = 0;
};
} // namespace

std::vector<MappingIds> parse_mapping_json(std::string_view json, std::size_t max_entries) {
    if (json.size() > 256ULL * 1024 * 1024)
        throw std::runtime_error("iOpenPod.json exceeds the byte budget");
    JsonReader reader(json);
    return reader.mapping_ids(max_entries);
}

std::optional<std::vector<MappingIds>> read_mapping_db_track_ids(const std::filesystem::path& file,
                                                                std::uintmax_t max_bytes) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return std::nullopt;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > max_bytes) return std::nullopt;
    std::ifstream input(file, std::ios::binary);
    if (!input) return std::nullopt;
    std::string text(static_cast<std::size_t>(size), '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (input.gcount() != static_cast<std::streamsize>(text.size())) return std::nullopt;
    return parse_mapping_json(text);
}

std::optional<std::filesystem::path> resolve_device_track_path(const std::filesystem::path& device_root,
                                                              std::string_view location) {
    auto text = trim_unicode_whitespace(location);
    if (text.empty()) return std::nullopt;
    if (text.size() >= 7 && iequals(std::string_view(text).substr(0, 7), "file://")) {
        // urlparse().path: drop the authority, percent-decode the path part.
        const auto rest = std::string_view(text).substr(7);
        const auto slash = rest.find('/');
        std::string decoded;
        for (std::size_t i = slash == std::string_view::npos ? rest.size() : slash; i < rest.size(); ++i) {
            if (rest[i] != '%' || i + 2 >= rest.size()) { decoded.push_back(rest[i]); continue; }
            const auto digit = [](char ch) {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
            };
            const auto high = digit(rest[i + 1]), low = digit(rest[i + 2]);
            if (high < 0 || low < 0) { decoded.push_back(rest[i]); continue; }
            decoded.push_back(static_cast<char>((high << 4) | low));
            i += 2;
        }
        text = trim_unicode_whitespace(decoded);
        if (text.empty()) return std::nullopt;
    }
    if (text.find('\0') != std::string::npos) return std::nullopt;
    for (auto& ch : text) if (ch == '\\') ch = '/';
    if (text.rfind("//", 0) == 0) return std::nullopt;
    const bool windows_drive = text.size() >= 2 &&
        std::isalpha(static_cast<unsigned char>(text[0])) && text[1] == ':';
    if (text.find(':') != std::string::npos && !windows_drive)
        for (auto& ch : text) if (ch == ':') ch = '/';
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto end = text.find('/', start);
        parts.push_back(text.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    std::size_t marker = parts.size();
    for (std::size_t i = 0; i < parts.size(); ++i)
        if (iequals(parts[i], "ipod_control")) { marker = i; break; }
    std::vector<std::string> candidate;
    if (marker == parts.size()) {
        // Relative locations are accepted; absolute ones without the marker are not.
        if ((!text.empty() && text.front() == '/') || windows_drive) return std::nullopt;
        candidate = parts;
    } else {
        candidate.assign(parts.begin() + static_cast<std::ptrdiff_t>(marker), parts.end());
    }
    if (candidate.size() < 2) return std::nullopt;
    if (!iequals(candidate[0], "ipod_control") || !iequals(candidate[1], "music")) return std::nullopt;
    std::filesystem::path relative;
    for (const auto& part : candidate) {
        if (part.empty() || part == "." || part == "..") return std::nullopt;
        if (part.find(':') != std::string::npos) return std::nullopt;
        relative /= path_from_utf8(part);
    }
    const auto joined = device_root / relative;
    // Reject links that leave the device, like resolve_device_path does.
    std::error_code error;
    const auto resolved = std::filesystem::weakly_canonical(joined, error);
    if (!error) {
        std::error_code root_error;
        const auto root = std::filesystem::weakly_canonical(device_root, root_error);
        if (!root_error) {
            const auto relative_to_root = resolved.lexically_relative(root);
            const auto text_form = relative_to_root.generic_string();
            if (text_form.empty() || text_form == ".." || text_form.rfind("../", 0) == 0)
                return std::nullopt;
        }
    }
    return joined;
}

std::string IntegrityReport::summary() const {
    if (is_clean()) return "Integrity check passed \xE2\x80\x94 all data is consistent.";
    std::vector<std::string> parts;
    if (!missing_files.empty())
        parts.push_back(std::to_string(missing_files.size()) + " tracks in DB but file missing on iPod");
    if (!stale_mappings.empty())
        parts.push_back(std::to_string(stale_mappings.size()) + " stale entries in iOpenPod.json");
    if (!orphan_files.empty())
        parts.push_back(std::to_string(orphan_files.size()) + " orphan files on iPod (not in DB)");
    if (mapping_rebuild_required) parts.push_back("iOpenPod.json needs a guarded rebuild");
    if (!errors.empty()) parts.push_back(std::to_string(errors.size()) + " errors");
    if (truncated) parts.push_back("report truncated at the issue budget");
    std::string text = "Integrity issues found: ";
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) text += ", ";
        text += parts[i];
    }
    return text;
}


IntegrityReport check_device_integrity(const std::filesystem::path& device_root, IntegrityLimits limits,
                                       std::stop_token stop) {
    IntegrityReport report;
    std::error_code error;
    if (!std::filesystem::is_directory(device_root, error) || error) {
        report.errors.push_back("Device root is missing or not a directory");
        return report;
    }
    std::optional<DatabaseContent> database;
    try {
        database.emplace(read_database_file(device_root / "iPod_Control" / "iTunes" / "iTunesDB"));
    } catch (const std::exception& failure) {
        report.errors.push_back(std::string("Could not read the iTunesDB: ") + failure.what());
        return report;
    }
    if (database->tracks.size() > limits.tracks) {
        report.errors.push_back("The iTunesDB holds more tracks than the check budget allows");
        return report;
    }
    const auto number = [&database](const RecordIndex& record, std::string_view name) -> std::uint64_t {
        const auto value = database->field(record, name);
        if (!value || !std::holds_alternative<std::uint64_t>(*value)) return 0;
        return std::get<std::uint64_t>(*value);
    };
    // A. iTunesDB -> filesystem: every Location must name a readable file.
    std::vector<char> existing(database->tracks.size(), 1);
    for (std::size_t i = 0; i < database->tracks.size() && !report.truncated; ++i) {
        check(stop);
        MissingIntegrityFile missing;
        for (const auto& object : database->tracks[i].metadata) {
            if (!object.type || !object.text) continue;
            if (*object.type == 2) {
                if (missing.location.empty()) missing.location = *object.text;
            } else if (*object.type == 1 && missing.title.empty()) {
                missing.title = *object.text;
            }
        }
        if (missing.location.empty()) continue;
        const auto expected = resolve_device_track_path(device_root, missing.location);
        if (!expected) continue; // unresolvable locations are skipped, not reported
        std::error_code file_error;
        if (std::filesystem::is_regular_file(*expected, file_error)) continue;
        file_error.clear();
        if (report.missing_files.size() >= limits.issues) { report.truncated = true; break; }
        missing.track_id = static_cast<std::uint32_t>(number(database->tracks[i].chunk, "track_id"));
        missing.db_track_id = number(database->tracks[i].chunk, "db_track_id");
        missing.expected = *expected;
        existing[i] = 0;
        report.missing_files.push_back(std::move(missing));
    }
    // B. iOpenPod.json -> iTunesDB: every mapped db_track_id must still exist.
    std::set<std::uint64_t> valid_ids;
    for (std::size_t i = 0; i < database->tracks.size(); ++i) {
        if (!existing[i]) continue;
        const auto id = number(database->tracks[i].chunk, "db_track_id");
        if (id) valid_ids.insert(id);
    }
    const auto mapping_file = device_root / "iPod_Control" / "iTunes" / "iOpenPod.json";
    if (std::filesystem::is_regular_file(mapping_file, error)) {
        error.clear();
        std::optional<std::vector<MappingIds>> mapping;
        try {
            mapping = read_mapping_db_track_ids(mapping_file);
        } catch (const std::exception&) {
            mapping = std::nullopt;
        }
        if (!mapping) {
            report.mapping_rebuild_required = true;
        } else {
            for (const auto& entry : *mapping) {
                for (const auto id : entry.db_track_ids) {
                    if (valid_ids.count(id)) continue;
                    if (report.stale_mappings.size() >= limits.issues) { report.truncated = true; break; }
                    report.stale_mappings.push_back({entry.fingerprint, id});
                }
                if (report.truncated) break;
            }
        }
    } else {
        error.clear();
    }
    // C. filesystem -> iTunesDB: media in F## folders that no track references.
    std::set<std::string> referenced;
    for (const auto& record : database->tracks) {
        std::string location;
        for (const auto& object : record.metadata)
            if (object.type && *object.type == 2 && object.text) { location = *object.text; break; }
        if (location.empty()) continue;
        const auto resolved = resolve_device_track_path(device_root, location);
        if (resolved) referenced.insert(path_key(*resolved));
    }
    const auto music = device_root / "iPod_Control" / "Music";
    if (!std::filesystem::is_directory(music, error)) {
        error.clear();
        return report;
    }
    std::vector<std::filesystem::path> folders;
    for (std::filesystem::directory_iterator it(music, std::filesystem::directory_options::skip_permission_denied,
                                                error), end; it != end; it.increment(error)) {
        std::error_code local;
        if (!it->is_directory(local) || local) { local.clear(); continue; }
        if (!is_music_folder(it->path().filename().string())) continue;
        folders.push_back(it->path());
    }
    if (error) {
        report.errors.push_back("Could not scan the iPod music directory");
        error.clear();
    }
    std::sort(folders.begin(), folders.end());
    std::size_t scanned = 0;
    for (const auto& folder : folders) {
        check(stop);
        std::error_code local;
        for (std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::skip_permission_denied,
                                                    local), end; it != end; it.increment(local)) {
            if (++scanned > limits.scanned_files) { report.truncated = true; break; }
            std::error_code file_error;
            if (!it->is_regular_file(file_error) || file_error) { file_error.clear(); continue; }
            if (is_appledouble_sidecar(it->path())) continue;
            if (!media_extension(it->path().extension().string())) continue;
            if (referenced.count(path_key(it->path()))) continue;
            if (report.orphan_files.size() >= limits.issues) { report.truncated = true; break; }
            report.orphan_files.push_back(it->path());
        }
        if (local) {
            report.errors.push_back("Could not scan an iPod music folder");
            local.clear();
        }
        if (report.truncated) break;
    }
    std::sort(report.orphan_files.begin(), report.orphan_files.end());
    return report;
}


} // namespace deintunes::ipod
