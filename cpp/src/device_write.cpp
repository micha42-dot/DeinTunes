// SPDX-License-Identifier: MIT
// Protected device write path. Reference: retained iOpenPod hash58 writer.
#include "deintunes/ipod/device_write.hpp"
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/hash72.hpp"
#include "deintunes/ipod/device_integrity.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "binary.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#endif

namespace deintunes::ipod {
namespace {
using Bytes = std::vector<std::uint8_t>;

void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Device write cancelled");
}
std::string read_text(const std::filesystem::path& file, std::uintmax_t limit) {
    std::ifstream input(file, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read device file: " + file.string());
    std::string text(static_cast<std::size_t>(limit), '\0');
    input.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(input.gcount()));
    if (input.bad()) throw std::runtime_error("Cannot read device file: " + file.string());
    return text;
}
std::string trim(std::string_view value) {
    const auto begin = value.find_first_not_of(" \t\r\n");
    if (begin == std::string_view::npos) return {};
    const auto end = value.find_last_not_of(" \t\r\n");
    return std::string(value.substr(begin, end - begin + 1));
}
// SysInfo is a plain "Key: value" text file. Unknown keys stay ignored.
std::map<std::string, std::string> parse_sysinfo(std::string_view text) {
    std::map<std::string, std::string> result;
    std::size_t at = 0;
    while (at < text.size()) {
        const auto end = text.find_first_of("\r\n", at);
        const auto line = text.substr(at, end == std::string_view::npos ? std::string_view::npos : end - at);
        const auto colon = line.find(':');
        if (colon != std::string_view::npos) {
            auto key = trim(line.substr(0, colon));
            auto value = trim(line.substr(colon + 1));
            if (!key.empty() && !value.empty()) result[key] = std::move(value);
        }
        if (end == std::string_view::npos) break;
        at = end + 1;
    }
    return result;
}
std::optional<Bytes> decode_hex(std::string_view text) {
    if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text.remove_prefix(2);
    if (text.empty() || text.size() % 2 || text.size() > 64) return std::nullopt;
    Bytes result;
    for (std::size_t at = 0; at < text.size(); at += 2) {
        const auto digit = [](char ch) -> int {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
            return -1;
        };
        const auto high = digit(text[at]), low = digit(text[at + 1]);
        if (high < 0 || low < 0) return std::nullopt;
        result.push_back(static_cast<std::uint8_t>((high << 4) | low));
    }
    return result;
}
// ":iPod_Control:Music:F00:NAME.mp3" -> "iPod_Control/Music/F00/NAME.mp3".
// Every segment is validated; traversal, separators and empty segments are
// rejected before any path is joined with the device root.
std::filesystem::path device_relative(std::string_view location) {
    if (location.size() < 2 || location.front() != ':')
        throw std::invalid_argument("Device location must start with ':'");
    std::filesystem::path relative;
    std::size_t start = 1;
    while (start <= location.size()) {
        const auto end = location.find(':', start);
        const auto part = location.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (part.empty() || part == "." || part == ".." ||
            part.find('\\') != std::string_view::npos || part.find('/') != std::string_view::npos ||
            part.find('\0') != std::string_view::npos ||
            part.find_first_of("<>\"|?*") != std::string_view::npos ||
            part.back() == '.' || part.back() == ' ')
            throw std::invalid_argument("Unsafe device location segment");
        relative /= std::filesystem::path(std::u8string(
            reinterpret_cast<const char8_t*>(part.data()), part.size()));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    std::vector<std::string> segments;
    for (const auto& part : relative) {
        const auto value = part.u8string();
        segments.emplace_back(reinterpret_cast<const char*>(value.data()), value.size());
    }
    const auto digit = [](char ch) { return ch >= '0' && ch <= '9'; };
    if (segments.size() != 4 || segments[0] != "iPod_Control" || segments[1] != "Music" ||
        segments[2].size() != 3 || segments[2][0] != 'F' || !digit(segments[2][1]) || !digit(segments[2][2]))
        throw std::invalid_argument("Device location must be iPod_Control/Music/Fnn/NAME");
    return relative;
}
void check_media_path(const std::filesystem::path& root, const std::filesystem::path& relative) {
    auto current = root;
    for (const auto& part : relative) {
        current /= part;
        std::error_code error;
        const auto status = std::filesystem::symlink_status(current, error);
        if (error == std::errc::no_such_file_or_directory) break;
        if (error) throw std::system_error(error, "Cannot validate device media path");
        if (std::filesystem::is_symlink(status))
            throw std::runtime_error("Refusing to follow a link in the device media path");
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
            throw std::system_error(GetLastError(), std::system_category(), "Cannot validate device media path");
        if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
            throw std::runtime_error("Refusing to follow a reparse point in the device media path");
#endif
    }
}

std::u32string location_key(const std::filesystem::path& location) {
    const auto utf8 = location.generic_u8string();
    return fold_unicode_text({reinterpret_cast<const char*>(utf8.data()), utf8.size()});
}

std::set<std::u32string> media_locations(const DatabaseContent& db, const std::filesystem::path& root,
                                         std::stop_token stop) {
    std::set<std::u32string> locations;
    for (const auto& track : db.tracks) {
        check(stop);
        for (const auto& object : track.metadata) {
            if (object.type != 2 || !object.text) continue;
            try {
                locations.insert(location_key(root / device_relative(*object.text)));
            } catch (const std::invalid_argument&) {
                if (const auto location = resolve_device_track_path(root, *object.text))
                    locations.insert(location_key(*location));
            }
        }
    }
    return locations;
}

void copy_exclusive(const std::filesystem::path& source, const std::filesystem::path& target,
    std::uintmax_t expected, std::stop_token stop,
    const std::function<void(std::uintmax_t)>& copied) {
    std::ifstream input(source, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read staged file: " + source.string());
#ifdef _WIN32
    int fd = -1;
    if (_wsopen_s(&fd, target.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY,
                  _SH_DENYNO, _S_IREAD | _S_IWRITE) != 0)
        throw std::runtime_error("Cannot create a new device file: " + target.string());
    auto* file = _fdopen(fd, "wb");
    if (!file) _close(fd);
#else
    auto* file = std::fopen(target.c_str(), "wbx");
    if (!file) throw std::runtime_error("Cannot create a new device file: " + target.string());
#endif
    // A 1 MiB stack array overflows the default Windows thread stack once the
    // copy runs on a worker; the buffer belongs on the heap (§101).
    try {
        if (!file) throw std::runtime_error("Cannot open the new device file");
        auto buffer = std::make_unique<char[]>(1U << 20);
        std::uintmax_t written = 0;
        while (input) {
            check(stop);
            input.read(buffer.get(), static_cast<std::streamsize>(1U << 20));
            const auto got = static_cast<std::size_t>(input.gcount());
            if (!got) break;
            if (std::fwrite(buffer.get(), 1, got, file) != got)
                throw std::runtime_error("Cannot write device file");
            written += got;
            if (copied) copied(written);
        }
        if (input.bad()) throw std::runtime_error("Cannot read staged file");
        const auto close_result = std::fclose(file);
        file = nullptr;
        if (close_result != 0) throw std::runtime_error("Cannot flush device file");
        if (written != expected) throw std::runtime_error("Device file size differs from the staged file");
    } catch (...) {
        if (file) std::fclose(file);
        std::error_code ignored;
        std::filesystem::remove(target, ignored);
        throw;
    }
}
void write_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("Cannot create temporary file: " + file.string());
    output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    if (!output) throw std::runtime_error("Cannot write temporary file");
    output.close();
}
// Artwork names are bare basenames inside iPod_Control/Artwork: no separators,
// no traversal and no control characters. The directory is never caller-chosen.
std::string artwork_basename(std::string_view name) {
    if (name.empty() || name.size() > 255)
        throw std::invalid_argument("Artwork filename is empty or too long");
    if (name == "." || name == "..") throw std::invalid_argument("Artwork filename must name a file");
    for (const char ch : name) {
        const auto byte = static_cast<unsigned char>(ch);
        if (byte < 0x20 || byte > 0x7e || ch == '/' || ch == '\\' || ch == ':')
            throw std::invalid_argument("Unsafe artwork filename: " + std::string(name));
    }
    return std::string(name);
}
void replace_file(const std::filesystem::path& temporary, const std::filesystem::path& target) {
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::system_error(GetLastError(), std::system_category(), "Cannot replace the device file");
#else
    std::filesystem::rename(temporary, target);
#endif
}
Bytes read_bytes(const std::filesystem::path& file, std::uintmax_t limit) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot read database: " + file.string());
    const auto end = input.tellg();
    if (end < 0 || static_cast<std::uintmax_t>(end) > limit) throw std::runtime_error("Database exceeds the size limit");
    input.seekg(0);
    Bytes bytes(static_cast<std::size_t>(end));
    if (!bytes.empty() && !input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Cannot read database completely");
    return bytes;
}

// The database has to carry the device's own signature before it reaches disk.
// The signature covers the bytes as they are written, so it runs after the
// iTunesCDB compression.
void sign_for_device(const DeviceInfo& device, std::vector<std::uint8_t>& database,
                     std::stop_token stop) {
    if (device.hashing_scheme == 1) {
        sign_hash58(database, device.identity.firewire_id);
        if (!verify_hash58(database, device.identity.firewire_id))
            throw std::logic_error("HASH58 signature verification failed");
        return;
    }
    if (device.hashing_scheme == 2) {
        const Hash72Info info{device.hash72_uuid, device.hash72_random, device.hash72_iv};
        sign_hash72(database, info, stop);
        if (!verify_hash72(database, info, stop))
            throw std::logic_error("HASH72 signature verification failed");
    }
}

// A scheme the port cannot sign has to stop before anything is written.
void refuse_unsigned(const DeviceInfo& device) {
    if (device.hashing_scheme == 3)
        throw std::runtime_error(
            "This device needs HASHAB signing, which is not ported; refusing to write");
    if (device.hashing_scheme == 2 && !device.has_hash72_info)
        throw std::runtime_error(
            "This device needs HASH72 signing, but iPod_Control/Device/HashInfo is missing "
            "or unreadable; refusing to write");
}
} // namespace

DeviceInfo inspect_device(const std::filesystem::path& root, std::uintmax_t max_bytes) {
    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error)
        throw std::runtime_error("Device root is missing or not a directory: " + root.string());
    DeviceInfo info;
    info.root = std::filesystem::weakly_canonical(root, error);
    if (error) { error.clear(); info.root = root; }
    info.ipod_control = info.root / "iPod_Control";
    info.device_dir = info.ipod_control / "Device";
    info.itunes_dir = info.ipod_control / "iTunes";
    if (!std::filesystem::is_directory(info.ipod_control, error) || error)
        throw std::runtime_error("Target is not an iPod (iPod_Control is missing)");
    const auto sysinfo = info.device_dir / "SysInfo";
    if (std::filesystem::is_regular_file(sysinfo, error) && !error) {
        const auto text = parse_sysinfo(read_text(sysinfo, 256 * 1024));
        const auto value = [&](const char* key) {
            const auto found = text.find(key);
            return found == text.end() ? std::string{} : found->second;
        };
        info.identity.firewire_guid_hex = value("FirewireGuid");
        info.identity.serial_number = value("pszSerialNumber");
        info.identity.model_number = value("ModelNumStr");
        if (const auto canonical = canonical_model_number(info.identity.model_number); !canonical.empty())
            info.model = device_model(canonical);
        if (const auto bytes = decode_hex(info.identity.firewire_guid_hex))
            if (std::any_of(bytes->begin(), bytes->end(), [](auto byte) { return byte != 0; }))
                info.identity.firewire_id = *bytes;
    }
    // The HASH72 signing material is a plain file on the device, not a USB query
    // (device/info.py:1356-1374): "HASHv0", uuid, random part, IV, then optional
    // trailing bytes.
    const auto hash_info = info.device_dir / "HashInfo";
    error.clear();
    if (std::filesystem::is_regular_file(hash_info, error) && !error) {
        const auto material = read_bytes(hash_info, 64 * 1024);
        const std::string_view magic{"HASHv0"};
        if (material.size() >= 54 &&
            std::equal(magic.begin(), magic.end(), material.begin())) {
            std::copy_n(material.begin() + 6, 20, info.hash72_uuid.begin());
            std::copy_n(material.begin() + 26, 12, info.hash72_random.begin());
            std::copy_n(material.begin() + 38, 16, info.hash72_iv.begin());
            info.has_hash72_info = true;
        }
    }
    const auto plain = info.itunes_dir / "iTunesDB";
    const auto compressed = info.itunes_dir / "iTunesCDB";
    if (std::filesystem::is_regular_file(plain, error) && !error) info.database_path = plain;
    else if (error.clear(), std::filesystem::is_regular_file(compressed, error) && !error)
        info.database_path = compressed;
    if (!info.database_path.empty()) {
        const auto bytes = read_bytes(info.database_path, max_bytes);
        if (bytes.size() < 50 || std::string_view(reinterpret_cast<const char*>(bytes.data()), 4) != "mhbd")
            throw std::runtime_error("Device database does not start with an mhbd header");
        info.has_database = true;
        info.compressed = detail::read_le<std::uint32_t>(bytes, 12) == 2;
        info.database_version = detail::read_le<std::uint32_t>(bytes, 16);
        info.platform = detail::read_le<std::uint16_t>(bytes, 32);
        info.hashing_scheme = detail::read_le<std::uint16_t>(bytes, 48);
        // A HASH72 device whose HashInfo file is gone can still be written when
        // its database already carries a valid signature: the material is inside
        // that signature (device/info.py:1376-1390). A compressed envelope is not
        // decoded here, so the fallback only covers a plain iTunesDB.
        if (info.hashing_scheme == 2 && !info.has_hash72_info && !info.compressed) {
            try {
                if (const auto recovered =
                        extract_hash72_info(bytes, std::array<std::uint8_t, 20>{}, {})) {
                    info.hash72_uuid = recovered->uuid;
                    info.hash72_random = recovered->random_part;
                    info.hash72_iv = recovered->iv;
                    info.has_hash72_info = true;
                }
            } catch (const std::exception&) {
                // A database without a usable signature simply keeps no material,
                // and the writer refuses it later with a clear message.
            }
        }
    }
    return info;
}

