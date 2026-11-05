// SPDX-License-Identifier: MIT
// iTunesPrefs ("frpd") reader and protective writer. Reference: retained
// iOpenPod sync/itunes_prefs.py.
#include "deintunes/ipod/device_prefs.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <stdexcept>

namespace deintunes::ipod {
namespace {
constexpr std::uint8_t kMagic[4] = {'f', 'r', 'p', 'd'};
constexpr std::size_t kOffSetupDone = 8;
constexpr std::size_t kOffAutoOpen = 9;
constexpr std::size_t kOffSyncMode = 10;
constexpr std::size_t kOffSyncType = 11;
constexpr std::size_t kOffLibraryId = 12;
constexpr std::size_t kLibraryIdSize = 8;
constexpr std::size_t kOffEnableDisk = 31;
constexpr std::size_t kOffCheckedOnly = 34;
constexpr std::size_t kHistoryStart = 384;
constexpr std::size_t kHistoryBlock = 128;
constexpr std::size_t kPaddedString = 64;
constexpr std::size_t kMinBuffer = 1232; // the reference's observed default size
constexpr std::size_t kMinHeader = 32;
constexpr std::uintmax_t kMaxPlistBytes = 1u << 20; // iTunesPrefs.plist stays small

bool has_magic(std::span<const std::uint8_t> bytes) {
    return bytes.size() >= kMinHeader && std::equal(std::begin(kMagic), std::end(kMagic), bytes.begin());
}
bool is_zero_id(const std::array<std::uint8_t, kLibraryIdSize>& id) {
    return std::all_of(id.begin(), id.end(), [](std::uint8_t value) { return value == 0; });
}
std::string padded_string(std::span<const std::uint8_t> bytes, std::size_t offset) {
    std::string out;
    for (std::size_t i = 0; i < kPaddedString && offset + i < bytes.size(); ++i) {
        if (bytes[offset + i] == 0) break;
        out.push_back(static_cast<char>(bytes[offset + i]));
    }
    return out;
}
// UTF-8 bytes, cut to 63 like the reference and zero-padded to 64.
void write_padded_string(std::vector<std::uint8_t>& bytes, std::size_t offset, const std::string& value) {
    for (std::size_t i = 0; i < kPaddedString; ++i) bytes[offset + i] = 0;
    const auto length = std::min(value.size(), kPaddedString - 1);
    for (std::size_t i = 0; i < length; ++i)
        bytes[offset + i] = static_cast<std::uint8_t>(value[i]);
}
std::vector<std::uint8_t> read_file(const std::filesystem::path& file, std::uintmax_t max_bytes) {
    std::vector<std::uint8_t> bytes;
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return bytes;
    const auto size = std::filesystem::file_size(file, error);
    if (error || size > max_bytes) return bytes;
    bytes.resize(static_cast<std::size_t>(size));
    std::ifstream input(file, std::ios::binary);
    if (!input) return {};
    input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (input.gcount() != static_cast<std::streamsize>(bytes.size())) return {};
    return bytes;
}
// Temp sibling + rename, with one non-replacing-filesystem fallback.
void write_atomic(const std::filesystem::path& target, std::span<const std::uint8_t> bytes) {
    const auto temporary = target.parent_path() / (target.filename().string() + ".deintunes-tmp");
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Cannot create the iTunesPrefs temp file");
        output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        output.flush();
        if (!output) throw std::runtime_error("Cannot write the iTunesPrefs temp file");
    }
    std::error_code error;
    std::filesystem::rename(temporary, target, error);
    if (!error) return;
    std::filesystem::remove(target, error);
    error.clear();
    std::filesystem::rename(temporary, target, error);
    if (!error) return;
    std::filesystem::remove(temporary, error);
    throw std::runtime_error("Cannot replace the iTunesPrefs file");
}
} // namespace

ITunesPrefs parse_itunes_prefs(std::span<const std::uint8_t> bytes) {
    ITunesPrefs prefs;
    if (!has_magic(bytes)) return prefs;
    prefs.valid = true;
    prefs.setup_done = bytes[kOffSetupDone] == 0x01;
    prefs.auto_open = bytes[kOffAutoOpen] == 0x01;
    prefs.sync_mode_auto = bytes[kOffSyncMode] == 0x01;
    prefs.sync_entire_library = bytes[kOffSyncType] == 0x01;
    for (std::size_t i = 0; i < kLibraryIdSize; ++i)
        prefs.library_link_id[i] = bytes[kOffLibraryId + i];
    if (bytes.size() > kOffEnableDisk) prefs.enable_disk_use = bytes[kOffEnableDisk] == 0x01;
    if (bytes.size() > kOffCheckedOnly) prefs.checked_only = bytes[kOffCheckedOnly] == 0x01;
    for (std::size_t offset = kHistoryStart; offset + kHistoryBlock <= bytes.size();
         offset += kHistoryBlock) {
        auto username = padded_string(bytes, offset);
        auto hostname = padded_string(bytes, offset + kPaddedString);
        if (!username.empty() || !hostname.empty())
            prefs.sync_history.push_back({std::move(username), std::move(hostname)});
    }
    return prefs;
}

