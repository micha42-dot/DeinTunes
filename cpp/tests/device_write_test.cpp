// SPDX-License-Identifier: MIT
#include "deintunes/ipod/device_write.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/eject.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/hash72.hpp"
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
Bytes fixture_database(std::uint16_t scheme = 1, std::uint8_t rating = 0) {
    auto track = header("mhit", 212);
    put(track, 16, 1);
    put(track, 31, rating);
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

    // A HASH72 device signs with the material it carries in
    // iPod_Control/Device/HashInfo; without that file the write is refused.
    auto hash72 = make_device(temp.path / "h72", fixture_database(2));
    const auto hash72_bare = inspect_device(hash72.root);
    require(hash72_bare.hashing_scheme == 2, "HASH72 scheme was not read");
    require(!hash72_bare.has_hash72_info,
            "A device without HashInfo reported signing material");
    rejects([&] { commit_transfer(hash72_bare, request); },
            "HASH72 without HashInfo was written");

    // With the material the same commit signs the database for that device.
    Bytes material(54, 0);
    const std::string_view hash_magic{"HASHv0"};
    std::copy(hash_magic.begin(), hash_magic.end(), material.begin());
    for (std::size_t index = 6; index < 54; ++index)
        material[index] = static_cast<std::uint8_t>(index);
    write_bytes(hash72.root / "iPod_Control" / "Device" / "HashInfo", material);
    const auto hash72_info = inspect_device(hash72.root);
    require(hash72_info.has_hash72_info, "The HashInfo material was not read");
    auto hash72_request = request;
    hash72_request.device_locations = {":iPod_Control:Music:F02:H72.mp3"};
    const auto hash72_result = commit_transfer(hash72_info, hash72_request);
    require(hash72_result.hashing_scheme == 2, "HASH72 commit result is wrong");
    const auto committed_hash72 = read_file(hash72.database);
    const Hash72Info signing{hash72_info.hash72_uuid, hash72_info.hash72_random,
                             hash72_info.hash72_iv};
    require(verify_hash72(committed_hash72, signing), "HASH72 database is not signed");

    // The real Nano case: a compressed iTunesCDB that still carries HASH72.
    auto hash72_cdb = make_device(temp.path / "h72cdb", encode_itunescdb(fixture_database(2)));
    write_bytes(hash72_cdb.root / "iPod_Control" / "Device" / "HashInfo", material);
    const auto hash72_cdb_info = inspect_device(hash72_cdb.root);
    require(hash72_cdb_info.compressed && hash72_cdb_info.has_hash72_info,
            "The compressed HASH72 device was not recognised");
    auto hash72_cdb_request = request;
    hash72_cdb_request.device_locations = {":iPod_Control:Music:F03:H72CDB.mp3"};
    const auto hash72_cdb_result = commit_transfer(hash72_cdb_info, hash72_cdb_request);
    require(hash72_cdb_result.compressed && hash72_cdb_result.hashing_scheme == 2,
            "The compressed HASH72 commit result is wrong");
    const auto committed_cdb = read_file(hash72_cdb.database);
    const Hash72Info cdb_signing{hash72_cdb_info.hash72_uuid, hash72_cdb_info.hash72_random,
                                 hash72_cdb_info.hash72_iv};
    require(verify_hash72(committed_cdb, cdb_signing),
            "The compressed HASH72 database is not signed");
    require(decode_itunes_database(committed_cdb).source_was_compressed,
            "The committed HASH72 envelope is not compressed");

    // A device whose HashInfo file is gone keeps working when its database still
    // carries a valid signature: the material is extracted from it.
    std::filesystem::remove(hash72.root / "iPod_Control" / "Device" / "HashInfo");
    const auto hash72_recovered = inspect_device(hash72.root);
    require(hash72_recovered.has_hash72_info,
            "The signing material was not recovered from the signature");
    auto recovered_request = request;
    recovered_request.device_locations = {":iPod_Control:Music:F04:H72R.mp3"};
    const auto recovered_result = commit_transfer(hash72_recovered, recovered_request);
    require(recovered_result.hashing_scheme == 2, "The recovered commit result is wrong");
    const Hash72Info recovered_info{hash72_recovered.hash72_uuid,
                                    hash72_recovered.hash72_random,
                                    hash72_recovered.hash72_iv};
    require(verify_hash72(read_file(hash72.database), recovered_info),
            "The recovered commit is not signed");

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

        const auto db = read_file(art.database);
        const auto previous = read_file(artwork_dir / "ArtworkDB");
        art_request.artwork.back().bytes = Bytes{4, 3, 2, 1};
        art_request.expected_artwork = previous;
        rejects([&] { commit_transfer(art_info, art_request); }, "A batch overwrote an occupied shard");
        art_request.artwork.front().filename = "F1061_2.ithmb";
        art_request.expected_artwork = Bytes{};
        rejects([&] { commit_transfer(art_info, art_request); }, "A newly created ArtworkDB was overwritten");
        art_request.expected_artwork = Bytes{1, 2, 3, 5};
        rejects([&] { commit_transfer(art_info, art_request); }, "A changed ArtworkDB was overwritten");
        require(read_file(art.database) == db && read_file(artwork_dir / "ArtworkDB") == previous &&
                !std::filesystem::exists(artwork_dir / "F1061_2.ithmb"),
                "A stale artwork request modified the device");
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
void removal_checks() {
    Temporary temp;
    const auto device = make_device(temp.path, fixture_database(0));
    const auto info = inspect_device(device.root);
    const auto folder = info.ipod_control / "Music" / "F00";
    std::filesystem::create_directories(folder);
    const Bytes payload{1, 2, 3, 4};
    write_bytes(folder / "OLD.mp3", payload);
    RemovalCommitRequest request;
    request.database = read_file(info.database_path);
    request.device_locations = {":iPod_Control:Music:F00:OLD.mp3"};
    const auto result = commit_removal(info, request, {});
    require(result.files_removed == 1, "The removed file survived the commit");
    require(!std::filesystem::exists(folder / "OLD.mp3"), "The removed file survived the commit");
    require(std::filesystem::is_regular_file(result.backup), "No database backup was kept");
    require(std::filesystem::is_regular_file(info.database_path), "The database is missing after removal");
    require(std::filesystem::exists(info.ipod_control), "iPod_Control was removed with the folder");
    // Unsafe and duplicate targets are refused before anything is written.
    request.device_locations = {":iPod_Control:Music:F00:A.mp3", ":iPod_Control:Music:F00:A.mp3"};
    rejects([&] { commit_removal(info, request, {}); }, "A duplicate removal target was accepted");
    request.device_locations = {":iPod_Control:Music:F00:../bad.mp3"};
    rejects([&] { commit_removal(info, request, {}); }, "An unsafe removal target was accepted");
    request.device_locations = {};
    rejects([&] { commit_removal(info, request, {}); }, "An empty removal was accepted");
}
void mixed_write_checks() {
    Temporary temp;
    const auto device = make_device(temp.path, fixture_database(0));
    const auto info = inspect_device(device.root);
    const auto original = read_file(info.database_path);
    const auto folder = info.ipod_control / "Music" / "F00";
    std::filesystem::create_directories(folder);
    const Bytes payload{1, 2, 3, 4};
    write_bytes(folder / "OLD.mp3", payload);
    const auto staged = device.staged / "NEW.mp3";
    write_bytes(staged, payload);

    auto draft = fixture_database(0);
    const auto db = read_database(draft);
    const auto& record = db.tracks.front();
    const auto location = write_mhod_text(2, ":iPod_Control:Music:F00:NEW.mp3");
    const auto at = record.metadata.back().chunk.offset;
    std::copy(location.begin(), location.end(), draft.begin() + static_cast<std::ptrdiff_t>(at));
    TransferCommitRequest request;
    request.expected_source = original;
    request.database = draft;
    request.staged_files = {staged};
    request.device_locations = {":iPod_Control:Music:F00:NEW.mp3"};
    request.remove_locations = {":iPod_Control:Music:F00:OLD.mp3"};

    std::stop_source stop;
    rejects([&] { commit_transfer(info, request, stop.get_token(),
        [&](std::size_t, std::uintmax_t bytes) { if (bytes > 0) stop.request_stop(); }); },
        "A cancelled payload write reached the database swap");
    require(read_file(info.database_path) == original && read_file(folder / "OLD.mp3") == payload &&
            !std::filesystem::exists(folder / "NEW.mp3"), "Cancellation damaged the old state or left a partial file");

    auto shared_path = request;
    shared_path.database = original;
    shared_path.staged_files.clear();
    shared_path.device_locations.clear();
    require(commit_transfer(info, shared_path).files_removed == 0 && read_file(folder / "OLD.mp3") == payload,
            "A path still referenced by the new database was deleted");

    auto stale = original;
    stale[31] ^= 1;
    request.expected_source = stale;
    rejects([&] { commit_transfer(info, request); }, "A stale reviewed batch reached the payload write");
    require(read_file(info.database_path) == original && !std::filesystem::exists(folder / "NEW.mp3"),
            "Stale sync modified the device");

    request.expected_source = original;
    const auto result = commit_transfer(info, request);
    require(result.files_removed == 1 && result.files_written == 1 && result.cleanup_errors.empty() &&
            read_file(folder / "NEW.mp3") == payload && !std::filesystem::exists(folder / "OLD.mp3"),
            "Mixed sync did not install the replacement before deleting the obsolete file");
}
void eject_checks() {
    Temporary temp;
    // Nothing is guessed: an empty or missing path is refused outright.
    const auto empty = eject_device({});
    require(empty.refused && !empty.ejected, "An empty eject path was accepted");
    const auto missing = eject_device(temp.path / "missing");
    require(missing.refused && !missing.ejected, "A missing eject path was accepted");
    // A folder without iPod_Control is not an iPod.
    std::filesystem::create_directories(temp.path / "plain");
    const auto plain = eject_device(temp.path / "plain");
    require(plain.refused && !plain.ejected, "A folder without iPod_Control was accepted");
    // A virtual iPod lives inside the host volume; handing it to an eject API
    // could detach the system disk, so it must be closed without one.
    const auto virtual_ipod = temp.path / "virtual";
    std::filesystem::create_directories(virtual_ipod / "iPod_Control");
    write_text(virtual_ipod / "iPodInfo.json", "{}");
    const auto virtual_result = eject_device(virtual_ipod);
    require(virtual_result.ejected && !virtual_result.refused,
        "A virtual iPod needed an operating-system eject");
    // A real device tree inside the host volume is refused before any drive
    // letter is opened.
    const auto nested = temp.path / "nested";
    std::filesystem::create_directories(nested / "iPod_Control");
    const auto nested_result = eject_device(nested);
    require(!nested_result.ejected, "A nested device tree was ejected");
    require(nested_result.refused, "A nested device tree was not refused");
#if defined(_WIN32)
    require(nested_result.message.find("root") != std::string::npos,
        "The nested refusal does not explain the volume-root check");
#endif
}
} // namespace

