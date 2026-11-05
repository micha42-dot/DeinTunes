// SPDX-License-Identifier: MIT
// Read-only device integrity check: iTunesDB -> files, iOpenPod.json ->
// iTunesDB and Music/F** -> iTunesDB orphans (reference: sync/integrity.py).
#include "deintunes/ipod/device_integrity.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i)
        bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size);
    for (int i = 0; i < 4; ++i) bytes[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(magic[i]);
    put(bytes, 4, size);
    return bytes;
}
struct FixtureTrack {
    std::string title;
    std::string location;
    std::uint64_t db_track_id = 0;
};
// Mirrors the retained mhit fixture: 212-byte header, MHOD 1 (title) and
// MHOD 2 (location) children.
Bytes fixture_database(const std::vector<FixtureTrack>& tracks) {
    auto list = header("mhlt", 12);
    put(list, 8, tracks.size());
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        auto record = header("mhit", 212);
        put(record, 16, i + 1);
        put(record, 44, 0x1000 + i, 8);
        put(record, 112, tracks[i].db_track_id, 8);
        put(record, 208, i + 1);
        if (!tracks[i].title.empty()) {
            const auto text = write_mhod_text(1, tracks[i].title);
            record.insert(record.end(), text.begin(), text.end());
        }
        const auto location = write_mhod_text(2, tracks[i].location);
        record.insert(record.end(), location.begin(), location.end());
        put(record, 8, record.size());
        put(record, 12, tracks[i].title.empty() ? 1 : 2);
        list.insert(list.end(), record.begin(), record.end());
    }
    auto dataset = header("mhsd", 16);
    put(dataset, 12, 1);
    dataset.insert(dataset.end(), list.begin(), list.end());
    put(dataset, 8, dataset.size());
    auto root = header("mhbd", 244);
    put(root, 12, 0); put(root, 16, 79); put(root, 20, 1);
    put(root, 24, 2000, 8); put(root, 32, 2, 2); put(root, 36, 3000, 8);
    put(root, 48, 1, 2);
    root.insert(root.end(), dataset.begin(), dataset.end());
    put(root, 8, root.size());
    return root;
}
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-integrity-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
void write_bytes(const std::filesystem::path& file, const Bytes& bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot write test file");
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
void write_text(const std::filesystem::path& file, std::string_view text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot write test file");
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}
// Creates iPod_Control/{iTunes,Music/F00...} and the database file.
std::filesystem::path make_device(const std::filesystem::path& base, const std::vector<FixtureTrack>& tracks) {
    const auto root = base / "ipod";
    std::filesystem::create_directories(root / "iPod_Control" / "iTunes");
    std::filesystem::create_directories(root / "iPod_Control" / "Music" / "F00");
    std::filesystem::create_directories(root / "iPod_Control" / "Music" / "F01");
    write_bytes(root / "iPod_Control" / "iTunes" / "iTunesDB", fixture_database(tracks));
    return root;
}

void checks() {
    Temporary temp;
    // ── A consistent device stays clean and reports the reference sentence. ──
    {
        const auto root = make_device(temp.path / "clean", {{"Song", ":iPod_Control:Music:F00:Song.mp3", 170}});
        write_text(root / "iPod_Control" / "Music" / "F00" / "Song.mp3", "audio");
        write_text(root / "iPod_Control" / "iTunes" / "iOpenPod.json",
            "{\"version\":6,\"created\":\"\",\"modified\":\"\",\"tracks\":{\"fp1\":[{\"db_track_id\":170,"
            "\"source_format\":\"mp3\",\"ipod_format\":\"mp3\",\"source_size\":5,\"source_mtime\":0,"
            "\"last_sync\":\"\",\"was_transcoded\":false}]}}");
        const auto report = check_device_integrity(root);
        require(report.is_clean(), "A consistent device was reported as broken");
        require(report.summary() == "Integrity check passed \xE2\x80\x94 all data is consistent.",
                "Clean summary differs from the reference");
    }
    // ── Missing file, stale mapping ids and one orphan. ──
    {
        const auto root = make_device(temp.path / "broken", {{"Kept", ":iPod_Control:Music:F00:Kept.mp3", 1},
                                                             {"Gone", ":iPod_Control:Music:F00:Gone.mp3", 2}});
        write_text(root / "iPod_Control" / "Music" / "F00" / "Kept.mp3", "audio");
        write_text(root / "iPod_Control" / "Music" / "F00" / "Orphan.mp3", "audio");
        write_text(root / "iPod_Control" / "Music" / "F00" / "._Kept.mp3", "sidecar");
        write_text(root / "iPod_Control" / "Music" / "F00" / "notes.txt", "ignored");
        std::filesystem::create_directories(root / "iPod_Control" / "Music" / "Thumbs");
        write_text(root / "iPod_Control" / "Music" / "Thumbs" / "cover.mp3", "ignored");
        write_text(root / "iPod_Control" / "iTunes" / "iOpenPod.json",
            "{\"tracks\":{\"fp-kept\":[{\"db_track_id\":1},{\"db_id\":99}],\"fp-gone\":[{\"db_track_id\":2}]}}");
        const auto report = check_device_integrity(root);
        require(!report.is_clean(), "A broken device was reported as clean");
        require(report.missing_files.size() == 1, "Missing files were not detected");
        const auto& missing = report.missing_files.front();
        require(missing.title == "Gone", "The missing track title was lost");
        require(missing.track_id == 2, "The missing track ID was lost");
        require(missing.db_track_id == 2, "The missing db_track_id was lost");
        require(missing.expected.filename().string() == "Gone.mp3", "The missing path was not resolved");
        require(report.stale_mappings.size() == 2, "Stale mapping entries were not detected");
        require(report.orphan_files.size() == 1 && report.orphan_files.front().filename().string() == "Orphan.mp3",
                "Orphan detection included sidecars, non-media or non-F folders");
        require(report.summary().find("1 tracks in DB but file missing on iPod") != std::string::npos,
                "The summary lacks the missing count");
        require(report.summary().find("2 stale entries in iOpenPod.json") != std::string::npos,
                "The summary lacks the stale count");
        require(report.summary().find("1 orphan files on iPod (not in DB)") != std::string::npos,
                "The summary lacks the orphan count");
    }
    // ── A corrupt mapping file asks for the guarded rebuild. ──
    {
        const auto root = make_device(temp.path / "mapping", {{"Song", ":iPod_Control:Music:F00:Song.mp3", 5}});
        write_text(root / "iPod_Control" / "Music" / "F00" / "Song.mp3", "audio");
        write_text(root / "iPod_Control" / "iTunes" / "iOpenPod.json", "{not json");
        const auto report = check_device_integrity(root);
        require(report.mapping_rebuild_required, "A corrupt mapping was accepted");
        require(!report.is_clean(), "A corrupt mapping left the device clean");
        require(report.summary().find("needs a guarded rebuild") != std::string::npos,
                "The summary lacks the rebuild hint");
    }
    // ── Location forms resolve; unsafe forms are rejected. ──
    {
        const auto root = make_device(temp.path / "forms", {
            {"A", ":iPod_Control:Music:F00:A.mp3", 1},
            {"B", "C:\\iPod_Control\\Music\\F00\\A.mp3", 2},
            {"C", "/iPod_Control/Music/F00/A.mp3", 3},
            {"D", "file:///Volumes/iPod/iPod_Control/Music/F00/A.mp3", 4},
            {"E", "iPod_Control/Music/F00/A.mp3", 5},
            {"F", ":iPod_Control:Music:../A.mp3", 6},
            {"G", "/etc/passwd", 7},
            {"H", "//server/share/iPod_Control/Music/F00/A.mp3", 8}});
        write_text(root / "iPod_Control" / "Music" / "F00" / "A.mp3", "audio");
        const auto report = check_device_integrity(root);
        require(report.missing_files.empty(), "Resolvable locations were reported as missing");
        require(report.orphan_files.empty(), "Referenced media was reported as an orphan");
        require(!resolve_device_track_path(root, ":iPod_Control:Music:../A.mp3"), "Traversal was accepted");
        require(!resolve_device_track_path(root, "/etc/passwd"), "A foreign absolute path was accepted");
        require(!resolve_device_track_path(root, "//server/share/iPod_Control/Music/F00/A.mp3"),
                "A UNC path was accepted");
        const auto resolved = resolve_device_track_path(root, ":iPod_Control:Music:F00:A.mp3");
        require(resolved && resolved->filename().string() == "A.mp3", "A conventional location was not resolved");
    }
    // ── Cancellation surfaces as DatabaseError(cancelled). ──
    {
        const auto root = make_device(temp.path / "cancel", {{"Song", ":iPod_Control:Music:F00:Song.mp3", 1}});
        std::stop_source stop;
        stop.request_stop();
        bool cancelled = false;
        try {
            (void)check_device_integrity(root, {}, stop.get_token());
        } catch (const DatabaseError& error) {
            cancelled = error.code() == DatabaseErrorCode::cancelled;
        }
        require(cancelled, "A cancelled check did not report cancellation");
    }
}

std::string json_escape(std::string_view text) {
    std::string out;
    for (const auto ch : text) {
        if (ch == '"' || ch == '\\') out.push_back('\\');
        out.push_back(ch);
    }
    return out;
}
} // namespace

