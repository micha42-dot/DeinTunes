// SPDX-License-Identifier: MIT
// iTunesPrefs reader and protective writer (reference: sync/itunes_prefs.py).
#include "deintunes/ipod/device_prefs.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void put_string(Bytes& bytes, std::size_t offset, const std::string& value) {
    for (std::size_t i = 0; i < 64; ++i) bytes[offset + i] = 0;
    const auto length = value.size() < 63 ? value.size() : 63;
    for (std::size_t i = 0; i < length; ++i) bytes[offset + i] = static_cast<std::uint8_t>(value[i]);
}
const std::array<std::uint8_t, 8> kIdA{0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
const std::array<std::uint8_t, 8> kIdB{0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF, 0x01, 0x02};
// One frpd buffer shaped like a real iTunesPrefs.
Bytes fixture_prefs(std::uint8_t sync_mode, std::uint8_t auto_open, std::uint8_t setup_done,
                    const std::array<std::uint8_t, 8>& id, std::size_t size = 1232,
                    const std::string& user = "alice", const std::string& host = "mac") {
    Bytes bytes(size, 0);
    bytes[0] = 'f'; bytes[1] = 'r'; bytes[2] = 'p'; bytes[3] = 'd';
    bytes[8] = setup_done;
    bytes[9] = auto_open;
    bytes[10] = sync_mode;
    bytes[11] = 0x01;
    for (std::size_t i = 0; i < 8; ++i) bytes[12 + i] = id[i];
    if (size > 31) bytes[31] = 0x01;
    if (size > 34) bytes[34] = 0x01;
    if (size >= 384 + 128) {
        put_string(bytes, 384, user);
        put_string(bytes, 448, host);
    }
    return bytes;
}
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-prefs-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
void write_file(const std::filesystem::path& file, const Bytes& bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot write test file");
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
std::filesystem::path make_device(const std::filesystem::path& base) {
    const auto root = base / "ipod";
    std::filesystem::create_directories(root / "iPod_Control" / "iTunes");
    Bytes database(0x50, 0);
    database[0] = 'm'; database[1] = 'h'; database[2] = 'b'; database[3] = 'd';
    for (std::size_t i = 0; i < 8; ++i) database[0x48 + i] = kIdB[i];
    write_file(root / "iPod_Control" / "iTunes" / "iTunesDB", database);
    return root;
}

void checks() {
    // ── Parse a well-formed frpd buffer. ──
    {
        const auto bytes = fixture_prefs(0x00, 0x00, 0x01, kIdA);
        const auto prefs = parse_itunes_prefs(bytes);
        require(prefs.valid, "A valid frpd buffer was rejected");
        require(prefs.setup_done && !prefs.auto_open, "Setup/auto-open flags were misread");
        require(!prefs.sync_mode_auto, "Manual sync was misread");
        require(prefs.sync_entire_library && prefs.enable_disk_use && prefs.checked_only,
                "Sync type, disk use or checked-only were misread");
        require(prefs.library_link_id == kIdA, "The library link id was misread");
        require(prefs.sync_history.size() == 1 && prefs.sync_history[0].username == "alice" &&
                    prefs.sync_history[0].hostname == "mac", "The sync history was misread");
    }
    // ── Foreign, short and empty input keeps the defaults. ──
    {
        require(!parse_itunes_prefs(Bytes{}).valid, "An empty buffer was accepted");
        require(!parse_itunes_prefs(Bytes(31, 0)).valid, "A short buffer was accepted");
        Bytes foreign(1232, 0);
        foreign[0] = 'x';
        require(!parse_itunes_prefs(foreign).valid, "A foreign magic was accepted");
        const auto defaults = parse_itunes_prefs(Bytes{});
        require(defaults.sync_mode_auto && defaults.sync_entire_library && !defaults.setup_done,
                "Defaults differ from the reference");
    }
    // ── Protecting a missing file yields the 1232-byte default buffer. ──
    {
        ProtectOptions options;
        options.username = "bob";
        options.hostname = "pc";
        const auto bytes = protect_itunes_prefs_bytes({}, options);
        require(bytes.size() == 1232, "The default buffer size differs");
        require(bytes[0] == 'f' && bytes[1] == 'r' && bytes[2] == 'p' && bytes[3] == 'd',
                "The written buffer has no magic");
        const auto prefs = parse_itunes_prefs(bytes);
        require(prefs.valid && prefs.setup_done && !prefs.auto_open && !prefs.sync_mode_auto &&
                    prefs.enable_disk_use, "Protective flags were not written");
        require(prefs.sync_history.size() == 1 && prefs.sync_history[0].username == "bob" &&
                    prefs.sync_history[0].hostname == "pc", "The sync history entry was not written");
        require(prefs.library_link_id == std::array<std::uint8_t, 8>{}, "A zero id grew a value");
    }
    // ── Unknown bytes, length and trailing history blocks survive. ──
    {
        auto existing = fixture_prefs(0x01, 0x01, 0x00, kIdA);
        existing[40] = 0xAB;
        put_string(existing, 512, "olduser");
        ProtectOptions options;
        options.username = "bob";
        options.hostname = "pc";
        const auto bytes = protect_itunes_prefs_bytes(existing, options);
        require(bytes.size() == existing.size(), "Protect changed the buffer length");
        require(bytes[40] == 0xAB, "Protect rewrote unknown bytes");
        const auto prefs = parse_itunes_prefs(bytes);
        require(prefs.sync_history.size() == 2 && prefs.sync_history[1].username == "olduser",
                "A trailing history block was lost");
        require(prefs.sync_history[0].username == "bob", "The history head was not replaced");
        require(prefs.library_link_id == kIdA, "The existing library id was dropped");
        require(!prefs.auto_open && !prefs.sync_mode_auto, "Protect left auto-sync enabled");
    }
    // ── A short file grows to one history block. ──
    {
        ProtectOptions options;
        const auto bytes = protect_itunes_prefs_bytes(fixture_prefs(0x01, 0x01, 0x01, kIdA, 100), options);
        require(bytes.size() == 512, "A short buffer was not grown to 512 bytes");
        require(parse_itunes_prefs(bytes).valid, "The grown buffer is not readable");
    }
    // ── Device write: database id fallback and atomic replacement. ──
    {
        Temporary temp;
        const auto root = make_device(temp.path);
        const auto prefs = protect_from_itunes(root, {});
        require(prefs.valid && prefs.library_link_id == kIdB, "The database library id was not adopted");
        require(std::filesystem::is_regular_file(root / "iPod_Control" / "iTunes" / "iTunesPrefs"),
                "iTunesPrefs was not created");
        require(!std::filesystem::exists(root / "iPod_Control" / "iTunes" / "iTunesPrefs.deintunes-tmp"),
                "The temporary file was left behind");
        const auto again = protect_from_itunes(root, {});
        require(again.library_link_id == kIdB, "A second run lost the library id");
    }
    // ── EstimatedDeviceTotals: the reference dict, parsed and serialized. ──
    {
        DeviceTotalsInput input;
        input.track_count = 12;
        input.total_music_bytes = 4000000;
        input.total_music_seconds = 3600;
        input.video_tracks = 2;
        input.video_bytes = 900000;
        input.video_seconds = 1800;
        input.podcast_tracks = 1;
        input.podcast_bytes = 100000;
        input.podcast_seconds = 600;
        input.audiobook_tracks = 3;
        input.audiobook_bytes = 300000;
        input.audiobook_seconds = 900;
        input.tv_show_tracks = 4;
        input.tv_show_bytes = 400000;
        input.tv_show_seconds = 1200;
        input.music_video_tracks = 5;
        input.music_video_bytes = 500000;
        input.music_video_seconds = 1500;
        input.total_photos = 7;
        input.total_photo_bytes = 700000;
        input.supports_photos = false;
        input.supports_videos = true;
        input.total_disk_bytes = 30000000000;
        input.free_disk_bytes = 12345678901;
        const Bytes binary = fixture_prefs(0x01, 0x01, 0x01, kIdA);
        const auto xml = build_itunes_prefs_plist({}, binary, input);
        require(xml.starts_with("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                                "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                                "<plist version=\"1.0\">\n<dict>\n\t<key>AudiobookPlaylistIDs</key>\n\t<array/>\n"),
                "The plist header or the sorted first key differs from plistlib");
        require(xml.ends_with("</dict>\n</plist>\n"), "The plist does not end like plistlib's output");
        // otherDiskBytes = total - free - music, clamped at zero.
        require(xml.find("<key>otherDiskBytes</key>\n\t\t<integer>17650321099</integer>") != std::string::npos,
                "otherDiskBytes does not follow the reference recipe");
        require(xml.find("<key>totalVideoBytes</key>\n\t\t<integer>1800000</integer>") != std::string::npos,
                "The summed video row is missing");
        require(xml.find("<key>supportsPhotos</key>\n\t\t<false/>") != std::string::npos,
                "The capability flags are not written as booleans");
        // The embedded binary is base64 with 68-character lines at level 1.
        const auto data_at = xml.find("\t<data>\n");
        require(data_at != std::string::npos, "The protected binary is not embedded");
        {
            std::size_t line_start = xml.find('\n', data_at) + 1;
            std::size_t lines = 0;
            while (line_start < xml.size() && xml.compare(line_start, 2, "\t<") != 0) {
                const auto end = xml.find('\n', line_start);
                const auto length = end - line_start - 1; // without the leading tab
                require(length <= 68, "A base64 line is longer than plistlib writes");
                if (lines < 24) require(length == 68, "A full base64 line is not 68 characters");
                ++lines;
                line_start = end + 1;
            }
            require(lines == 25, "The embedded binary was not wrapped like plistlib");
        }
        const auto totals = parse_device_totals(xml);
        require(totals.has_value(), "The written plist is not readable");
        require(totals->total_disk_bytes == 30000000000 && totals->free_disk_bytes == 12345678901 &&
                    totals->other_disk_bytes == 17650321099,
                "The parsed volume rows differ from the written ones");
        require(totals->total_music_tracks == 12 && totals->total_music_bytes == 4000000 &&
                    totals->total_music_seconds == 3600,
                "The parsed music rows differ from the written ones");
        require(totals->total_video_tracks == 11 && totals->total_video_bytes == 1800000,
                "The summed video rows are wrong");
        require(totals->total_podcast_tracks == 1 && totals->total_podcast_bytes == 100000 &&
                    totals->total_photos == 7 && totals->total_photo_bytes == 700000,
                "The podcast or photo rows are wrong");
        require(totals->supports_audio && totals->supports_video && !totals->supports_photos &&
                    totals->supports_games,
                "The parsed capability flags differ from the reference defaults");
        require(totals->used_bytes() == 30000000000LL - 12345678901LL, "used_bytes is wrong");
        require(totals->music_pct() == static_cast<double>(4000000) / 30000000000.0 * 100.0,
                "music_pct is wrong");
    }
    // ── Existing keys survive; a foreign plist is refused. ──
    {
        const std::string existing =
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<plist version=\"1.0\">\n<dict>\n"
            "\t<key>MusicFolderLocation</key>\n\t<string>iPod_Control/Music</string>\n"
            "\t<key>MusicTrackIDs</key>\n\t<array>\n\t\t<integer>7</integer>\n\t</array>\n"
            "\t<key>EstimatedDeviceTotals</key>\n\t<dict>\n\t\t<key>totalDiskBytes</key>\n"
            "\t\t<integer>1</integer>\n\t</dict>\n"
            "</dict>\n</plist>\n";
        const auto xml = build_itunes_prefs_plist(existing, Bytes{1, 2, 3}, {});
        require(xml.find("<key>MusicFolderLocation</key>\n\t<string>iPod_Control/Music</string>") !=
                    std::string::npos,
                "An unknown key of the existing plist was dropped");
        require(xml.find("<key>MusicTrackIDs</key>\n\t<array>\n\t\t<integer>7</integer>\n\t</array>") !=
                    std::string::npos,
                "An existing array was replaced");
        const auto totals = parse_device_totals(xml);
        require(totals && totals->total_disk_bytes == 0, "The old totals were not replaced");
        bool refused = false;
        try {
            (void)build_itunes_prefs_plist("bplist00 not xml", Bytes{1}, {});
        } catch (const std::exception&) {
            refused = true;
        }
        require(refused, "A non-XML property list was rewritten");
        require(!parse_device_totals("<plist><dict/></plist>").has_value(),
                "A plist without totals returned invented numbers");
        require(!parse_device_totals("").has_value(), "An empty plist returned totals");
    }
    // ── Device write: the plist is refreshed next to the binary. ──
    {
        Temporary temp;
        const auto root = make_device(temp.path);
        const auto itunes = root / "iPod_Control" / "iTunes";
        const std::string previous =
            "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">\n<dict>\n"
            "\t<key>MusicFolderLocation</key>\n\t<string>iPod_Control/Music</string>\n"
            "</dict>\n</plist>\n";
        write_file(itunes / "iTunesPrefs.plist", Bytes(previous.begin(), previous.end()));
        ProtectOptions options;
        options.username = "bob";
        options.hostname = "pc";
        options.totals.track_count = 3;
        options.totals.total_music_seconds = 120;
        options.totals.total_music_bytes = 5000;
        (void)protect_from_itunes(root, options);
        const auto totals = read_device_totals(root);
        require(totals.has_value(), "The refreshed plist carries no totals");
        require(totals->total_music_tracks == 3 && totals->total_music_bytes == 5000 &&
                    totals->total_music_seconds == 120,
                "The refreshed totals lack the caller's counts");
        require(totals->total_disk_bytes > 0, "The volume size was not measured");
        std::ifstream plist_in(itunes / "iTunesPrefs.plist", std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(plist_in)),
                               std::istreambuf_iterator<char>());
        require(text.find("<key>MusicFolderLocation</key>") != std::string::npos,
                "The refreshed plist dropped an existing key");
        require(!std::filesystem::exists(itunes / "iTunesPrefs.plist.deintunes-tmp"),
                "The plist temp file was left behind");
        // The embedded copy is the binary that was just written.
        const auto written = std::filesystem::file_size(itunes / "iTunesPrefs");
        require(written == 1232, "The binary length changed");
    }
    // ── A linked iTunesPrefs is refused. ──
    {
        Temporary temp;
        const auto root = make_device(temp.path);
        const auto target = root / "elsewhere.bin";
        write_file(target, fixture_prefs(0x01, 0x01, 0x01, kIdA));
        std::error_code error;
        std::filesystem::create_symlink(target, root / "iPod_Control" / "iTunes" / "iTunesPrefs", error);
        if (!error) {
            bool refused = false;
            try {
                (void)protect_from_itunes(root, {});
            } catch (const std::exception&) {
                refused = true;
            }
            require(refused, "A linked iTunesPrefs was accepted");
        }
    }
}
} // namespace