ITunesPrefs read_itunes_prefs(const std::filesystem::path& device_root, std::uintmax_t max_bytes) {
    const auto bytes = read_file(device_root / "iPod_Control" / "iTunes" / "iTunesPrefs", max_bytes);
    return parse_itunes_prefs(bytes);
}

std::array<std::uint8_t, 8> read_library_link_id(const std::filesystem::path& device_root) {
    std::array<std::uint8_t, 8> id{};
    const auto bytes = read_file(device_root / "iPod_Control" / "iTunes" / "iTunesDB", 0x50);
    if (bytes.size() < 0x50 || std::memcmp(bytes.data(), "mhbd", 4) != 0) return id;
    for (std::size_t i = 0; i < 8; ++i) id[i] = bytes[0x48 + i];
    return id;
}
std::vector<std::uint8_t> protect_itunes_prefs_bytes(std::span<const std::uint8_t> existing,
                                                     const ProtectOptions& options) {
    std::vector<std::uint8_t> buffer;
    if (has_magic(existing)) {
        buffer.assign(existing.begin(), existing.end());
    } else {
        buffer.assign(kMinBuffer, 0);
        std::copy(std::begin(kMagic), std::end(kMagic), buffer.begin());
    }
    // Manual sync and no auto-open keep iTunes from rewriting the database;
    // setup-done suppresses the setup wizard and disk use stays enabled.
    buffer[kOffSyncMode] = 0x00;
    buffer[kOffAutoOpen] = 0x00;
    buffer[kOffSetupDone] = 0x01;
    buffer[kOffEnableDisk] = 0x01;
    auto id = options.library_id;
    if (is_zero_id(id))
        for (std::size_t i = 0; i < kLibraryIdSize; ++i) id[i] = buffer[kOffLibraryId + i];
    if (!is_zero_id(id))
        for (std::size_t i = 0; i < kLibraryIdSize; ++i) buffer[kOffLibraryId + i] = id[i];
    if (buffer.size() < kHistoryStart + kHistoryBlock)
        buffer.resize(kHistoryStart + kHistoryBlock, 0);
    write_padded_string(buffer, kHistoryStart, options.username);
    write_padded_string(buffer, kHistoryStart + kPaddedString, options.hostname);
    return buffer;
}

ITunesPrefs protect_from_itunes(const std::filesystem::path& device_root, ProtectOptions options) {
    const auto directory = device_root / "iPod_Control" / "iTunes";
    const auto file = directory / "iTunesPrefs";
    std::error_code error;
    if (std::filesystem::is_symlink(directory, error))
        throw std::runtime_error("iPod_Control/iTunes must not be a link");
    error.clear();
    if (std::filesystem::is_symlink(file, error))
        throw std::runtime_error("iTunesPrefs must not be a link");
    error.clear();
    const auto existing = read_file(file, 8192);
    if (is_zero_id(options.library_id)) {
        const auto prefs = parse_itunes_prefs(existing);
        options.library_id = prefs.valid && !is_zero_id(prefs.library_link_id)
                                 ? prefs.library_link_id
                                 : read_library_link_id(device_root);
    }
    const auto bytes = protect_itunes_prefs_bytes(existing, options);
    std::filesystem::create_directories(directory, error);
    if (error) throw std::runtime_error("Cannot create iPod_Control/iTunes");
    write_atomic(file, bytes);
    // ── iTunesPrefs.plist (itunes_prefs.py:605-660) ────────────────────────
    // The plist embeds the just-written binary, carries the refreshed totals and
    // keeps every other key an earlier iTunes left behind.
    const auto plist_file = directory / "iTunesPrefs.plist";
    error.clear();
    if (std::filesystem::is_symlink(plist_file, error))
        throw std::runtime_error("iTunesPrefs.plist must not be a link");
    error.clear();
    const auto existing_plist = read_file(plist_file, kMaxPlistBytes);
    auto totals = options.totals;
    std::error_code space_error;
    const auto space = std::filesystem::space(device_root, space_error);
    if (!space_error) {
        // shutil.disk_usage(path): total = capacity, free = bytes available to
        // this process.
        totals.total_disk_bytes = static_cast<std::int64_t>(space.capacity);
        totals.free_disk_bytes = static_cast<std::int64_t>(space.available);
    }
    std::string plist;
    try {
        plist = build_itunes_prefs_plist(
            std::string_view(reinterpret_cast<const char*>(existing_plist.data()), existing_plist.size()),
            bytes, totals);
    } catch (const std::invalid_argument&) {
        // A binary property list would lose its keys here, so it is refused
        // instead of being replaced (the reference would re-serialize it).
        throw std::runtime_error("iTunesPrefs.plist is not an XML property list");
    }
    write_atomic(plist_file, std::span<const std::uint8_t>(
                                 reinterpret_cast<const std::uint8_t*>(plist.data()), plist.size()));
    return parse_itunes_prefs(bytes);
}

} // namespace deintunes::ipod