int main(int argc, char** argv) {
    try {
        // Reference parity harness: --fixture <base> writes the shared device tree.
        if (argc >= 3 && std::string(argv[1]) == "--fixture") {
            const std::filesystem::path base(argv[2]);
            std::filesystem::create_directories(base);
            const auto root = make_device(base, {{"Kept", ":iPod_Control:Music:F00:Kept.mp3", 1},
                                                 {"Gone", ":iPod_Control:Music:F00:Gone.mp3", 2},
                                                 {"Movie", ":iPod_Control:Music:F01:Movie.m4v", 3}});
            write_text(root / "iPod_Control" / "Music" / "F00" / "Kept.mp3", "audio");
            write_text(root / "iPod_Control" / "Music" / "F01" / "Movie.m4v", "video");
            write_text(root / "iPod_Control" / "Music" / "F00" / "Orphan.mp3", "audio");
            std::cout << root.string() << '\n';
            return 0;
        }
        // Reference parity harness: --check <device-root> prints one JSON line.
        if (argc >= 3 && std::string(argv[1]) == "--check") {
            const auto report = check_device_integrity(argv[2]);
            std::cout << "{\"clean\":" << (report.is_clean() ? "true" : "false")
                      << ",\"missing\":" << report.missing_files.size()
                      << ",\"stale\":" << report.stale_mappings.size()
                      << ",\"orphans\":" << report.orphan_files.size()
                      << ",\"rebuild\":" << (report.mapping_rebuild_required ? "true" : "false")
                      << ",\"errors\":" << report.errors.size()
                      << ",\"summary\":\"" << json_escape(report.summary()) << "\"}\n";
            return 0;
        }
        checks();
        std::cout << "Validated device integrity: missing files, stale mappings, orphans, path safety and cancellation\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