std::string json_escape(std::string_view text) {
    std::string out;
    for (const auto ch : text) {
        if (ch == '"' || ch == '\\') out.push_back('\\');
        out.push_back(ch);
    }
    return out;
}
std::string dump_json(const ITunesPrefs& prefs) {
    std::string out = "{\"valid\":";
    out += prefs.valid ? "true" : "false";
    out += ",\"setup_done\":";
    out += prefs.setup_done ? "true" : "false";
    out += ",\"auto_open\":";
    out += prefs.auto_open ? "true" : "false";
    out += ",\"sync_mode_auto\":";
    out += prefs.sync_mode_auto ? "true" : "false";
    out += ",\"sync_entire_library\":";
    out += prefs.sync_entire_library ? "true" : "false";
    out += ",\"enable_disk_use\":";
    out += prefs.enable_disk_use ? "true" : "false";
    out += ",\"checked_only\":";
    out += prefs.checked_only ? "true" : "false";
    out += ",\"library_id\":\"";
    constexpr char hex[] = "0123456789abcdef";
    for (const auto byte : prefs.library_link_id) {
        out.push_back(hex[byte >> 4]);
        out.push_back(hex[byte & 0x0f]);
    }
    out += "\",\"history\":[";
    for (std::size_t i = 0; i < prefs.sync_history.size(); ++i) {
        if (i) out += ",";
        out += "[\"" + json_escape(prefs.sync_history[i].username) + "\",\"" +
               json_escape(prefs.sync_history[i].hostname) + "\"]";
    }
    out += "]}";
    return out;
}

