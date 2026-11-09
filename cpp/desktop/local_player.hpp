// SPDX-License-Identifier: MIT
// Local playback of PC files. The pinned Qt SDK carries no Multimedia module,
// so this uses the Windows MCI device (winmm) and reports every failure instead
// of leaving a half-open device behind. The listening state itself lives in
// PlaybackStore/PlaybackJournal; this class only drives the device.
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>

namespace deintunes::desktop::qt {

class LocalPlayer {
public:
    LocalPlayer();
    ~LocalPlayer();
    LocalPlayer(const LocalPlayer&) = delete;
    LocalPlayer& operator=(const LocalPlayer&) = delete;

    // True when this platform can play local files at all.
    static bool supported();

    // Opens `file` (MCI autodetects the format) and starts or resumes at
    // `from_ms`. Returns false for missing files and unsupported formats,
    // leaving no device open.
    bool start(const std::filesystem::path& file, std::int64_t from_ms = 0);
    void pause(bool paused);
    // Stops and closes the device.
    void stop();

    bool active() const noexcept { return device_ != 0; }
    bool playing() const;
    std::int64_t position_ms() const;
    std::int64_t duration_ms() const;
    // Per-device output level, 0 (mute) ... 1000 (nominal). Remembered across
    // stop/start and seeking; never changes the Windows endpoint volume.
    bool set_volume(int per_mille);
    int volume() const noexcept { return volume_; }
    bool volume_supported() const noexcept { return device_ != 0 && volume_supported_; }
    // Actual driver state, useful for diagnostics and native acceptance tests.
    std::optional<int> device_volume() const;

private:
    unsigned long device_ = 0;
    bool paused_ = false;
    int volume_ = 700;
    bool volume_supported_ = false;
};

} // namespace deintunes::desktop::qt
