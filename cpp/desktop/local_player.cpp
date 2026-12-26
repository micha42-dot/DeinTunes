// SPDX-License-Identifier: MIT
#include "local_player.hpp"
#include <algorithm>
#if defined(_WIN32)
#include <windows.h>
#include <mmsystem.h>
#include <digitalv.h>
#endif

namespace deintunes::desktop::qt {
#if defined(_WIN32)
namespace {

DWORD status_item(unsigned long device, DWORD item, DWORD& value) {
    MCI_STATUS_PARMS status{};
    status.dwItem = item;
    const auto result =
        mciSendCommandW(device, MCI_STATUS, MCI_STATUS_ITEM, reinterpret_cast<DWORD_PTR>(&status));
    if (result == 0) value = static_cast<DWORD>(status.dwReturn);
    return result;
}

} // namespace

LocalPlayer::LocalPlayer() = default;
LocalPlayer::~LocalPlayer() { stop(); }

bool LocalPlayer::supported() { return true; }

bool LocalPlayer::start(const std::filesystem::path& file, std::int64_t from_ms) {
    stop();
    // MCI truncates very long command strings, so the path goes through the
    // parameter block instead of an "open <file>" command line.
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return false;
    const auto text = file.wstring();
    MCI_OPEN_PARMSW open{};
    open.lpstrElementName = text.c_str();
    // MPEGVideo supports per-player SETAUDIO, including PCM WAV playback.
    // Autodetected waveaudio can play WAV but cannot control its own volume.
    open.lpstrDeviceType = L"MPEGVideo";
    auto result = mciSendCommandW(0, MCI_OPEN, MCI_OPEN_ELEMENT | MCI_OPEN_TYPE,
                                  reinterpret_cast<DWORD_PTR>(&open));
    if (result != 0) {
        // Keep registered-format playback as a fallback. A driver that cannot
        // change volume leaves that capability disabled rather than faking it.
        MCI_OPEN_PARMSW retry{};
        retry.lpstrElementName = text.c_str();
        result = mciSendCommandW(0, MCI_OPEN, MCI_OPEN_ELEMENT,
                                 reinterpret_cast<DWORD_PTR>(&retry));
        if (result != 0) return false;
        device_ = retry.wDeviceID;
    } else {
        device_ = open.wDeviceID;
    }
    MCI_SET_PARMS set{};
    set.dwTimeFormat = MCI_FORMAT_MILLISECONDS;
    if (mciSendCommandW(device_, MCI_SET, MCI_SET_TIME_FORMAT, reinterpret_cast<DWORD_PTR>(&set)) != 0) {
        stop();
        return false;
    }
    volume_supported_ = set_volume(volume_);
    if (!volume_supported_ && volume_ == 0) {
        // A saved mute must never turn into audible playback on a fallback
        // device that cannot honor it.
        stop();
        return false;
    }
    // The file at a saved path may have been replaced by a shorter one.
    // MCI can reject an out-of-range start or stop immediately at EOF.
    if (from_ms > 0) {
        const auto length = duration_ms();
        if ((length > 0 && from_ms >= length) || from_ms > MAXDWORD) from_ms = 0;
    }
    MCI_PLAY_PARMS play{};
    play.dwFrom = static_cast<DWORD>(from_ms > 0 ? from_ms : 0);
    if (mciSendCommandW(device_, MCI_PLAY, from_ms > 0 ? MCI_FROM : 0, reinterpret_cast<DWORD_PTR>(&play)) != 0) {
        stop();
        return false;
    }
    paused_ = false;
    return true;
}

void LocalPlayer::pause(bool paused) {
    if (!device_ || paused_ == paused) return;
    MCI_GENERIC_PARMS generic{};
    if (mciSendCommandW(device_, paused ? MCI_PAUSE : MCI_RESUME, 0, reinterpret_cast<DWORD_PTR>(&generic)) == 0)
        paused_ = paused;
}

void LocalPlayer::stop() {
    if (!device_) return;
    MCI_GENERIC_PARMS generic{};
    mciSendCommandW(device_, MCI_STOP, 0, reinterpret_cast<DWORD_PTR>(&generic));
    mciSendCommandW(device_, MCI_CLOSE, 0, reinterpret_cast<DWORD_PTR>(&generic));
    device_ = 0;
    paused_ = false;
    volume_supported_ = false;
}

bool LocalPlayer::set_volume(int per_mille) {
    const int next = std::clamp(per_mille, 0, 1000);
    if (device_) {
        MCI_DGV_SETAUDIO_PARMSW audio{};
        audio.dwItem = MCI_DGV_SETAUDIO_VOLUME;
        audio.dwValue = static_cast<DWORD>(next);
        const auto result = mciSendCommandW(device_, MCI_SETAUDIO,
            MCI_DGV_SETAUDIO_ITEM | MCI_DGV_SETAUDIO_VALUE,
            reinterpret_cast<DWORD_PTR>(&audio));
        volume_supported_ = result == 0;
        if (result != 0) return false;
    }
    volume_ = next;
    return true;
}

std::optional<int> LocalPlayer::device_volume() const {
    if (!device_ || !volume_supported_) return std::nullopt;
    MCI_DGV_STATUS_PARMSW status{};
    status.dwItem = MCI_DGV_STATUS_VOLUME;
    if (mciSendCommandW(device_, MCI_STATUS, MCI_STATUS_ITEM,
                        reinterpret_cast<DWORD_PTR>(&status)) != 0) return std::nullopt;
    return static_cast<int>(status.dwReturn);
}

bool LocalPlayer::playing() const {
    if (!device_) return false;
    DWORD mode = 0;
    if (status_item(device_, MCI_STATUS_MODE, mode) != 0) return false;
    return mode == MCI_MODE_PLAY;
}

std::int64_t LocalPlayer::position_ms() const {
    if (!device_) return 0;
    DWORD value = 0;
    return status_item(device_, MCI_STATUS_POSITION, value) == 0 ? value : 0;
}

std::int64_t LocalPlayer::duration_ms() const {
    if (!device_) return 0;
    DWORD value = 0;
    return status_item(device_, MCI_STATUS_LENGTH, value) == 0 ? value : 0;
}

#else

LocalPlayer::LocalPlayer() = default;
LocalPlayer::~LocalPlayer() = default;

bool LocalPlayer::supported() { return false; }
bool LocalPlayer::start(const std::filesystem::path&, std::int64_t) { return false; }
void LocalPlayer::pause(bool) {}
void LocalPlayer::stop() {}
bool LocalPlayer::playing() const { return false; }
std::int64_t LocalPlayer::position_ms() const { return 0; }
std::int64_t LocalPlayer::duration_ms() const { return 0; }
bool LocalPlayer::set_volume(int per_mille) { volume_ = std::clamp(per_mille, 0, 1000); return false; }
std::optional<int> LocalPlayer::device_volume() const { return std::nullopt; }

#endif
} // namespace deintunes::desktop::qt
