// SPDX-License-Identifier: MIT
// EstimatedDeviceTotals of iTunesPrefs.plist plus the XML property-list writer
// the protective path uses. Reference: retained iOpenPod sync/itunes_prefs.py
// (DeviceTotals, _parse_plist, _build_device_totals, protect_from_itunes).
// The writer reproduces plistlib's XML layout byte for byte: sorted keys, tab
// indentation, "<array/>" for empty arrays and base64 lines of 51 source bytes.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace deintunes::ipod {

// Parsed "EstimatedDeviceTotals" (itunes_prefs.py:65-102). Defaults match the
// reference dataclass, including supports_audio = true.
struct DeviceTotals {
    std::int64_t total_disk_bytes = 0;
    std::int64_t free_disk_bytes = 0;
    std::int64_t other_disk_bytes = 0;

    std::int64_t total_music_tracks = 0;
    std::int64_t total_music_bytes = 0;
    std::int64_t total_music_seconds = 0;

    std::int64_t total_audio_tracks = 0;
    std::int64_t total_audio_bytes = 0;
    std::int64_t total_audio_seconds = 0;

    std::int64_t total_video_tracks = 0;
    std::int64_t total_video_bytes = 0;

    std::int64_t total_podcast_tracks = 0;
    std::int64_t total_podcast_bytes = 0;

    std::int64_t total_photos = 0;
    std::int64_t total_photo_bytes = 0;

    bool supports_audio = true;
    bool supports_video = false;
    bool supports_photos = false;
    bool supports_games = false;

    [[nodiscard]] std::int64_t used_bytes() const noexcept { return total_disk_bytes - free_disk_bytes; }
    // (total_music_bytes / total_disk_bytes) * 100, 0 for an unknown volume.
    [[nodiscard]] double music_pct() const noexcept;
};

// Arguments of _build_device_totals (itunes_prefs.py:257-361). The volume
// numbers are explicit so callers state what the disk reports; shutil's
// disk_usage(total, free) is std::filesystem::space(capacity, available).
struct DeviceTotalsInput {
    std::int64_t track_count = 0;
    std::int64_t total_music_bytes = 0;
    std::int64_t total_music_seconds = 0;

    std::int64_t video_tracks = 0;
    std::int64_t video_bytes = 0;
    std::int64_t video_seconds = 0;

    std::int64_t podcast_tracks = 0;
    std::int64_t podcast_bytes = 0;
    std::int64_t podcast_seconds = 0;

    std::int64_t audiobook_tracks = 0;
    std::int64_t audiobook_bytes = 0;
    std::int64_t audiobook_seconds = 0;

    std::int64_t tv_show_tracks = 0;
    std::int64_t tv_show_bytes = 0;
    std::int64_t tv_show_seconds = 0;

    std::int64_t music_video_tracks = 0;
    std::int64_t music_video_bytes = 0;
    std::int64_t music_video_seconds = 0;

    std::int64_t total_photos = 0;
    std::int64_t total_photo_bytes = 0;

    bool supports_photos = true;
    bool supports_videos = true;

    std::int64_t total_disk_bytes = 0;
    std::int64_t free_disk_bytes = 0;
};

// Parses "EstimatedDeviceTotals" from an XML property list. `std::nullopt` when
// the key is missing or not a dictionary, like _parse_plist (itunes_prefs.py:221).
std::optional<DeviceTotals> parse_device_totals(std::string_view plist_xml);
// Reads iPod_Control/iTunes/iTunesPrefs.plist; a missing file is not an error.
std::optional<DeviceTotals> read_device_totals(const std::filesystem::path& device_root,
                                               std::uintmax_t max_bytes = 1u << 20);

// Returns the exact bytes protect_from_itunes() writes to iTunesPrefs.plist:
// the protected frpd buffer as `iPodPrefs`, a rebuilt `EstimatedDeviceTotals`,
// the sixteen standard empty arrays and every other existing key unchanged,
// all serialized like plistlib's FMT_XML. An `existing_xml` that is not an XML
// property list raises std::invalid_argument instead of dropping its keys.
std::string build_itunes_prefs_plist(std::string_view existing_xml,
                                     std::span<const std::uint8_t> protected_prefs,
                                     const DeviceTotalsInput& totals);

} // namespace deintunes::ipod
