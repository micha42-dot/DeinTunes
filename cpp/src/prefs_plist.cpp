// SPDX-License-Identifier: MIT
// EstimatedDeviceTotals and the XML property-list writer of the protective
// path. Reference: retained iOpenPod sync/itunes_prefs.py.
#include "deintunes/ipod/prefs_plist.hpp"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace deintunes::ipod {
namespace {

// plistlib's XML layout: one tab per level, keys sorted, "<array/>" for empty
// arrays, and base64 lines that hold (76 - 8 * level) / 4 * 3 source bytes.
constexpr std::string_view kHeader =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
    "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n";

// The sixteen empty arrays iTunes expects (itunes_prefs.py:618-635), in the
// order plistlib writes them after sorting.
constexpr std::string_view kStandardArrays[] = {
    "AudiobookPlaylistIDs", "AudiobookTrackIDs", "MoviePlaylistIDs", "MovieTrackIDs",
    "MusicAlbumIDs",        "MusicArtistIDs",    "MusicGenreNames",  "MusicPlaylistIDs",
    "MusicTrackIDs",        "PodcastChannelIDs", "PodcastPlaylistIDs", "PodcastTrackIDs",
    "TVShowAlbumIDs",       "TVShowNames",       "TVShowPlaylistIDs", "TVShowTrackIDs",
};

bool is_space(char value) { return value == ' ' || value == '\t' || value == '\n' || value == '\r'; }

// plistlib._escape: line endings become "\n", then &, < and > are escaped.
std::string escape_text(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (std::size_t index = 0; index < value.size(); ++index) {
        const char current = value[index];
        if (current == '\r') {
            if (index + 1 < value.size() && value[index + 1] == '\n') ++index;
            out.push_back('\n');
        } else if (current == '&') {
            out += "&amp;";
        } else if (current == '<') {
            out += "&lt;";
        } else if (current == '>') {
            out += "&gt;";
        } else {
            out.push_back(current);
        }
    }
    return out;
}

// Inverse of escape_text for the three entities plistlib emits.
std::string unescape_text(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (std::size_t index = 0; index < value.size();) {
        if (value[index] == '&') {
            if (value.substr(index).starts_with("&amp;")) { out.push_back('&'); index += 5; continue; }
            if (value.substr(index).starts_with("&lt;")) { out.push_back('<'); index += 4; continue; }
            if (value.substr(index).starts_with("&gt;")) { out.push_back('>'); index += 4; continue; }
            if (value.substr(index).starts_with("&quot;")) { out.push_back('"'); index += 6; continue; }
            if (value.substr(index).starts_with("&apos;")) { out.push_back('\''); index += 6; continue; }
        }
        out.push_back(value[index]);
        ++index;
    }
    return out;
}

constexpr char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

// binascii.b2a_base64 for one chunk: alphabet with '=' padding, no line breaks.
std::string base64_chunk(std::span<const std::uint8_t> bytes) {
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    std::size_t index = 0;
    for (; index + 3 <= bytes.size(); index += 3) {
        const std::uint32_t value = (static_cast<std::uint32_t>(bytes[index]) << 16) |
                                    (static_cast<std::uint32_t>(bytes[index + 1]) << 8) |
                                    static_cast<std::uint32_t>(bytes[index + 2]);
        out.push_back(kBase64[(value >> 18) & 0x3F]);
        out.push_back(kBase64[(value >> 12) & 0x3F]);
        out.push_back(kBase64[(value >> 6) & 0x3F]);
        out.push_back(kBase64[value & 0x3F]);
    }
    const auto rest = bytes.size() - index;
    if (rest == 1) {
        const std::uint32_t value = static_cast<std::uint32_t>(bytes[index]) << 16;
        out.push_back(kBase64[(value >> 18) & 0x3F]);
        out.push_back(kBase64[(value >> 12) & 0x3F]);
        out += "==";
    } else if (rest == 2) {
        const std::uint32_t value = (static_cast<std::uint32_t>(bytes[index]) << 16) |
                                    (static_cast<std::uint32_t>(bytes[index + 1]) << 8);
        out.push_back(kBase64[(value >> 18) & 0x3F]);
        out.push_back(kBase64[(value >> 12) & 0x3F]);
        out.push_back(kBase64[(value >> 6) & 0x3F]);
        out.push_back('=');
    }
    return out;
}

int base64_value(char symbol) {
    if (symbol >= 'A' && symbol <= 'Z') return symbol - 'A';
    if (symbol >= 'a' && symbol <= 'z') return symbol - 'a' + 26;
    if (symbol >= '0' && symbol <= '9') return symbol - '0' + 52;
    if (symbol == '+') return 62;
    if (symbol == '/') return 63;
    return -1;
}

std::vector<std::uint8_t> base64_decode(std::string_view text) {
    std::vector<std::uint8_t> out;
    std::uint32_t buffer = 0;
    int bits = 0;
    for (const char symbol : text) {
        const int value = base64_value(symbol);
        if (value < 0) continue;
        buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

struct Node {
    enum class Kind { dictionary, array, string, integer, real, boolean, data, date };
    Kind kind = Kind::string;
    std::string text;                                  // string, real, date, integer digits
    std::int64_t integer = 0;
    bool boolean = false;
    std::vector<std::uint8_t> data;
    std::vector<std::pair<std::string, Node>> entries; // dictionary, in file order
    std::vector<Node> items;                           // array

    static Node integer_node(std::int64_t value) {
        Node node;
        node.kind = Kind::integer;
        node.integer = value;
        return node;
    }
    static Node boolean_node(bool value) {
        Node node;
        node.kind = Kind::boolean;
        node.boolean = value;
        return node;
    }
    static Node data_node(std::span<const std::uint8_t> bytes) {
        Node node;
        node.kind = Kind::data;
        node.data.assign(bytes.begin(), bytes.end());
        return node;
    }
    static Node array_node() {
        Node node;
        node.kind = Kind::array;
        return node;
    }
    static Node dictionary_node() {
        Node node;
        node.kind = Kind::dictionary;
        return node;
    }
    // Value of `key`, or nullptr.
    const Node* find(std::string_view key) const {
        for (const auto& [name, value] : entries)
            if (name == key) return &value;
        return nullptr;
    }
    void set(std::string key, Node value) {
        for (auto& [name, existing] : entries)
            if (name == key) { existing = std::move(value); return; }
        entries.emplace_back(std::move(key), std::move(value));
    }
};

// Recursive-descent reader for the XML subset plistlib writes. Unknown
// elements, missing closers and truncated input raise std::invalid_argument.
class Reader {
public:
    explicit Reader(std::string_view text) : text_(text) {}

    // Skips the XML declaration and DOCTYPE, then returns the <plist> payload.
    Node document() {
        skip("<plist", ">");
        Node value = element();
        skip("</plist", ">");
        return value;
    }

private:
    void skip_space() {
        while (at_ < text_.size() && is_space(text_[at_])) ++at_;
    }
    bool starts_with(std::string_view token) const { return text_.substr(at_).starts_with(token); }
    // Consumes `open`..`close` inclusive when the input starts with `open`;
    // declarations and the DOCTYPE are skipped on the way.
    void skip(std::string_view open, std::string_view close) {
        for (;;) {
            skip_space();
            if (starts_with("<?") || starts_with("<!")) {
                const auto end = text_.find('>', at_);
                if (end == std::string_view::npos) throw std::invalid_argument("unterminated plist header");
                at_ = end + 1;
                continue;
            }
            if (!starts_with(open)) return;
            const auto end = text_.find(close, at_ + open.size());
            if (end == std::string_view::npos) throw std::invalid_argument("unterminated plist header");
            at_ = end + close.size();
            return;
        }
    }
    std::string name() {
        const auto begin = at_;
        while (at_ < text_.size() &&
               (std::isalnum(static_cast<unsigned char>(text_[at_])) || text_[at_] == '_'))
            ++at_;
        if (begin == at_) throw std::invalid_argument("empty property-list element name");
        return std::string(text_.substr(begin, at_ - begin));
    }
    // Text up to `close`, unescaped.
    std::string close_of(std::string_view close) {
        const auto end = text_.find(close, at_);
        if (end == std::string_view::npos) throw std::invalid_argument("unterminated property-list element");
        const auto body = text_.substr(at_, end - at_);
        at_ = end + close.size();
        return unescape_text(body);
    }
    // True for "/>", false for ">", anything else is malformed.
    bool empty_element() {
        skip_space();
        if (starts_with("/>")) { at_ += 2; return true; }
        if (starts_with(">")) { ++at_; return false; }
        throw std::invalid_argument("malformed property-list element");
    }
    Node element();

    std::string_view text_;
    std::size_t at_ = 0;
};
Node Reader::element() {
    skip_space();
    if (!starts_with("<")) throw std::invalid_argument("expected a property-list element");
    ++at_;
    const auto tag = name();
    const bool empty = empty_element();
    if (tag == "dict") {
        auto node = Node::dictionary_node();
        if (empty) return node;
        for (;;) {
            skip_space();
            if (starts_with("</dict")) { at_ += 7; return node; }
            if (!starts_with("<key")) throw std::invalid_argument("expected <key> in a dictionary");
            at_ += 4;
            if (empty_element()) throw std::invalid_argument("empty <key> element");
            auto key = close_of("</key>");
            node.entries.emplace_back(std::move(key), element());
        }
    }
    if (tag == "array") {
        auto node = Node::array_node();
        if (empty) return node;
        for (;;) {
            skip_space();
            if (starts_with("</array")) { at_ += 8; return node; }
            node.items.push_back(element());
        }
    }
    if (tag == "true" || tag == "false") {
        auto node = Node::boolean_node(tag == "true");
        if (!empty) close_of(std::string("</") + tag + ">");
        return node;
    }
    if (tag == "data") {
        auto node = Node::data_node({});
        if (!empty) node.data = base64_decode(close_of("</data>"));
        return node;
    }
    if (tag == "integer" || tag == "real" || tag == "date" || tag == "string") {
        if (empty) throw std::invalid_argument("empty property-list scalar");
        auto body = close_of(std::string("</") + tag + ">");
        if (tag == "integer") {
            auto node = Node::integer_node(0);
            try {
                std::size_t used = 0;
                node.integer = std::stoll(body, &used);
                if (used != body.size()) throw std::invalid_argument("trailing characters");
            } catch (const std::exception&) {
                throw std::invalid_argument("malformed <integer>");
            }
            return node;
        }
        auto node = Node{};
        node.kind = tag == "real" ? Node::Kind::real : tag == "date" ? Node::Kind::date : Node::Kind::string;
        node.text = std::move(body);
        return node;
    }
    throw std::invalid_argument("unsupported property-list element <" + tag + ">");
}

void write_line(std::string& out, int level, std::string_view text) {
    out.append(static_cast<std::size_t>(level), '\t');
    out += text;
    out.push_back('\n');
}

void write_value(std::string& out, const Node& node, int level);

// plistlib's write_bytes: the element on its own line, base64 at the element's
// level with max(16, 76 - 8 * level) characters per line.
void write_data(std::string& out, std::span<const std::uint8_t> bytes, int level) {
    write_line(out, level, "<data>");
    const auto width = static_cast<std::size_t>(std::max(16, 76 - 8 * level));
    const auto chunk = (width / 4) * 3;
    for (std::size_t offset = 0; offset < bytes.size(); offset += chunk) {
        const auto length = std::min(chunk, bytes.size() - offset);
        write_line(out, level, base64_chunk(bytes.subspan(offset, length)));
    }
    write_line(out, level, "</data>");
}

void write_value(std::string& out, const Node& node, int level) {
    switch (node.kind) {
    case Node::Kind::dictionary: {
        if (node.entries.empty()) { write_line(out, level, "<dict/>"); return; }
        write_line(out, level, "<dict>");
        auto sorted = node.entries;
        std::sort(sorted.begin(), sorted.end(),
                  [](const auto& left, const auto& right) { return left.first < right.first; });
        for (const auto& [key, value] : sorted) {
            write_line(out, level + 1, "<key>" + escape_text(key) + "</key>");
            write_value(out, value, level + 1);
        }
        write_line(out, level, "</dict>");
        return;
    }
    case Node::Kind::array:
        if (node.items.empty()) { write_line(out, level, "<array/>"); return; }
        write_line(out, level, "<array>");
        for (const auto& item : node.items) write_value(out, item, level + 1);
        write_line(out, level, "</array>");
        return;
    case Node::Kind::string:
        write_line(out, level, "<string>" + escape_text(node.text) + "</string>");
        return;
    case Node::Kind::integer:
        write_line(out, level, "<integer>" + std::to_string(node.integer) + "</integer>");
        return;
    case Node::Kind::real:
        write_line(out, level, "<real>" + node.text + "</real>");
        return;
    case Node::Kind::date:
        write_line(out, level, "<date>" + node.text + "</date>");
        return;
    case Node::Kind::boolean:
        write_line(out, level, node.boolean ? "<true/>" : "<false/>");
        return;
    case Node::Kind::data:
        write_data(out, node.data, level);
        return;
    }
}

std::string serialize(const Node& root) {
    std::string out(kHeader);
    write_line(out, 0, "<plist version=\"1.0\">");
    write_value(out, root, 0);
    write_line(out, 0, "</plist>");
    return out;
}



// _build_device_totals (itunes_prefs.py:257-361). The writer sorts the keys, so
// the insertion order here only documents the reference dict.
Node totals_node(const DeviceTotalsInput& input) {
    const auto other = std::max<std::int64_t>(
        0, input.total_disk_bytes - input.free_disk_bytes - input.total_music_bytes);
    const auto video_bytes = input.video_bytes + input.tv_show_bytes + input.music_video_bytes;
    const auto video_seconds = input.video_seconds + input.tv_show_seconds + input.music_video_seconds;
    const auto video_tracks = input.video_tracks + input.tv_show_tracks + input.music_video_tracks;
    auto node = Node::dictionary_node();
    const auto put = [&node](std::string_view key, std::int64_t value) {
        node.set(std::string(key), Node::integer_node(value));
    };
    const auto put_flag = [&node](std::string_view key, bool value) {
        node.set(std::string(key), Node::boolean_node(value));
    };
    put("freeDiskBytes", input.free_disk_bytes);
    put("otherDiskBytes", other);
    put("reservedDiskBytes", 0);
    put_flag("supportsApplications", false);
    put_flag("supportsAudio", true);
    put_flag("supportsBooks", false);
    put_flag("supportsGames", true);
    put_flag("supportsPhotos", input.supports_photos);
    put_flag("supportsVideos", input.supports_videos);
    put("totalAlertToneBytes", 0);
    put("totalAlertToneSeconds", 0);
    put("totalAlertToneTracks", 0);
    put("totalApplicationBytes", 0);
    put("totalApplications", 0);
    put("totalAudioBytes", input.total_music_bytes);
    put("totalAudioSeconds", input.total_music_seconds);
    put("totalAudioTracks", input.track_count);
    put("totalAudiobookBytes", input.audiobook_bytes);
    put("totalAudiobookSeconds", input.audiobook_seconds);
    put("totalAudiobookTracks", input.audiobook_tracks);
    put("totalBookBytes", 0);
    put("totalBookTracks", 0);
    put("totalBookletBytes", 0);
    put("totalBookletTracks", 0);
    put("totalDiskBytes", input.total_disk_bytes);
    put("totalGameBytes", 0);
    put("totalGames", 0);
    put("totalITunesUBytes", 0);
    put("totalITunesUSeconds", 0);
    put("totalITunesUTracks", 0);
    put("totalMovieBytes", input.video_bytes);
    put("totalMovieRentalBytes", 0);
    put("totalMovieRentalSeconds", 0);
    put("totalMovieRentalTracks", 0);
    put("totalMovieSeconds", input.video_seconds);
    put("totalMovieTracks", input.video_tracks);
    put("totalMusicBytes", input.total_music_bytes);
    put("totalMusicSeconds", input.total_music_seconds);
    put("totalMusicTracks", input.track_count);
    put("totalMusicVideoBytes", input.music_video_bytes);
    put("totalMusicVideoSeconds", input.music_video_seconds);
    put("totalMusicVideoTracks", input.music_video_tracks);
    put("totalPhotoBytes", input.total_photo_bytes);
    put("totalPhotos", input.total_photos);
    put("totalPodcastBytes", input.podcast_bytes);
    put("totalPodcastSeconds", input.podcast_seconds);
    put("totalPodcastTracks", input.podcast_tracks);
    put("totalRingtoneBytes", 0);
    put("totalRingtoneSeconds", 0);
    put("totalRingtoneTracks", 0);
    put("totalSystemBytes", 0);
    put("totalTVShowBytes", input.tv_show_bytes);
    put("totalTVShowRentalBytes", 0);
    put("totalTVShowRentalSeconds", 0);
    put("totalTVShowRentalTracks", 0);
    put("totalTVShowSeconds", input.tv_show_seconds);
    put("totalTVShowTracks", input.tv_show_tracks);
    put("totalVideoBytes", video_bytes);
    put("totalVideoSeconds", video_seconds);
    put("totalVideoTracks", video_tracks);
    put("totalVoiceMemoBytes", 0);
    put("totalVoiceMemoSeconds", 0);
    put("totalVoiceMemoTracks", 0);
    return node;
}

// Reads one key of a totals dictionary; a foreign type keeps the default.
std::int64_t integer_of(const Node& dictionary, std::string_view key, std::int64_t fallback) {
    const auto* node = dictionary.find(key);
    return node && node->kind == Node::Kind::integer ? node->integer : fallback;
}
bool flag_of(const Node& dictionary, std::string_view key, bool fallback) {
    const auto* node = dictionary.find(key);
    return node && node->kind == Node::Kind::boolean ? node->boolean : fallback;
}

} // namespace

double DeviceTotals::music_pct() const noexcept {
    if (total_disk_bytes == 0) return 0.0;
    return static_cast<double>(total_music_bytes) / static_cast<double>(total_disk_bytes) * 100.0;
}

std::optional<DeviceTotals> parse_device_totals(std::string_view plist_xml) {
    // _parse_plist (itunes_prefs.py:221-254): a missing or foreign dictionary
    // means "no totals", never guessed ones.
    if (plist_xml.empty()) return std::nullopt;
    Node root;
    try {
        Reader reader(plist_xml);
        root = reader.document();
    } catch (const std::exception&) {
        return std::nullopt;
    }
    if (root.kind != Node::Kind::dictionary) return std::nullopt;
    const auto* totals = root.find("EstimatedDeviceTotals");
    if (!totals || totals->kind != Node::Kind::dictionary) return std::nullopt;
    DeviceTotals out;
    out.total_disk_bytes = integer_of(*totals, "totalDiskBytes", 0);
    out.free_disk_bytes = integer_of(*totals, "freeDiskBytes", 0);
    out.other_disk_bytes = integer_of(*totals, "otherDiskBytes", 0);
    out.total_music_tracks = integer_of(*totals, "totalMusicTracks", 0);
    out.total_music_bytes = integer_of(*totals, "totalMusicBytes", 0);
    out.total_music_seconds = integer_of(*totals, "totalMusicSeconds", 0);
    out.total_audio_tracks = integer_of(*totals, "totalAudioTracks", 0);
    out.total_audio_bytes = integer_of(*totals, "totalAudioBytes", 0);
    out.total_audio_seconds = integer_of(*totals, "totalAudioSeconds", 0);
    out.total_video_tracks = integer_of(*totals, "totalVideoTracks", 0);
    out.total_video_bytes = integer_of(*totals, "totalVideoBytes", 0);
    out.total_podcast_tracks = integer_of(*totals, "totalPodcastTracks", 0);
    out.total_podcast_bytes = integer_of(*totals, "totalPodcastBytes", 0);
    out.total_photos = integer_of(*totals, "totalPhotos", 0);
    out.total_photo_bytes = integer_of(*totals, "totalPhotoBytes", 0);
    out.supports_audio = flag_of(*totals, "supportsAudio", true);
    out.supports_video = flag_of(*totals, "supportsVideos", false);
    out.supports_photos = flag_of(*totals, "supportsPhotos", false);
    out.supports_games = flag_of(*totals, "supportsGames", false);
    return out;
}

std::optional<DeviceTotals> read_device_totals(const std::filesystem::path& device_root,
                                               std::uintmax_t max_bytes) {
    const auto file = device_root / "iPod_Control" / "iTunes" / "iTunesPrefs.plist";
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return std::nullopt;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > max_bytes) return std::nullopt;
    std::string text(static_cast<std::size_t>(size), '\0');
    std::ifstream input(file, std::ios::binary);
    if (!input) return std::nullopt;
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (input.gcount() != static_cast<std::streamsize>(text.size())) return std::nullopt;
    return parse_device_totals(text);
}

std::string build_itunes_prefs_plist(std::string_view existing_xml,
                                     std::span<const std::uint8_t> protected_prefs,
                                     const DeviceTotalsInput& totals) {
    // protect_from_itunes (itunes_prefs.py:605-637): every existing key stays,
    // the protected binary becomes "iPodPrefs", the totals are rebuilt and the
    // sixteen standard arrays exist afterwards.
    Node root = Node::dictionary_node();
    if (!existing_xml.empty()) {
        Reader reader(existing_xml);
        root = reader.document();
        if (root.kind != Node::Kind::dictionary)
            throw std::invalid_argument("iTunesPrefs.plist carries no dictionary");
    }
    root.set("iPodPrefs", Node::data_node(protected_prefs));
    root.set("EstimatedDeviceTotals", totals_node(totals));
    for (const auto key : kStandardArrays)
        if (root.find(key) == nullptr) root.set(std::string(key), Node::array_node());
    return serialize(root);
}

} // namespace deintunes::ipod
