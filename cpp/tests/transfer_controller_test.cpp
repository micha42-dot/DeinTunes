// SPDX-License-Identifier: MIT
// End-to-end check of the transfer controller against a simulated device.
#include "transfer.hpp"
#include "library_sync_exec.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <thread>

using namespace deintunes::desktop::qt;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size);
    std::copy_n(magic, 4, bytes.begin());
    put(bytes, 4, size);
    return bytes;
}
deintunes::ipod::RecordDocument playlist(std::uint64_t id, bool master) {
    deintunes::ipod::RecordDocument row;
    row.header = header("mhyp", 184);
    deintunes::ipod::set_record_unsigned(row, "playlist_id", id);
    deintunes::ipod::set_record_unsigned(row, "playlist_id_2", master ? 0 : id);
    deintunes::ipod::set_record_unsigned(row, "master_flag", master);
    row.metadata = {deintunes::ipod::write_mhod_text(1, "Library")};
    return row;
}
Bytes dataset(std::uint32_t type, const char* magic, const std::vector<Bytes>& records) {
    auto out = header("mhsd", 16); put(out, 12, type);
    auto list = header(magic, 12); put(list, 8, records.size());
    out.insert(out.end(), list.begin(), list.end());
    for (const auto& record : records) out.insert(out.end(), record.begin(), record.end());
    put(out, 8, out.size());
    return out;
}
Bytes fixture_database() {
    auto category = playlist(500, true);
    deintunes::ipod::set_record_unsigned(category, "mhsd5_type", 4);
    const auto master2 = deintunes::ipod::write_record(playlist(100, true));
    const auto master3 = deintunes::ipod::write_record(playlist(101, true));
    const auto category5 = deintunes::ipod::write_record(category);
    auto root = header("mhbd", 244);
    put(root, 12, 0); put(root, 16, 79); put(root, 20, 6);
    put(root, 24, 2000, 8); put(root, 32, 2, 2); put(root, 36, 3000, 8); put(root, 48, 1, 2);
    for (const auto& child : {dataset(1, "mhlt", {}), dataset(2, "mhlp", {master2}),
        dataset(3, "mhlp", {master3}), dataset(4, "mhla", {}), dataset(8, "mhli", {}),
        dataset(5, "mhlp", {category5})})
        root.insert(root.end(), child.begin(), child.end());
    put(root, 8, root.size());
    return root;
}
void write_bytes(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot write test file");
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
Bytes read_bytes(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    require(bool(input), "Cannot read test file");
    const auto end = input.tellg();
    input.seekg(0);
    Bytes bytes(static_cast<std::size_t>(end));
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}
void write_mp3(const std::filesystem::path& file) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test MP3");
    const std::size_t length = 144 * 128000 / 44100;
    Bytes frame(length, 0);
    frame[0] = 0xff; frame[1] = 0xfb; frame[2] = 0x90; frame[3] = 0x00;
    for (std::size_t i = 0; i < 120; ++i)
        out.write(reinterpret_cast<const char*>(frame.data()), static_cast<std::streamsize>(frame.size()));
}
Bytes cover_bitmap() {
    // 2x2 24-bit BMP: Qt decodes this without any image plugin.
    Bytes bmp(54, 0);
    bmp[0] = 'B'; bmp[1] = 'M';
    put(bmp, 2, 70); put(bmp, 10, 54); put(bmp, 14, 40);
    put(bmp, 18, 2); put(bmp, 22, 2);
    put(bmp, 26, 1, 2); put(bmp, 28, 24, 2); put(bmp, 34, 16);
    Bytes pixels(16, 0);
    for (std::size_t at = 0; at < pixels.size(); at += 4) {
        pixels[at] = 0x20; pixels[at + 1] = 0x60; pixels[at + 2] = 0xE0;
    }
    bmp.insert(bmp.end(), pixels.begin(), pixels.end());
    return bmp;
}
Bytes id3_frame(const std::string& id, const Bytes& payload) {
    Bytes out(id.begin(), id.end());
    const auto size = payload.size();
    for (int shift = 21; shift >= 0; shift -= 7)
        out.push_back(static_cast<std::uint8_t>((size >> shift) & 0x7f));
    out.push_back(0); out.push_back(0);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
void write_mp3_with_cover(const std::filesystem::path& file, const Bytes& cover) {
    Bytes apic{0}; // Latin-1: MIME, picture type, empty description, data
    for (const char ch : std::string("image/bmp")) apic.push_back(static_cast<std::uint8_t>(ch));
    apic.push_back(0); apic.push_back(3); apic.push_back(0);
    apic.insert(apic.end(), cover.begin(), cover.end());
    Bytes title{3};
    for (const char ch : std::string("Episode 2")) title.push_back(static_cast<std::uint8_t>(ch));
    auto tag = id3_frame("TIT2", title);
    const auto picture = id3_frame("APIC", apic);
    tag.insert(tag.end(), picture.begin(), picture.end());
    Bytes header{'I', 'D', '3', 4, 0, 0};
    for (int shift = 21; shift >= 0; shift -= 7)
        header.push_back(static_cast<std::uint8_t>((tag.size() >> shift) & 0x7f));
    header.insert(header.end(), tag.begin(), tag.end());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test MP3");
    out.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));
    const std::size_t length = 144 * 128000 / 44100;
    Bytes audio(length, 0);
    audio[0] = 0xff; audio[1] = 0xfb; audio[2] = 0x90; audio[3] = 0x00;
    for (std::size_t i = 0; i < 120; ++i)
        out.write(reinterpret_cast<const char*>(audio.data()), static_cast<std::streamsize>(audio.size()));
}
void write_device(const std::filesystem::path& root, const Bytes& database, const char* model) {
    std::filesystem::create_directories(root / "iPod_Control" / "Device");
    std::filesystem::create_directories(root / "iPod_Control" / "iTunes");
    std::ofstream(root / "iPod_Control" / "Device" / "SysInfo", std::ios::binary)
        << "FirewireGuid: 0011223344556677\nModelNumStr: " << model << "\n";
    write_bytes(root / "iPod_Control" / "iTunes" / "iTunesDB", database);
}
TransferProgress wait_for_transfer(TransferController& controller) {
    TransferProgress progress;
    for (int attempt = 0; attempt < 600; ++attempt) {
        progress = controller.progress();
        if (progress.stage == TransferStage::done || progress.stage == TransferStage::failed ||
            progress.stage == TransferStage::cancelled)
            break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return progress;
}
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-controller-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
} // namespace

