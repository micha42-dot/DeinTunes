// SPDX-License-Identifier: MIT
// End-to-end check of the transfer controller against a simulated device.
#include "transfer.hpp"
#include "library_sync_exec.hpp"
#include "deintunes/ipod/artwork_preview.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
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
Bytes cover_bitmap(std::uint8_t red = 0xE0, std::uint8_t blue = 0x20) {
    // 2x2 24-bit BMP: Qt decodes this without any image plugin.
    Bytes bmp(54, 0);
    bmp[0] = 'B'; bmp[1] = 'M';
    put(bmp, 2, 70); put(bmp, 10, 54); put(bmp, 14, 40);
    put(bmp, 18, 2); put(bmp, 22, 2);
    put(bmp, 26, 1, 2); put(bmp, 28, 24, 2); put(bmp, 34, 16);
    Bytes pixels(16, 0);
    for (const auto at : {0, 3, 8, 11}) {
        pixels[at] = blue; pixels[at + 1] = 0x60; pixels[at + 2] = red;
    }
    bmp.insert(bmp.end(), pixels.begin(), pixels.end());
    return bmp;
}
std::map<std::filesystem::path, Bytes> directory_files(const std::filesystem::path& directory) {
    std::map<std::filesystem::path, Bytes> files;
    for (const auto& file : std::filesystem::recursive_directory_iterator(directory))
        if (file.is_regular_file()) files.emplace(file.path(), read_bytes(file.path()));
    return files;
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
TransferProgress wait_for_duplicate(TransferController& controller) {
    for (int attempt = 0; attempt < 400; ++attempt) {
        const auto status = controller.progress();
        if (status.stage == TransferStage::duplicate) return status;
        if (!status.active()) throw std::runtime_error("Expected a duplicate choice: " + status.message);
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    throw std::runtime_error("Duplicate choice timed out");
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
        require(progress.item_number == 1 && progress.item_label == "Episode 1",
                "A file without tags did not use its original name");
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
            TransferSource episode{replacement, MediaKind::podcast, {}};
            episode.metadata.kind = MediaKind::podcast;
            episode.metadata.title = "Frühstück in Köln";
            episode.metadata.show_name = "Stadtgespräch";
            episode.metadata.podcast_enclosure_url = "https://example.invalid/ep.mp3";
            episode.metadata.episode_id = "episode-1";
            controller.start_reviewed(root, {episode}, {id}, reviewed);
            const auto replaced = wait_for_transfer(controller);
            require(replaced.stage == TransferStage::done, replaced.message.c_str());
            require(replaced.item_label == QStringLiteral("Frühstück in Köln · Stadtgespräch"),
                    "The transfer lost the episode or series title");
            require(!std::filesystem::exists(existing), "The replaced payload is still present");
            const auto updated = read_bytes(database_path);
            require(updated != committed && verify_hash58(updated, firewire) &&
                    read_database(updated).tracks.size() == 1 &&
                    read_bytes(database_path.parent_path() / "iTunesDB.deintunes-backup") == committed,
                    "The reviewed sync did not write exactly one replacement and backup");
            controller.start_reviewed(root, {}, {id}, reviewed);
            require(wait_for_transfer(controller).stage == TransferStage::failed && read_bytes(database_path) == updated,
                    "A stale review replaced the newer device database");

            TransferController interactive(true);
            episode.metadata.title = "Renamed";
            interactive.start(root, {episode});
            const auto conflict = wait_for_duplicate(interactive);
            require(conflict.existing_label.contains("Frühstück") && conflict.item_label.contains("Renamed"),
                    "The matching enclosure did not identify both episodes");
            interactive.resolve_duplicate(false);
            auto skipped = wait_for_transfer(interactive);
            require(skipped.stage == TransferStage::done && skipped.skipped == 1 && !skipped.files_done &&
                    read_bytes(database_path) == updated, "Skip rewrote the database");
            episode.metadata.podcast_enclosure_url += "?new";
            interactive.start(root, {episode});
            wait_for_duplicate(interactive);
            interactive.cancel();
            require(wait_for_transfer(interactive).stage == TransferStage::cancelled &&
                    read_bytes(database_path) == updated, "Cancellation during duplicate review wrote to the device");
            // If the source disappears while the question is open, the old
            // database and payload must still be usable.
            const auto missing = temp.path / "vanishing-episode.mp3";
            write_mp3(missing);
            auto vanishing = episode;
            vanishing.file = missing;
            interactive.start(root, {vanishing});
            wait_for_duplicate(interactive);
            std::filesystem::remove(missing);
            interactive.resolve_duplicate(true);
            require(wait_for_transfer(interactive).stage == TransferStage::failed &&
                    read_bytes(database_path) == updated &&
                    read_bytes(root / "iPod_Control" / "Music" / "F01" / "0001.mp3") == read_bytes(replacement),
                    "A failed replacement damaged the existing episode");
            const auto before = read_database(updated);
            const auto identity = [](const DatabaseContent& db, const char* field) {
                return std::get<std::uint64_t>(*db.field(db.tracks.front().chunk, field));
            };
            auto new_audio = read_bytes(replacement);
            new_audio.back() ^= 1;
            write_bytes(replacement, new_audio);
            interactive.start(root, {episode});
            wait_for_duplicate(interactive);
            interactive.resolve_duplicate(true);
            const auto overwritten = wait_for_transfer(interactive);
            require(overwritten.stage == TransferStage::done, overwritten.message.c_str());
            const auto after = read_database(read_bytes(database_path));
            require(overwritten.replaced == 1 && overwritten.files_done == 1 && after.tracks.size() == 1 &&
                    read_bytes(root / "iPod_Control" / "Music" / "F00" / "0000.mp3") == new_audio &&
                    identity(before, "db_track_id") == identity(after, "db_track_id") &&
                    identity(before, "track_id") == identity(after, "track_id") &&
                    read_bytes(database_path.parent_path() / "iTunesDB.deintunes-backup") == updated,
                    "Overwriting the podcast duplicated the track or changed its identity");
        }
        {
            using namespace deintunes::ipod;
            const auto music_root = temp.path / "music-ipod";
            write_device(music_root, database, "MB029");
            TransferController music;
            const auto label = QStringLiteral("Gegenlicht · Anna Müller");
            music.start(music_root, {mp3}, MediaKind::music, {}, {label});
            require(music.progress().item_label == label, "The initial music title was missing");
            const auto done = wait_for_transfer(music);
            require(done.stage == TransferStage::done && done.item_label == label,
                    "The PC title and artist were replaced by the file stem");
            TransferController retry(true);
            const auto music_db = music_root / "iPod_Control" / "iTunes" / "iTunesDB";
            const auto saved = read_bytes(music_db);
            const auto first_payload = music_root / "iPod_Control" / "Music" / "F00" / "0000.mp3";
            retry.start(music_root, {mp3}, MediaKind::music);
            wait_for_duplicate(retry);
            require(std::filesystem::exists(first_payload) && read_bytes(music_db) == saved,
                    "The duplicate was modified before the decision");
            retry.resolve_duplicate(true);
            const auto overwritten = wait_for_transfer(retry);
            require(overwritten.stage == TransferStage::done, overwritten.message.c_str());
            require(overwritten.replaced == 1 && !std::filesystem::exists(first_payload) &&
                    read_database(read_bytes(music_db)).tracks.size() == 1, "The old music payload was not retired");
            const auto other = temp.path / "Other.mp3";
            write_mp3(other);
            retry.start(music_root, {mp3, other}, MediaKind::music);
            wait_for_duplicate(retry);
            retry.resolve_duplicate(false);
            const auto mixed = wait_for_transfer(retry);
            require(mixed.stage == TransferStage::done && mixed.files_done == 1 && mixed.skipped == 1 &&
                    mixed.item_label == "Other" && read_database(read_bytes(music_db)).tracks.size() == 2,
                    "Skipping the first song removed the wrong file from the batch");
            // A review can match a filename to one row while the measured
            // duplicate is another. Skip must cancel both halves of an update.
            const auto prior = read_bytes(music_db);
            const auto snapshot = std::make_shared<const DatabaseContent>(read_database(prior));
            SyncReview review;
            auto& update = review.items.emplace_back();
            update.action = SyncAction::update_file;
            update.sourcePath = QString::fromStdWString(mp3.wstring());
            update.trackId = static_cast<std::uint32_t>(std::get<std::uint64_t>(
                *snapshot->field(snapshot->tracks.back().chunk, "track_id")));
            retry.start_reviewed(music_root, plan_library_sync_actions(review), snapshot);
            require(wait_for_duplicate(retry).existing_label.contains("Episode 1"),
                    "The review did not encounter the expected duplicate");
            retry.resolve_duplicate(false);
            const auto ignored = wait_for_transfer(retry);
            require(ignored.stage == TransferStage::done && ignored.skipped == 1 &&
                    !ignored.files_removed && read_bytes(music_db) == prior,
                    "Skipping a duplicate still removed the preview's other update target");
            TransferSource song{other, MediaKind::music, {}};
            song.metadata.title = "Gegenlicht";
            song.metadata.artist = "Anna Müller";
            retry.start(music_root, {song});
            require(wait_for_transfer(retry).files_done == 1, "Named track not added");
            song.metadata.artist = "Other artist";
            retry.start(music_root, {song});
            require(wait_for_transfer(retry).files_done == 1, "A different artist was treated as a duplicate");
            song.metadata.artist = "ANNA MÜLLER";
            retry.start(music_root, {song});
            require(wait_for_duplicate(retry).existing_label.contains("Anna Müller"),
                    "A duplicate matched the wrong artist");
            retry.resolve_duplicate(false);
            require(wait_for_transfer(retry).skipped == 1, "Duplicate song was not skipped");
        }
        {
            using namespace deintunes::ipod;
            const auto batch_root = temp.path / "batch-ipod";
            write_device(batch_root, database, "MB029");
            std::vector<TransferSource> selection;
            for (int i = 0; i < 4; ++i) {
                const auto file = temp.path / ("selection-" + std::to_string(i) + ".mp3");
                write_mp3(file);
                TransferSource item{file, i < 2 ? MediaKind::music : MediaKind::podcast, {}};
                item.metadata.kind = item.kind;
                item.metadata.title = "Selection " + std::to_string(i);
                if (i >= 2) {
                    item.metadata.show_name = "Batch show";
                    item.metadata.episode_id = "episode-" + std::to_string(i);
                }
                selection.push_back(std::move(item));
            }
            TransferController batch(true);
            batch.start_reviewed(batch_root, std::move(selection), {},
                                 std::make_shared<const DatabaseContent>(read_database(database)));
            const auto done = wait_for_transfer(batch);
            require(done.stage == TransferStage::done, done.message.c_str());
            const auto db = batch_root / "iPod_Control" / "iTunes" / "iTunesDB";
            require(done.files_done == 4 && done.item_label == "Selection 3 · Batch show" &&
                    read_database(read_bytes(db)).tracks.size() == 4 &&
                    read_bytes(db.parent_path() / "iTunesDB.deintunes-backup") == database,
                    "The mixed selection did not reach the device in a single transaction");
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
            require(finish.item_number == 2 && finish.item_label.startsWith("Episode 2"),
                    "The last transfer item does not match the second file");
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

            using namespace deintunes::ipod;
            const auto prior_artwork = directory_files(artwork_dir);
            const auto database_path = cover_root / "iPod_Control" / "iTunes" / "iTunesDB";
            const auto initial = read_bytes(database_path);
            const auto make_item = [&](const char* title, MediaKind kind, const Bytes& picture) {
                TransferSource source{temp.path / (std::string(title) + ".mp3"), kind, {}};
                source.metadata.kind = kind;
                source.metadata.title = title;
                if (picture.empty()) write_mp3(source.file);
                else write_mp3_with_cover(source.file, picture);
                return source;
            };
            const auto red = cover_bitmap(), blue = cover_bitmap(0x20, 0xE0);
            auto replacement = make_item("Episode 2", MediaKind::podcast, blue);
            std::vector<TransferSource> items{
                {mp3, MediaKind::podcast, {}}, // skipped
                make_item("Broken", MediaKind::music, Bytes{1, 2, 3}),
                make_item("Red", MediaKind::music, red),
                replacement, // overwrite audio, retain previous artwork
                make_item("Plain", MediaKind::music, {}),
                make_item("Blue", MediaKind::podcast, blue),
                make_item("Same album", MediaKind::music, red)};
            TransferController mixed(true);
            mixed.start(cover_root, std::move(items));
            require(wait_for_duplicate(mixed).existing_label == "Episode 1", "Unexpected first conflict");
            mixed.resolve_duplicate(false);
            require(wait_for_duplicate(mixed).existing_label == "Episode 2", "Unexpected second conflict");
            mixed.resolve_duplicate(true);
            const auto done = wait_for_transfer(mixed);
            require(done.stage == TransferStage::done, done.message.c_str());
            require(done.files_done == 6 && done.skipped == 1 && done.replaced == 1 &&
                    read_bytes(database_path.parent_path() / "iTunesDB.deintunes-backup") == initial,
                    "The mixed cover batch did not commit in one transaction");
            const auto db = read_database(read_bytes(database_path));
            const auto catalog = read_artwork_catalog(cover_root);
            require(db.tracks.size() == 7 && catalog && catalog->images.size() == 4 &&
                    catalog->next_image_id == 5, "Incorrect number of new tracks or artwork entries");
            const auto number = [&](std::size_t index, const char* field) {
                return std::get<std::uint64_t>(*db.field(db.tracks.at(index).chunk, field));
            };
            const std::uint32_t expected_ids[]{0, 1, 0, 2, 0, 3, 4};
            for (std::size_t i = 0; i < db.tracks.size(); ++i) {
                const auto id = expected_ids[i];
                require(number(i, "artwork_id_ref") == id && number(i, "artwork_count") == (id ? 1U : 0U),
                        "A missing, invalid or replaced picture shifted another track's artwork link");
                if (!id) continue;
                const auto& image = catalog->images.at(id - 1);
                require(image.image_id == id && image.track_persistent_id == number(i, "db_track_id"),
                        "An artwork record points to the wrong persistent track");
                const auto preview = read_artwork_preview(cover_root, *catalog, id);
                require(preview && preview->rgb.size() >= 3 &&
                        (id == 3 ? preview->rgb[0] < preview->rgb[2] : preview->rgb[0] > preview->rgb[2]),
                        "The track resolves to a missing or incorrect cover");
            }
            const auto& first = catalog->images[1].thumbnails;
            const auto& other = catalog->images[2].thumbnails;
            const auto& same = catalog->images[3].thumbnails;
            require(!first.empty() && first.size() == other.size() && first.size() == same.size(),
                    "Cover batch lost a device format");
            for (std::size_t i = 0; i < first.size(); ++i) {
                require(first[i].filename == other[i].filename && first[i].offset != other[i].offset &&
                        first[i].filename == same[i].filename && first[i].offset == same[i].offset,
                        "The batch did not pack distinct images and share identical frames");
            }
            for (const auto& [path, bytes] : prior_artwork)
                if (path.extension() == ".ithmb")
                    require(read_bytes(path) == bytes, "The batch rewrote an existing thumbnail shard");

            // Block only the final iTunesDB write, after the new ArtworkDB,
            // shards and audio files have all reached the simulated device.
            const auto old_db = read_bytes(database_path);
            const auto old_art = directory_files(artwork_dir);
            const auto music_dir = cover_root / "iPod_Control" / "Music";
            const auto old_media = directory_files(music_dir);
            const auto blocked = database_path.parent_path() / "iTunesDB.deintunes-tmp";
            std::filesystem::create_directories(blocked);
            write_bytes(blocked / "keep", Bytes{1});
            second.start(cover_root, {make_item("Rollback 1", MediaKind::music, red),
                                      make_item("Rollback 2", MediaKind::podcast, blue)});
            require(wait_for_transfer(second).stage == TransferStage::failed &&
                    read_bytes(database_path) == old_db &&
                    directory_files(artwork_dir) == old_art && directory_files(music_dir) == old_media,
                    "A failed final database write left a partial artwork batch");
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
