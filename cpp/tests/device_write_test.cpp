// SPDX-License-Identifier: MIT
#include "deintunes/ipod/device_write.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) {
    try { operation(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size);
    std::copy_n(magic, 4, bytes.begin());
    put(bytes, 4, size);
    return bytes;
}
Bytes fixture_database(std::uint16_t scheme = 1) {
    auto track = header("mhit", 212);
    put(track, 16, 1);
    put(track, 208, 1);
    auto record = track;
    const auto title = write_mhod_text(1, "Existing");
    const auto location = write_mhod_text(2, ":iPod_Control:Music:F00:OLD.mp3");
    record.insert(record.end(), title.begin(), title.end());
    record.insert(record.end(), location.begin(), location.end());
    put(record, 8, record.size());
    put(record, 12, 2);
    auto list = header("mhlt", 12);
    put(list, 8, 1);
    list.insert(list.end(), record.begin(), record.end());
    auto dataset = header("mhsd", 16);
    put(dataset, 12, 1);
    dataset.insert(dataset.end(), list.begin(), list.end());
    put(dataset, 8, dataset.size());
    auto root = header("mhbd", 244);
    put(root, 12, 0); put(root, 16, 79); put(root, 20, 1);
    put(root, 24, 2000, 8); put(root, 32, 2, 2); put(root, 36, 3000, 8);
    put(root, 48, scheme, 2);
    root.insert(root.end(), dataset.begin(), dataset.end());
    put(root, 8, root.size());
    return root;
}
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-device-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
void write_text(const std::filesystem::path& file, std::string_view text) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot write test file");
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
}
void write_bytes(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot write test file");
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
Bytes read_file(const std::filesystem::path& file) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    require(bool(input), "Cannot read test file");
    const auto end = input.tellg();
    input.seekg(0);
    Bytes bytes(static_cast<std::size_t>(end));
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return bytes;
}
struct Device {
    std::filesystem::path root, database, staged;
    Bytes original;
    std::vector<std::uint8_t> firewire;
};
Device make_device(const std::filesystem::path& base, const Bytes& database_bytes, bool sysinfo = true) {
    Device device;
    device.root = base / "ipod";
    std::filesystem::create_directories(device.root / "iPod_Control" / "Device");
    std::filesystem::create_directories(device.root / "iPod_Control" / "iTunes");
    if (sysinfo)
        write_text(device.root / "iPod_Control" / "Device" / "SysInfo",
            "ModelNumStr: xA623\nFirewireGuid: 0011223344556677\npszSerialNumber: ABC123\n");
    device.firewire = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    device.original = database_bytes;
    device.database = device.root / "iPod_Control" / "iTunes" / "iTunesDB";
    write_bytes(device.database, database_bytes);
    device.staged = base / "staged";
    std::filesystem::create_directories(device.staged);
    return device;
}
void checks() {
    Temporary temp;
    auto device_database = fixture_database(1);
    const std::vector<std::uint8_t> firewire{0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
    sign_hash58(device_database, firewire);
    auto device = make_device(temp.path, device_database);

    const auto info = inspect_device(device.root);
    require(info.has_database && !info.compressed, "Device database was not detected");
    require(info.hashing_scheme == 1, "Hashing scheme was not read");
    require(info.identity.firewire_id == firewire, "FirewireGuid was not decoded");
    require(info.identity.serial_number == "ABC123" && info.identity.model_number == "xA623",
        "SysInfo identity was not parsed");
    require(std::filesystem::equivalent(info.database_path, device.database), "Database path is wrong");

    // The model is resolved from SysInfo alone; a missing file stays empty.
    // xA623 is not a real model row, so the fixture is rewritten with MB029.
    write_text(device.root / "iPod_Control" / "Device" / "SysInfo",
        "FirewireGuid: 0011223344556677\nModelNumStr: MB029\n");
    {
        const auto model = read_device_model(device.root / "iPod_Control");
        require(model.has_value() && model->family == "iPod Classic" && model->generation == "6th Gen",
            "Device model was not identified from SysInfo");
        require(!read_device_model(temp.path / "missing" / "iPod_Control").has_value(),
            "Missing SysInfo produced a device model");
    }
    write_text(device.root / "iPod_Control" / "Device" / "SysInfo",
        "FirewireGuid: 0011223344556677\npszSerialNumber: ABC123\nModelNumStr: xA623\n");
    const auto info_after = inspect_device(device.root);
    require(info_after.hashing_scheme == 1, "SysInfo rewrite changed the hashing scheme");

    const auto staged = device.staged / "ABC.mp3";
    write_text(staged, "payload-bytes-0123456789");
    TransferCommitRequest request;
    request.staged_files = {staged};
    request.device_locations = {":iPod_Control:Music:F00:ABCD.mp3"};
    request.database = fixture_database(1);

    const auto result = commit_transfer(info, request);
    require(result.files_written == 1 && result.hashing_scheme == 1 && !result.compressed,
        "Commit result is wrong");
    const auto committed = read_file(device.database);
    require(committed.size() == request.database.size(), "Committed database size differs");
    require(verify_hash58(committed, firewire), "Committed database is not signed");
    require(read_file(result.backup) == device_database, "Backup is not the previous database");
    const auto target = device.root / "iPod_Control" / "Music" / "F00" / "ABCD.mp3";
    require(std::filesystem::file_size(target) == std::filesystem::file_size(staged), "Payload size differs");
    require(!std::filesystem::exists(device.root / "iPod_Control" / ".deintunes-writer-lock"),
        "Writer lock was not released");
    require(!std::filesystem::exists(info.database_path.parent_path() / "iTunesDB.deintunes-tmp"),
        "Temporary database was left behind");

    // An existing device file is never overwritten and the database stays valid.
    const auto before = read_file(device.database);
    rejects([&] { commit_transfer(info, request); }, "Existing device file was overwritten");
    require(read_file(device.database) == before, "Rejected commit changed the database");

    auto other = request;
    other.device_locations = {":iPod_Control:Music:F00:OTHER.mp3"};
    std::filesystem::create_directories(device.root / "iPod_Control" / ".deintunes-writer-lock");
    rejects([&] { commit_transfer(info, other); }, "A second writer was accepted");
    std::filesystem::remove_all(device.root / "iPod_Control" / ".deintunes-writer-lock");

    std::stop_source stop;
    stop.request_stop();
    rejects([&] { commit_transfer(info, other, stop.get_token()); }, "Cancelled commit was accepted");
    require(!std::filesystem::exists(device.root / "iPod_Control" / "Music" / "F00" / "OTHER.mp3"),
        "Cancelled commit wrote payload");
    require(read_file(device.database) == before, "Cancelled commit changed the database");

    auto unsafe = other;
    unsafe.device_locations = {":iPod_Control:Music:F00:..:EVIL.mp3"};
    rejects([&] { commit_transfer(info, unsafe); }, "Traversal location was accepted");
    auto empty = other;
    empty.device_locations = {":iPod_Control:Music:F00:EMPTY.mp3"};
    empty.database.clear();
    rejects([&] { commit_transfer(info, empty); }, "Empty database draft was accepted");
    auto invalid = other;
    invalid.device_locations = {":iPod_Control:Music:F00:BAD.mp3"};
    invalid.database = {1, 2, 3, 4};
    rejects([&] { commit_transfer(info, invalid); }, "Unparseable database draft was accepted");
    auto mismatched = other;
    mismatched.staged_files.push_back(staged);
    rejects([&] { commit_transfer(info, mismatched); }, "Mismatched request was accepted");

    // A HASH58 device without SysInfo must never be written.
    auto bare = make_device(temp.path / "bare", device_database, false);
    const auto bare_info = inspect_device(bare.root);
    require(bare_info.identity.firewire_id.empty(), "Missing SysInfo produced a device identity");
    rejects([&] { commit_transfer(bare_info, request); }, "HASH58 without FirewireGuid was accepted");

    // HASH72/HASHAB still need the host USB identity.
    auto hash72 = make_device(temp.path / "h72", fixture_database(2));
    const auto hash72_info = inspect_device(hash72.root);
    require(hash72_info.hashing_scheme == 2, "HASH72 scheme was not read");
    rejects([&] { commit_transfer(hash72_info, request); }, "HASH72 device was written");

    // A compressed device gets a signed iTunesCDB envelope.
    auto compressed_bytes = encode_itunescdb(fixture_database(1));
    auto compressed = make_device(temp.path / "cdb", compressed_bytes);
    const auto compressed_info = inspect_device(compressed.root);
    require(compressed_info.compressed, "Compressed database was not detected");
    auto compressed_request = request;
    compressed_request.device_locations = {":iPod_Control:Music:F01:CDB.mp3"};
    const auto compressed_result = commit_transfer(compressed_info, compressed_request);
    require(compressed_result.compressed && compressed_result.hashing_scheme == 1,
        "Compressed commit result is wrong");
    const auto committed_compressed = read_file(compressed.database);
    require(verify_hash58(committed_compressed, compressed.firewire), "Compressed database is not signed");
    const auto decoded = decode_itunes_database(committed_compressed);
    require(decoded.source_was_compressed, "Committed envelope is not compressed");
    (void)read_database(std::move(decoded.bytes));
    require(std::filesystem::exists(compressed.root / "iPod_Control" / "Music" / "F01" / "CDB.mp3"),
        "Compressed commit lost its payload");

    // Artwork is written before the database; an existing shard is replaced and
    // an artwork-only commit needs no media file.
    {
        auto art = make_device(temp.path / "art", device_database);
        const auto art_info = inspect_device(art.root);
        TransferCommitRequest art_request;
        art_request.database = fixture_database(1);
        art_request.artwork.push_back({"F1061_1.ithmb", Bytes(16, 0x11)});
        art_request.artwork.push_back({"ArtworkDB", Bytes{1, 2, 3, 4}});
        const auto art_result = commit_transfer(art_info, art_request);
        require(art_result.artwork_files_written == 2 && art_result.files_written == 0,
            "Artwork-only commit result is wrong");
        const auto artwork_dir = art.root / "iPod_Control" / "Artwork";
        require(read_file(artwork_dir / "F1061_1.ithmb") == Bytes(16, 0x11), "Artwork shard bytes differ");
        require(read_file(artwork_dir / "ArtworkDB") == Bytes({1, 2, 3, 4}), "ArtworkDB bytes differ");
        require(!std::filesystem::exists(artwork_dir / "F1061_1.ithmb.deintunes-backup"),
            "Artwork backup was left behind");

        art_request.artwork[0].bytes = Bytes(8, 0x22);
        (void)commit_transfer(art_info, art_request);
        require(read_file(artwork_dir / "F1061_1.ithmb") == Bytes(8, 0x22), "Artwork shard was not replaced");
    }

    // A failure after the artwork write restores the previous shard and drops
    // every artwork file that did not exist before.
    {
        auto art = make_device(temp.path / "art2", device_database);
        const auto art_info = inspect_device(art.root);
        const auto artwork_dir = art.root / "iPod_Control" / "Artwork";
        std::filesystem::create_directories(artwork_dir);
        write_bytes(artwork_dir / "F1061_1.ithmb", Bytes(16, 0x11));
        // A non-empty directory at the backup path makes the database backup
        // fail, which happens after the artwork files were already replaced.
        const auto blocked = art.database.parent_path() / "iTunesDB.deintunes-backup";
        std::filesystem::create_directories(blocked);
        write_text(blocked / "keep.txt", "x");
        const auto before_db = read_file(art.database);
        TransferCommitRequest art_request;
        art_request.database = fixture_database(1);
        art_request.artwork.push_back({"F1061_1.ithmb", Bytes(8, 0x22)});
        art_request.artwork.push_back({"F1061_2.ithmb", Bytes(8, 0x33)});
        rejects([&] { commit_transfer(art_info, art_request); }, "Blocked backup was accepted");
        require(read_file(artwork_dir / "F1061_1.ithmb") == Bytes(16, 0x11),
            "Replaced artwork shard was not restored");
        require(!std::filesystem::exists(artwork_dir / "F1061_2.ithmb"), "New artwork shard survived the rollback");
        require(read_file(art.database) == before_db, "Failed commit changed the database");
    }

    // Unsafe or duplicate artwork names are rejected before anything is written.
    {
        auto art = make_device(temp.path / "art3", device_database);
        const auto art_info = inspect_device(art.root);
        for (const char* name : {"../evil.ithmb", "sub/F1061_1.ithmb", "C:F1061_1.ithmb", ""}) {
            TransferCommitRequest bad;
            bad.database = fixture_database(1);
            bad.artwork.push_back({name, Bytes(4, 1)});
            rejects([&] { commit_transfer(art_info, bad); }, "Unsafe artwork name was accepted");
        }
        TransferCommitRequest twice;
        twice.database = fixture_database(1);
        twice.artwork.push_back({"ArtworkDB", Bytes(4, 1)});
        twice.artwork.push_back({"ArtworkDB", Bytes(4, 2)});
        rejects([&] { commit_transfer(art_info, twice); }, "Duplicate artwork name was accepted");
        require(!std::filesystem::exists(art.root / "iPod_Control" / "Artwork"),
            "Rejected artwork request created the folder");
    }
}
} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated device inspection, exclusive lock, HASH58 signing, atomic database "
                     "replacement, backup and rejection paths\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