int main() {
    try {
        Temporary temp;
        const std::vector<std::uint8_t> firewire{0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
        auto database = fixture_database();
        deintunes::ipod::sign_hash58(database, firewire);
        const auto root = temp.path / "ipod";
        std::filesystem::create_directories(root / "iPod_Control" / "Device");
        std::filesystem::create_directories(root / "iPod_Control" / "iTunes");
        std::ofstream(root / "iPod_Control" / "Device" / "SysInfo", std::ios::binary)
            << "FirewireGuid: 0011223344556677\nModelNumStr: xA623\n";
        const auto database_path = root / "iPod_Control" / "iTunes" / "iTunesDB";
        write_bytes(database_path, database);
        const auto mp3 = temp.path / "Episode 1.mp3";
        write_mp3(mp3);

        TransferController controller;
        controller.start(root, {mp3}, deintunes::ipod::MediaKind::podcast);
        const auto progress = wait_for_transfer(controller);
        require(progress.stage == TransferStage::done,
            progress.message.empty() ? "Transfer did not finish" : progress.message.c_str());
        require(progress.files == 1 && progress.files_done == 1, "Transfer did not report its file");
        const auto committed = read_bytes(database_path);
        require(deintunes::ipod::verify_hash58(committed, firewire), "Committed database is not signed");
        require(std::filesystem::is_regular_file(root / "iPod_Control" / "Music" / "F00" / "0000.mp3"),
            "Transferred media file is missing");
        require(std::filesystem::is_regular_file(database_path.parent_path() / "iTunesDB.deintunes-backup"),
            "Database backup is missing");
        const auto parsed = deintunes::ipod::read_database(committed);
        require(parsed.tracks.size() == 1, "New track was not added to the database");
        require(!parsed.tracks.back().metadata.empty(), "New track has no metadata");
        // A finished result is reported exactly once.
        require(controller.take_finished().has_value(), "Finished result was not reported");
        require(!controller.take_finished().has_value(), "Finished result was reported twice");
        {
            using namespace deintunes::ipod;
            const auto reviewed = std::make_shared<const DatabaseContent>(parsed);
            const auto id = static_cast<std::uint32_t>(
                std::get<std::uint64_t>(*parsed.field(parsed.tracks[0].chunk, "track_id")));
            const auto existing = root / "iPod_Control" / "Music" / "F00" / "0000.mp3";
            const auto original_payload = read_bytes(existing);
            const auto invalid = temp.path / "invalid.mp3";
            write_bytes(invalid, Bytes{1, 2, 3});
            controller.start_reviewed(root, {{mp3, MediaKind::podcast, {}},
                                           {invalid, MediaKind::podcast, {}}}, {id}, reviewed);
            require(wait_for_transfer(controller).stage == TransferStage::failed,
                    "A reviewed sync accepted a broken addition");
            require(read_bytes(database_path) == committed && read_bytes(existing) == original_payload,
                    "A failed addition damaged the reviewed database or existing payload");
            LibrarySyncActions disappeared;
            disappeared.add_files << QString::fromStdWString((temp.path / "vanished.mp3").wstring());
            disappeared.remove_track_ids = {id};
            controller.start_reviewed(root, disappeared, reviewed);
            require(wait_for_transfer(controller).stage == TransferStage::failed,
                    "A reviewed sync accepted an addition which had disappeared");
            require(read_bytes(database_path) == committed && read_bytes(existing) == original_payload,
                    "A vanished addition damaged the reviewed database or existing payload");
            const auto replacement = temp.path / "Replacement.mp3";
            write_mp3(replacement);
            controller.start_reviewed(root, {{replacement, MediaKind::podcast, {}}}, {id}, reviewed);
            const auto replaced = wait_for_transfer(controller);
            require(replaced.stage == TransferStage::done, replaced.message.c_str());
            require(!std::filesystem::exists(existing), "The replaced payload is still present");
            const auto updated = read_bytes(database_path);
            require(updated != committed && verify_hash58(updated, firewire) &&
                    read_database(updated).tracks.size() == 1 &&
                    read_bytes(database_path.parent_path() / "iTunesDB.deintunes-backup") == committed,
                    "The reviewed sync did not write exactly one replacement and backup");
            controller.start_reviewed(root, {}, {id}, reviewed);
            require(wait_for_transfer(controller).stage == TransferStage::failed && read_bytes(database_path) == updated,
                    "A stale review replaced the newer device database");
        }
        // A second device receives the same episode with its embedded cover.
        {
            auto cover_database = fixture_database();
            deintunes::ipod::sign_hash58(cover_database, firewire);
            const auto cover_root = temp.path / "ipod-cover";
            write_device(cover_root, cover_database, "MB029");
            const auto covered = temp.path / "Episode 2.mp3";
            write_mp3_with_cover(covered, cover_bitmap());
            TransferController second;
            second.start(cover_root, {mp3, covered}, deintunes::ipod::MediaKind::podcast);
            const auto finish = wait_for_transfer(second);
            require(finish.stage == TransferStage::done,
                finish.message.empty() ? "Cover transfer did not finish" : finish.message.c_str());
            require(finish.message.find("mit Cover") != std::string::npos, "Cover was not reported");
            const auto artwork_dir = cover_root / "iPod_Control" / "Artwork";
            require(std::filesystem::is_regular_file(artwork_dir / "ArtworkDB"), "ArtworkDB is missing");
            std::size_t shards = 0;
            for (const auto& file : std::filesystem::directory_iterator(artwork_dir))
                if (file.path().extension() == ".ithmb") ++shards;
            require(shards >= 1, "No artwork shard was written");
            const auto linked = deintunes::ipod::read_database(
                read_bytes(cover_root / "iPod_Control" / "iTunes" / "iTunesDB"));
            require(linked.tracks.size() == 2, "Cover transfer did not add its tracks");
            const auto unrelated = linked.field(linked.tracks[0].chunk, "artwork_id_ref");
            require(!unrelated || std::get<std::uint64_t>(*unrelated) == 0, "Unrelated track received this cover");
            const auto link = linked.field(linked.tracks[1].chunk, "artwork_id_ref");
            require(link && std::holds_alternative<std::uint64_t>(*link) &&
                        std::get<std::uint64_t>(*link) == 1,
                "Track was not linked to the new artwork");
            const auto count = linked.field(linked.tracks[1].chunk, "artwork_count");
            require(count && std::holds_alternative<std::uint64_t>(*count) &&
                        std::get<std::uint64_t>(*count) == 1,
                "artwork_count was not written");
        }
        {
            using namespace deintunes::ipod;
            const auto video_root = temp.path / "video-ipod";
            write_device(video_root, database, "MB029");
            TransferController video;
            video.start(video_root, {std::filesystem::path(DEINTUNES_VIDEO_FIXTURE)}, MediaKind::tv_show);
            const auto finish = wait_for_transfer(video);
            require(finish.stage == TransferStage::done, finish.message.c_str());
            const auto stored = read_bytes(video_root / "iPod_Control" / "iTunes" / "iTunesDB");
            const auto db = read_database(stored);
            require(verify_hash58(stored, firewire) && db.tracks.size() == 1,
                    "The video transfer did not commit a signed database");
            const auto& track = db.tracks.front();
            const auto number = [&](const char* name) {
                return std::get<std::uint64_t>(*db.field(track.chunk, name));
            };
            require(number("media_type") == 0x40 && number("movie_flag") == 1 &&
                    number("season_number") == 2 && number("episode_number") == 3,
                    "TV kind, video flag or episode numbers were lost during transfer");
            require(read_bytes(video_root / "iPod_Control" / "Music" / "F00" / "0000.mp4") ==
                    read_bytes(std::filesystem::path(DEINTUNES_VIDEO_FIXTURE)),
                    "The transferred video differs from the real source");
            const auto audio_root = temp.path / "audio-only-ipod";
            write_device(audio_root, database, "M9282");
            video.start(audio_root, {std::filesystem::path(DEINTUNES_VIDEO_FIXTURE)}, MediaKind::movie);
            require(wait_for_transfer(video).stage == TransferStage::failed &&
                    read_bytes(audio_root / "iPod_Control" / "iTunes" / "iTunesDB") == database,
                    "An audio-only iPod was modified by a video transfer");
        }
        std::cout << "Validated controller end-to-end transfer with cover art: probe, stage, author, "
                     "sign, commit\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