std::optional<DeviceModel> read_device_model(const std::filesystem::path& ipod_control,
    std::uintmax_t max_bytes) {
    const auto sysinfo = ipod_control / "Device" / "SysInfo";
    std::error_code error;
    if (!std::filesystem::is_regular_file(sysinfo, error) || error) return std::nullopt;
    try {
        const auto text = parse_sysinfo(read_text(sysinfo, max_bytes));
        const auto found = text.find("ModelNumStr");
        if (found == text.end()) return std::nullopt;
        const auto canonical = canonical_model_number(found->second);
        if (canonical.empty()) return std::nullopt;
        return device_model(canonical);
    } catch (const std::exception&) {
        return std::nullopt; // a broken SysInfo must not break the UI refresh
    }
}

DeviceLock::DeviceLock(std::filesystem::path ipod_control) {
    path_ = ipod_control / ".deintunes-writer-lock";
    std::error_code error;
    if (!std::filesystem::create_directory(path_, error)) {
        if (error) throw std::runtime_error("Cannot create the device writer lock: " + error.message());
        throw std::runtime_error("Another writer holds the device lock at " + path_.string() +
                                 " (remove that directory only if no other copy is running)");
    }
    std::ofstream marker(path_ / "owner.txt", std::ios::binary | std::ios::trunc);
    marker << "DeinTunes writer lock\nRemove only after confirming no write is in progress.\n";
}
DeviceLock::~DeviceLock() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
}