Bytes play_counts_file(const std::vector<std::array<std::uint32_t, 6>>& rows) {
    Bytes bytes = header("mhdp", 16);
    put(bytes, 4, 16);
    put(bytes, 8, 28);
    put(bytes, 12, rows.size());
    for (const auto& row : rows) {
        Bytes entry(28);
        put(entry, 0, row[0]);
        put(entry, 4, row[1]);
        put(entry, 8, row[2]);
        put(entry, 12, row[3]);
        put(entry, 20, row[4]);
        put(entry, 24, row[5]);
        bytes.insert(bytes.end(), entry.begin(), entry.end());
    }
    return bytes;
}

void play_count_checks() {
    Temporary temp;
    const auto device = make_device(temp.path, fixture_database(0));
    const auto info = inspect_device(device.root);
    require(info.hashing_scheme == 0 && info.has_database, "Play Counts fixture device differs");
    const auto time = DeviceTimeContext::fixed_offset(7200);
    // One entry played twice and skipped once, with a new rating and bookmark.
    write_bytes(info.itunes_dir / "Play Counts", play_counts_file({{2, 3'000'000'000u, 5000, 60, 1, 0}}));
    write_text(info.itunes_dir / "iTunesStats", "stale");
    const auto entries = read_play_counts(device.root);
    require(entries && entries->size() == 1, "The fixture Play Counts file was not read");
    const auto result = commit_play_counts(info, time, {});
    require(result.committed && result.changed_tracks == 1, "Play Counts were not committed");
    require(result.plays == 1 && result.skips == 1 && result.ratings == 1, "Merge statistics differ");
    require(!std::filesystem::exists(info.itunes_dir / "Play Counts"), "Play Counts survived the commit");
    require(!std::filesystem::exists(info.itunes_dir / "iTunesStats"), "iTunesStats survived the commit");
    require(std::filesystem::is_regular_file(result.backup), "No database backup was kept");
    require(std::filesystem::is_regular_file(info.database_path), "The device database is missing");
    // The folded counters are on disk, the record keeps its profile and the file
    // is still one readable database.
    const auto updated = read_database_file(info.database_path);
    require(updated.tracks.size() == 1 && updated.tracks[0].chunk.header_length == 212,
        "The committed database changed shape");
    const auto value = [&](std::string_view name) {
        const auto field = updated.field(updated.tracks[0].chunk, name);
        return field && std::holds_alternative<std::uint64_t>(*field) ? std::get<std::uint64_t>(*field) : 0ULL;
    };
    require(value("play_count_1") == 2 && value("play_count_2") == 2, "The play count was not folded");
    require(value("bookmark_time") == 5000, "The bookmark was not folded");
    require(value("rating") == 60, "The rating was not folded");
    require(value("last_played") == 3'000'000'000u, "The played timestamp lost its device time");
    require(value("skip_count") == 1, "The skip count was not folded");
    // With the file cleared the same commit has nothing to do and writes nothing.
    require(!read_play_counts(device.root), "The cleared Play Counts file is still readable");
    const auto again = commit_play_counts(info, time, {});
    require(!again.committed, "A second commit wrote without a Play Counts file");
    // A file whose entries carry no delta is left in place, as in the reference.
    write_bytes(info.itunes_dir / "Play Counts", play_counts_file({{0, 0, 0, 0, 0, 0}}));
    const auto idle = read_play_counts(device.root);
    require(idle && idle->size() == 1, "The idle Play Counts file was not read");
    const auto empty = commit_play_counts(info, time, {});
    require(!empty.committed, "An idle Play Counts file was committed");
    require(std::filesystem::is_regular_file(info.itunes_dir / "Play Counts"),
        "An idle Play Counts file was deleted");

    // A rating the user changed on the device keeps the replaced value as
    // app_rating — the libgpod convention the reference writer follows.
    Temporary rated;
    const auto rated_device = make_device(rated.path, fixture_database(0, 20));
    const auto rated_info = inspect_device(rated_device.root);
    write_bytes(rated_info.itunes_dir / "Play Counts", play_counts_file({{0, 0, 0, 60, 0, 0}}));
    const auto rated_result = commit_play_counts(rated_info, DeviceTimeContext::fixed_offset(7200), {});
    require(rated_result.committed && rated_result.ratings == 1, "A device rating was not folded");
    const auto rated_db = read_database_file(rated_info.database_path);
    const auto rated_value = [&](std::string_view name) {
        const auto field = rated_db.field(rated_db.tracks.at(0).chunk, name);
        return field && std::holds_alternative<std::uint64_t>(*field) ? std::get<std::uint64_t>(*field) : 0ULL;
    };
    require(rated_value("rating") == 60, "The device rating was not taken over");
    require(rated_value("app_rating") == 20, "The replaced rating was not kept as app_rating");
}
void database_edit_checks() {
    Temporary temp;
    const auto original = fixture_database(1, 20);
    const auto device = make_device(temp.path, original);
    const auto info = inspect_device(device.root);
    const auto before = read_file(info.database_path);
    const auto expected = decode_itunes_database(before).bytes;
    auto draft = expected;
    const auto parsed = read_database(draft);
    draft.at(parsed.tracks[0].chunk.offset + 31) = 60;
    const auto payload_path = info.root / "iPod_Control" / "Music" / "F00" / "OLD.mp3";
    std::filesystem::create_directories(payload_path.parent_path()); write_text(payload_path, "unchanged payload");
    const auto result = commit_database_edit(info, expected, draft);
    require(std::filesystem::is_regular_file(result.backup) && read_file(payload_path) == Bytes({'u','n','c','h','a','n','g','e','d',' ','p','a','y','l','o','a','d'}),
        "Database-only edit removed media or omitted its backup");
    const auto saved = read_file(info.database_path);
    require(saved != before && verify_hash58(saved, info.identity.firewire_id), "Database-only edit was not signed and written");
    rejects([&] { (void)commit_database_edit(info, expected, draft); }, "A stale reviewed source overwrote the newer device database");
    require(read_file(info.database_path) == saved, "Rejected stale edit changed the database");
    auto changed_identity = saved;
    put(changed_identity, parsed.tracks[0].chunk.offset + 16, 2);
    rejects([&] { (void)commit_database_edit(info, saved, changed_identity); }, "Database-only edit changed track identities");
    require(read_file(info.database_path) == saved && read_file(payload_path).size() == 17, "Rejected edit touched media");
    RemovalCommitRequest removal; removal.database = saved;
    rejects([&] { (void)commit_removal(info, removal); }, "The dedicated removal API accepts an empty deletion request");
}
int main() {
    try {
        checks();
        play_count_checks();
        removal_checks();
        mixed_write_checks();
        database_edit_checks();
        eject_checks();
        std::cout << "Validated device inspection, exclusive lock, HASH58 and HASH72 signing, atomic database "
                     "replacement, Play Counts folding/clearing, removal, safe eject refusals, backup and "
                     "rejection paths\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