std::string dump_totals_json(const DeviceTotals& totals) {
    std::string out = "{\"total_disk_bytes\":" + std::to_string(totals.total_disk_bytes);
    out += ",\"free_disk_bytes\":" + std::to_string(totals.free_disk_bytes);
    out += ",\"other_disk_bytes\":" + std::to_string(totals.other_disk_bytes);
    out += ",\"total_music_tracks\":" + std::to_string(totals.total_music_tracks);
    out += ",\"total_music_bytes\":" + std::to_string(totals.total_music_bytes);
    out += ",\"total_music_seconds\":" + std::to_string(totals.total_music_seconds);
    out += ",\"total_audio_tracks\":" + std::to_string(totals.total_audio_tracks);
    out += ",\"total_audio_bytes\":" + std::to_string(totals.total_audio_bytes);
    out += ",\"total_audio_seconds\":" + std::to_string(totals.total_audio_seconds);
    out += ",\"total_video_tracks\":" + std::to_string(totals.total_video_tracks);
    out += ",\"total_video_bytes\":" + std::to_string(totals.total_video_bytes);
    out += ",\"total_podcast_tracks\":" + std::to_string(totals.total_podcast_tracks);
    out += ",\"total_podcast_bytes\":" + std::to_string(totals.total_podcast_bytes);
    out += ",\"total_photos\":" + std::to_string(totals.total_photos);
    out += ",\"total_photo_bytes\":" + std::to_string(totals.total_photo_bytes);
    out += ",\"supports_audio\":";
    out += totals.supports_audio ? "true" : "false";
    out += ",\"supports_video\":";
    out += totals.supports_video ? "true" : "false";
    out += ",\"supports_photos\":";
    out += totals.supports_photos ? "true" : "false";
    out += ",\"supports_games\":";
    out += totals.supports_games ? "true" : "false";
    out += ",\"used_bytes\":" + std::to_string(totals.used_bytes());
    out += ",\"music_pct\":" + std::to_string(totals.music_pct());
    out += "}";
    return out;
}