TransferCommitResult commit_transfer(const DeviceInfo& device, const TransferCommitRequest& request,
    std::stop_token stop, const std::function<void(std::size_t, std::uintmax_t)>& copied) {
    check(stop);
    if (request.staged_files.size() != request.device_locations.size())
        throw std::invalid_argument("Staged files and device locations differ in count");
    if (request.staged_files.empty() && request.artwork.empty() && request.remove_locations.empty())
        throw std::invalid_argument("A commit needs at least one media or artwork change");
    if (request.database.empty()) throw std::invalid_argument("A commit needs a database draft");
    if (!device.has_database || device.database_path.empty())
        throw std::invalid_argument("The device has no database to replace");
    refuse_unsigned(device);
    if (device.hashing_scheme == 1 && device.identity.firewire_id.empty())
        throw std::runtime_error("HASH58 device without a usable FirewireGuid in SysInfo");
    // The draft must be a complete, parseable database before anything is touched.
    const auto draft = read_database(request.database, stop);

    DeviceLock lock(device.ipod_control);

    std::vector<std::filesystem::path> removals;
    if (!request.expected_source.empty()) {
        const auto disk = read_bytes(device.database_path, 512ULL * 1024 * 1024);
        auto decoded = decode_itunes_database(disk, 512ULL * 1024 * 1024, stop);
        if (!std::ranges::equal(decoded.bytes, request.expected_source))
            throw std::runtime_error("The iPod database changed. Reload it and review the sync again.");
        if (!request.remove_locations.empty()) {
            const auto original = read_database(std::move(decoded.bytes), stop);
            const auto before = media_locations(original, device.root, stop);
            const auto after = media_locations(draft, device.root, stop);
            std::set<std::u32string> seen;
            for (const auto& location : request.remove_locations) {
                check(stop);
                const auto relative = device_relative(location);
                const auto key = location_key(device.root / relative);
                if (!before.contains(key))
                    throw std::invalid_argument("Removal location is absent from the reviewed database");
                if (after.contains(key) || !seen.insert(key).second) continue;
                check_media_path(device.root, relative);
                removals.push_back(device.root / relative);
            }
        }
    } else if (!request.remove_locations.empty()) {
        throw std::invalid_argument("Media removal requires the reviewed database");
    }

    // Validate the whole request against the current device state first.
    std::vector<std::filesystem::path> targets;
    std::vector<std::uintmax_t> sizes;
    targets.reserve(request.staged_files.size());
    sizes.reserve(request.staged_files.size());
    for (std::size_t i = 0; i < request.staged_files.size(); ++i) {
        check(stop);
        const auto relative = device_relative(request.device_locations[i]);
        check_media_path(device.root, relative);
        const auto target = device.root / relative;
        std::error_code error;
        if (std::filesystem::exists(target, error) && !error)
            throw std::runtime_error("Refusing to overwrite an existing device file: " + target.string());
        error.clear();
        if (!std::filesystem::is_regular_file(request.staged_files[i], error) || error)
            throw std::runtime_error("Staged file is missing: " + request.staged_files[i].string());
        const auto size = std::filesystem::file_size(request.staged_files[i], error);
        if (error) throw std::runtime_error("Cannot size the staged file: " + error.message());
        targets.push_back(target);
        sizes.push_back(size);
    }

    // Artwork targets are validated before anything is written. Replacing an
    // existing shard is expected; duplicates in one request are not.
    std::vector<std::filesystem::path> artwork_targets;
    artwork_targets.reserve(request.artwork.size());
    std::set<std::filesystem::path> artwork_seen;
    for (const auto& file : request.artwork) {
        check(stop);
        if (file.bytes.size() > 512ULL * 1024 * 1024)
            throw std::invalid_argument("Artwork file exceeds the size limit: " + file.filename);
        const auto name = artwork_basename(file.filename);
        const auto target = device.ipod_control / "Artwork" / name;
        check_media_path(device.root, std::filesystem::path("iPod_Control") / "Artwork" / name);
        if (!artwork_seen.insert(target).second)
            throw std::invalid_argument("Duplicate artwork filename: " + file.filename);
        if (request.expected_artwork) {
            if (name == "ArtworkDB") {
                const auto& expected = *request.expected_artwork;
                if (expected.empty() ? std::filesystem::exists(target)
                                     : read_bytes(target, expected.size()) != expected)
                    throw std::runtime_error("ArtworkDB changed. Reload the iPod and retry the transfer.");
            } else if (std::filesystem::exists(target)) {
                throw std::runtime_error("Refusing to overwrite an existing artwork shard: " + name);
            }
        }
        artwork_targets.push_back(target);
    }

    // Compress first, then sign: the signature must cover the bytes on disk.
    Bytes database = request.database;
    if (device.compressed) database = encode_itunescdb(database, 1, 512ULL * 1024 * 1024, stop);
    sign_for_device(device, database, stop);
    if (device.compressed) {
        auto decoded = decode_itunes_database(database, 512ULL * 1024 * 1024, stop);
        (void)read_database(std::move(decoded.bytes), stop);
    }
    check(stop);

    const auto database_path = device.database_path;
    const auto suffix = database_path.filename().string();
    const auto temporary = database_path.parent_path() / (suffix + ".deintunes-tmp");
    const auto backup = database_path.parent_path() / (suffix + ".deintunes-backup");
    std::vector<std::filesystem::path> created;
    created.reserve(targets.size());
    struct ArtworkUndo {
        std::filesystem::path target, backup, temporary;
        bool existed = false;
        bool replaced = false;
    };
    std::vector<ArtworkUndo> artwork_undo;
    artwork_undo.reserve(request.artwork.size());
    std::size_t artwork_files_written = 0;
    TransferCommitResult result;
    result.backup = backup;
    result.database = database_path;
    result.compressed = device.compressed;
    result.hashing_scheme = device.hashing_scheme;
    result.cleanup_errors.reserve(removals.size());
    std::error_code error;
    try {
        // Payload first: the new database must never reference a missing file.
        std::uintmax_t copied_bytes = 0;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            check(stop);
            std::filesystem::create_directories(targets[i].parent_path(), error);
            if (error) throw std::runtime_error("Cannot create the device media folder: " + error.message());
            copy_exclusive(request.staged_files[i], targets[i], sizes[i], stop,
                [&](std::uintmax_t position) {
                    if (copied) copied(i, copied_bytes + position);
                });
            created.push_back(targets[i]);
            copied_bytes += sizes[i];
            if (copied) copied(i + 1, copied_bytes);
        }
        check(stop);
        // Artwork follows the media and precedes the database, so neither a
        // track nor an ArtworkDB entry can point at missing artwork. Each file
        // is verified before it replaces the previous one and keeps a backup.
        for (std::size_t i = 0; i < request.artwork.size(); ++i) {
            check(stop);
            const auto& target = artwork_targets[i];
            std::filesystem::create_directories(target.parent_path(), error);
            if (error) throw std::runtime_error("Cannot create the artwork folder: " + error.message());
            const auto name = target.filename().string();
            auto& undo = artwork_undo.emplace_back();
            undo.target = target;
            undo.backup = target.parent_path() / (name + ".deintunes-backup");
            undo.temporary = target.parent_path() / (name + ".deintunes-tmp");
            error.clear();
            undo.existed = std::filesystem::is_regular_file(target, error) && !error;
            error.clear();
            if (undo.existed) {
                std::filesystem::remove(undo.backup, error);
                error.clear();
                std::filesystem::copy_file(target, undo.backup,
                    std::filesystem::copy_options::overwrite_existing, error);
                if (error) throw std::runtime_error("Cannot back up the artwork file: " + error.message());
            }
            std::filesystem::remove(undo.temporary, error);
            error.clear();
            write_file(undo.temporary, request.artwork[i].bytes);
            if (read_bytes(undo.temporary, 512ULL * 1024 * 1024) != request.artwork[i].bytes)
                throw std::runtime_error("Temporary artwork file differs from the prepared bytes");
            replace_file(undo.temporary, target);
            undo.replaced = true;
            ++artwork_files_written;
        }
        check(stop);
        // Keep exactly one previous database, then replace the file.
        std::filesystem::remove(backup, error);
        error.clear();
        std::filesystem::copy_file(database_path, backup, std::filesystem::copy_options::overwrite_existing, error);
        if (error) throw std::runtime_error("Cannot back up the device database: " + error.message());
        std::filesystem::remove(temporary, error);
        error.clear();
        write_file(temporary, database);
        const auto written = read_bytes(temporary, 512ULL * 1024 * 1024);
        if (written != database) throw std::runtime_error("Temporary database differs from the prepared bytes");
        check(stop);
        replace_file(temporary, database_path);
    } catch (...) {
        // Roll back in reverse order and leave the device as it was.
        error.clear();
        std::filesystem::remove(temporary, error);
        for (auto it = artwork_undo.rbegin(); it != artwork_undo.rend(); ++it) {
            error.clear();
            if (it->existed && it->replaced) {
                try { replace_file(it->backup, it->target); }
                catch (...) { continue; } // retain the backup for recovery
            } else if (it->replaced) {
                std::filesystem::remove(it->target, error);
                error.clear();
            }
            std::filesystem::remove(it->backup, error);
            error.clear();
            std::filesystem::remove(it->temporary, error);
        }
        for (auto it = created.rbegin(); it != created.rend(); ++it) {
            error.clear();
            std::filesystem::remove(*it, error);
        }
        throw;
    }
    result.files_written = created.size();
    result.artwork_files_written = artwork_files_written;
    for (const auto& undo : artwork_undo) {
        error.clear();
        std::filesystem::remove(undo.backup, error);
    }
    for (const auto& target : removals) {
        error.clear();
        const auto status = std::filesystem::symlink_status(target, error);
        if (error == std::errc::no_such_file_or_directory) continue;
        if (error || !std::filesystem::is_regular_file(status)) {
            result.cleanup_errors.push_back(target);
            continue;
        }
        if (std::filesystem::remove(target, error)) ++result.files_removed;
        if (error) result.cleanup_errors.push_back(target);
    }
    return result;
}

