// SPDX-License-Identifier: MIT
#include "local_player.hpp"
#if defined(_WIN32)
#include <windows.h>
#include <mmsystem.h>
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
    auto result = mciSendCommandW(0, MCI_OPEN, MCI_OPEN_ELEMENT, reinterpret_cast<DWORD_PTR>(&open));
    if (result != 0) {
        // The extension may not be registered with a device; the MPEG device
        // covers MP3 and AAC files.
        MCI_OPEN_PARMSW retry{};
        retry.lpstrElementName = text.c_str();
        retry.lpstrDeviceType = const_cast<wchar_t*>(L"MPEGVideo");
        result = mciSendCommandW(0, MCI_OPEN, MCI_OPEN_ELEMENT | MCI_OPEN_TYPE,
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

#endif
} // namespace deintunes::desktop::qt