// "key=value" lines of the plist parity harness; "#" starts a comment.
std::map<std::string, std::string> read_inputs(const std::filesystem::path& file) {
    std::map<std::string, std::string> values;
    std::ifstream input(file);
    if (!input) throw std::runtime_error("Cannot read the plist inputs");
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        values[line.substr(0, equals)] = line.substr(equals + 1);
    }
    return values;
}
std::int64_t number_of(const std::map<std::string, std::string>& values, const char* key) {
    const auto found = values.find(key);
    if (found == values.end() || found->second.empty()) return 0;
    return std::stoll(found->second);
}
bool flag_of(const std::map<std::string, std::string>& values, const char* key, bool fallback) {
    const auto found = values.find(key);
    if (found == values.end() || found->second.empty()) return fallback;
    return found->second != "0";
}
std::vector<std::uint8_t> read_bytes(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) return {};
    return Bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
    try {
        // Reference parity harnesses: --prefs-dump <root>, --prefs-protect <root> <user> <host>.
        if (argc >= 3 && std::string(argv[1]) == "--prefs-dump") {
            std::cout << dump_json(read_itunes_prefs(argv[2])) << '\n';
            return 0;
        }
        if (argc >= 5 && std::string(argv[1]) == "--prefs-protect") {
            ProtectOptions options;
            options.username = argv[3];
            options.hostname = argv[4];
            std::cout << dump_json(protect_from_itunes(argv[2], options)) << '\n';
            return 0;
        }
        if (argc >= 3 && std::string(argv[1]) == "--prefs-totals") {
            const auto totals = read_device_totals(argv[2]);
            if (!totals) {
                std::cout << "null\n";
                return 0;
            }
            std::cout << dump_totals_json(*totals) << '\n';
            return 0;
        }
        if (argc >= 4 && std::string(argv[1]) == "--prefs-plist") {
            const auto values = read_inputs(argv[2]);
            DeviceTotalsInput input;
            input.track_count = number_of(values, "track_count");
            input.total_music_bytes = number_of(values, "music_bytes");
            input.total_music_seconds = number_of(values, "music_seconds");
            input.video_tracks = number_of(values, "video_tracks");
            input.video_bytes = number_of(values, "video_bytes");
            input.video_seconds = number_of(values, "video_seconds");
            input.podcast_tracks = number_of(values, "podcast_tracks");
            input.podcast_bytes = number_of(values, "podcast_bytes");
            input.podcast_seconds = number_of(values, "podcast_seconds");
            input.audiobook_tracks = number_of(values, "audiobook_tracks");
            input.audiobook_bytes = number_of(values, "audiobook_bytes");
            input.audiobook_seconds = number_of(values, "audiobook_seconds");
            input.tv_show_tracks = number_of(values, "tv_show_tracks");
            input.tv_show_bytes = number_of(values, "tv_show_bytes");
            input.tv_show_seconds = number_of(values, "tv_show_seconds");
            input.music_video_tracks = number_of(values, "music_video_tracks");
            input.music_video_bytes = number_of(values, "music_video_bytes");
            input.music_video_seconds = number_of(values, "music_video_seconds");
            input.total_photos = number_of(values, "photos");
            input.total_photo_bytes = number_of(values, "photo_bytes");
            input.supports_photos = flag_of(values, "supports_photos", true);
            input.supports_videos = flag_of(values, "supports_videos", true);
            input.total_disk_bytes = number_of(values, "disk_total");
            input.free_disk_bytes = number_of(values, "disk_free");
            std::string existing;
            if (const auto found = values.find("existing"); found != values.end() && !found->second.empty()) {
                const auto bytes = read_bytes(found->second);
                existing.assign(bytes.begin(), bytes.end());
            }
            Bytes binary;
            if (const auto found = values.find("binary"); found != values.end() && !found->second.empty())
                binary = read_bytes(found->second);
            const auto xml = build_itunes_prefs_plist(existing, binary, input);
            std::ofstream out(argv[3], std::ios::binary | std::ios::trunc);
            if (!out) throw std::runtime_error("Cannot write the plist output");
            out.write(xml.data(), static_cast<std::streamsize>(xml.size()));
            out.close();
            std::cout << "{\"bytes\":" << xml.size() << "}\n";
            return 0;
        }
        checks();
        std::cout << "Validated iTunesPrefs parsing, protection, history preservation, device totals and guarded writing\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