PlayCountCommitResult commit_play_counts(const DeviceInfo& device,
                                         const DeviceTimeContext& time, std::stop_token stop) {
    if (!device.has_database)
        throw std::invalid_argument("This device has no database to commit Play Counts into");
    refuse_unsigned(device);
    constexpr std::uintmax_t limit = 512ULL * 1024 * 1024;
    PlayCountCommitResult result;
    result.hashing_scheme = device.hashing_scheme;
    // The deltas come from this device's own file: a caller snapshot cannot be
    // folded twice, because a cleared file leaves nothing to read.
    const auto entries = read_play_counts(device.root, 16ULL * 1024 * 1024);
    if (!entries) return result;
    result.entries = entries->size();
    bool has_data = false;
    for (const auto& entry : *entries) has_data |= entry.has_data();
    if (!has_data) return result;
    DeviceLock lock(device.ipod_control);
    // The database exactly as it is on disk, decoded when it is an iTunesCDB.
    auto stored = read_bytes(device.database_path, limit);
    if (device.compressed) stored = decode_itunes_database(stored, limit, stop).bytes;
    const auto database = read_database(std::move(stored), stop);
    auto plan = plan_play_count_commit(database, *entries, time, stop);
    result.plays = plan.merge.plays;
    result.skips = plan.merge.skips;
    result.ratings = plan.merge.ratings;
    // No delta and no changed row mean no write at all: a device that has nothing
    // to report must not be touched.
    if (!plan.has_data || plan.replacements.empty()) return result;
    auto rewritten = rewrite_database_records(database.bytes(), plan.replacements, limit);
    if (!rewritten.content_changed) return result;
    auto bytes = std::move(rewritten.bytes);
    if (device.compressed) bytes = encode_itunescdb(bytes, 1, limit, stop);
    sign_for_device(device, bytes, stop);
    if (device.compressed) {
        auto decoded = decode_itunes_database(bytes, limit, stop);
        (void)read_database(std::move(decoded.bytes), stop);
    }
    check(stop);
    const auto database_path = device.database_path;
    const auto suffix = database_path.filename().string();
    const auto temporary = database_path.parent_path() / (suffix + ".deintunes-tmp");
    const auto backup = database_path.parent_path() / (suffix + ".deintunes-backup");
    std::error_code error;
    std::filesystem::remove(backup, error);
    error.clear();
    std::filesystem::copy_file(database_path, backup, std::filesystem::copy_options::overwrite_existing, error);
    if (error) throw std::runtime_error("Cannot back up the device database: " + error.message());
    try {
        std::filesystem::remove(temporary, error);
        error.clear();
        write_file(temporary, bytes);
        if (read_bytes(temporary, limit) != bytes)
            throw std::runtime_error("Temporary database differs from the prepared bytes");
        replace_file(temporary, database_path);
    } catch (...) {
        error.clear();
        std::filesystem::remove(temporary, error);
        error.clear();
        std::filesystem::copy_file(backup, database_path, std::filesystem::copy_options::overwrite_existing, error);
        throw;
    }
    result.backup = backup;
    result.changed_tracks = plan.replacements.size();
    result.committed = true;
    // Clear the device-generated sync state, exactly like a reference commit. The
    // database is already in place; a failure here is reported, never rolled back.
    for (const auto* name : {"Play Counts", "iTunesStats", "PlayCounts.plist", "OTGPlaylistInfo"}) {
        check(stop);
        error.clear();
        const auto removed = std::filesystem::remove(device.itunes_dir / name, error);
        if (error)
            throw std::runtime_error(std::string("The database was committed, but its device-generated sync "
                                                 "state could not be cleared (") + name + "): " + error.message());
        if (removed) result.cleared.emplace_back(name);
    }
    return result;
}
DatabaseEditCommitResult commit_database_edit(const DeviceInfo& device,
    std::span<const std::uint8_t> expected, std::span<const std::uint8_t> replacement, std::stop_token stop) {
    constexpr std::uintmax_t limit = 512ULL * 1024 * 1024;
    if (!device.has_database || expected.empty() || replacement.empty() || expected.size() > limit || replacement.size() > limit)
        throw std::invalid_argument("Database edit needs an existing source and bounded replacement");
    refuse_unsigned(device); check(stop);
    DeviceLock lock(device.ipod_control);
    auto disk = read_bytes(device.database_path, limit);
    auto decoded = decode_itunes_database(disk, limit, stop);
    if (!std::equal(decoded.bytes.begin(), decoded.bytes.end(), expected.begin(), expected.end()))
        throw std::runtime_error("The iPod database changed. Reload it and review the edit again.");
    const auto source = read_database(std::move(decoded.bytes), stop);
    const auto draft = read_database(Bytes(replacement.begin(), replacement.end()), stop);
    if (source.index.database_id != draft.index.database_id || source.index.version != draft.index.version)
        throw std::invalid_argument("Database edit changed the database identity or version");
    const auto inventory = [&](const DatabaseContent& db) {
        std::map<std::uint64_t, std::pair<std::optional<HeaderValue>, std::vector<std::vector<std::uint8_t>>>> tracks;
        for (const auto& row : db.tracks) {
            check(stop);
            const auto id = db.field(row.chunk, "track_id");
            if (!id || !std::holds_alternative<std::uint64_t>(*id)) throw std::invalid_argument("Track identity is unavailable");
            std::vector<std::vector<std::uint8_t>> paths;
            for (const auto& object : row.metadata) if (object.type == 2) {
                const auto bytes = db.bytes({object.chunk.offset, object.chunk.total_length});
                paths.emplace_back(bytes.begin(), bytes.end());
            }
            if (!tracks.emplace(std::get<std::uint64_t>(*id), std::make_pair(db.field(row.chunk, "db_track_id"), std::move(paths))).second)
                throw std::invalid_argument("Duplicate track identity");
        }
        return tracks;
    };
    // HeaderValue includes ByteRange without equality. Persistent IDs here must
    // be unsigned fields, compared explicitly with the immutable media paths.
    const auto before = inventory(source), after = inventory(draft);
    if (before.size() != after.size()) throw std::invalid_argument("A database-only edit cannot add or remove tracks");
    for (const auto& [id, value] : before) {
        const auto found = after.find(id);
        const auto persistent = [](const std::optional<HeaderValue>& v) -> std::optional<std::uint64_t> {
            if (!v) return {};
            if (const auto* n = std::get_if<std::uint64_t>(&*v)) return *n;
            throw std::invalid_argument("Invalid persistent track identity");
        };
        if (found == after.end() || persistent(value.first) != persistent(found->second.first) || value.second != found->second.second)
            throw std::invalid_argument("A database-only edit cannot replace tracks or media paths");
    }
    Bytes bytes(replacement.begin(), replacement.end());
    if (device.compressed) bytes = encode_itunescdb(bytes, 1, limit, stop);
    sign_for_device(device, bytes, stop);
    const auto temporary = device.database_path.parent_path() / (device.database_path.filename().string() + ".deintunes-tmp");
    const auto backup = device.database_path.parent_path() / (device.database_path.filename().string() + ".deintunes-backup");
    check(stop);
    // A symlink/reparse backup must never redirect a write outside this device.
    std::error_code error;
    std::filesystem::remove(backup, error); error.clear();
    if (!std::filesystem::copy_file(device.database_path, backup, std::filesystem::copy_options::none, error) || error)
        throw std::runtime_error("Cannot back up the device database: " + error.message());
    try {
        std::filesystem::remove(temporary, error); error.clear();
        write_file(temporary, bytes);
        if (read_bytes(temporary, limit) != bytes) throw std::runtime_error("Temporary database differs from the reviewed edit");
        check(stop); replace_file(temporary, device.database_path);
    } catch (...) {
        error.clear(); std::filesystem::remove(temporary, error);
        // Restore only after a failed replacement, or a cancelled preflight;
        // the validated source backup is the same database in either case.
        error.clear(); std::filesystem::copy_file(backup, device.database_path, std::filesystem::copy_options::overwrite_existing, error);
        throw;
    }
    return {backup, device.database_path};
}

RemovalCommitResult commit_removal(const DeviceInfo& device, const RemovalCommitRequest& request,
                                    std::stop_token stop) {
    if (!device.has_database) throw std::invalid_argument("This device has no database to update");
    refuse_unsigned(device);
    if (request.device_locations.empty()) throw std::invalid_argument("Removal needs at least one device file");
    if (request.database.empty()) throw std::invalid_argument("Removal needs a database draft");
    DeviceLock lock(device.ipod_control);
    // Every location is validated before anything is touched.
    std::vector<std::filesystem::path> targets;
    targets.reserve(request.device_locations.size());
    std::set<std::filesystem::path> seen;
    for (const auto& location : request.device_locations) {
        const auto relative = device_relative(location);
        if (!seen.insert(relative).second) throw std::invalid_argument("Duplicate removal target: " + location);
        targets.push_back(device.root / relative);
    }
    {
        // The draft must be a readable database; a corrupted draft never reaches disk.
        auto draft = request.database;
        (void)read_database(std::move(draft), stop);
    }
    constexpr std::uintmax_t limit = 512ULL * 1024 * 1024;
    Bytes database = request.database;
    if (device.compressed) database = encode_itunescdb(database, 1, limit, stop);
    sign_for_device(device, database, stop);
    if (device.compressed) {
        auto decoded = decode_itunes_database(database, limit, stop);
        (void)read_database(std::move(decoded.bytes), stop);
    }
    check(stop);
    const auto database_path = device.database_path;
    const auto suffix = database_path.filename().string();
    const auto temporary = database_path.parent_path() / (suffix + ".deintunes-tmp");
    const auto backup = database_path.parent_path() / (suffix + ".deintunes-backup");
    std::error_code error;
    std::filesystem::remove(backup, error);
    error.clear();
    std::filesystem::copy_file(database_path, backup, std::filesystem::copy_options::overwrite_existing, error);
    if (error) throw std::runtime_error("Cannot back up the device database: " + error.message());
    try {
        std::filesystem::remove(temporary, error);
        error.clear();
        write_file(temporary, database);
        if (read_bytes(temporary, limit) != database)
            throw std::runtime_error("Temporary database differs from the prepared bytes");
        replace_file(temporary, database_path);
    } catch (...) {
        error.clear();
        std::filesystem::remove(temporary, error);
        error.clear();
        std::filesystem::copy_file(backup, database_path, std::filesystem::copy_options::overwrite_existing, error);
        throw;
    }
    RemovalCommitResult result;
    result.backup = backup;
    result.database = database_path;
    result.hashing_scheme = device.hashing_scheme;
    // The database no longer references these files: only now are they removed.
    for (std::size_t at = 0; at < targets.size(); ++at) {
        check(stop);
        error.clear();
        const auto removed = std::filesystem::remove(targets[at], error);
        if (error)
            throw std::runtime_error("The database was updated, but this file could not be removed (" +
                request.device_locations[at] + "): " + error.message());
        if (removed) ++result.files_removed;
        // A folder that just became empty goes too, but never above iPod_Control.
        auto folder = targets[at].parent_path();
        error.clear();
        if (folder.string().size() > device.ipod_control.string().size() &&
            std::filesystem::is_empty(folder, error) && !error) {
            error.clear();
            std::filesystem::remove(folder, error);
        }
    }
    return result;
}
} // namespace deintunes::ipod
