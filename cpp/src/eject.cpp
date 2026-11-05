// SPDX-License-Identifier: MIT
#include "deintunes/ipod/eject.hpp"
#include <chrono>
#include <thread>
#if defined(_WIN32)
#include <windows.h>
#include <shellapi.h>
#include <winioctl.h>
#endif

namespace deintunes::ipod {
namespace {
#if defined(_WIN32)
std::string narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const auto length = static_cast<int>(text.size());
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string bytes(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, bytes.data(), size, nullptr, nullptr);
    return bytes;
}
std::string last_error_text() {
    const auto code = GetLastError();
    if (!code) return "no error code";
    LPWSTR buffer = nullptr;
    const auto length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                                           FORMAT_MESSAGE_IGNORE_INSERTS,
                                       nullptr, code, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::string text;
    if (length && buffer) {
        std::wstring raw(buffer, length);
        while (!raw.empty() && (raw.back() == L'\r' || raw.back() == L'\n' || raw.back() == L' ')) raw.pop_back();
        text = narrow(raw);
    }
    if (buffer) LocalFree(buffer);
    if (text.empty()) return "error " + std::to_string(code);
    return text + " (" + std::to_string(code) + ")";
}
bool drive_present(wchar_t letter) {
    const wchar_t root[] = {letter, L':', L'\\', L'\0'};
    return GetDriveTypeW(root) != DRIVE_NO_ROOT_DIR;
}
#endif
} // namespace

EjectResult eject_device(const std::filesystem::path& root) {
    if (root.empty()) return {false, true, "No device path supplied."};
    std::error_code error;
    if (!std::filesystem::is_directory(root, error) || error)
        return {false, true, "The device path is missing or not a directory."};
    auto path = std::filesystem::weakly_canonical(root, error);
    if (error) {
        error.clear();
        path = root;
    }
    // A virtual iPod is an ordinary folder on a host volume; handing it to an
    // eject API could unmount the disk that carries the operating system.
    if (std::filesystem::is_regular_file(path / "iPodInfo.json", error) && !error)
        return {true, false, "Virtual iPod closed; no operating-system eject was needed."};
    if (!std::filesystem::is_directory(path / "iPod_Control", error) || error)
        return {false, true, "The selected path does not contain iPod_Control; nothing was ejected."};

#if defined(_WIN32)
    // Only a volume root may be ejected. A folder inside the host volume would
    // name the disk the system runs from, which must never be detached.
    const auto normalized = path.lexically_normal();
    if (normalized.root_path() != normalized || normalized.root_name().empty())
        return {false, true, "The selected path is not the root of its own volume; nothing was ejected."};
    const auto name = normalized.root_name().wstring();
    if (name.size() != 2 || name[1] != L':')
        return {false, true, "The selected path does not name a drive; nothing was ejected."};
    auto letter = name[0];
    if (letter >= L'a' && letter <= L'z') letter = static_cast<wchar_t>(letter - L'a' + L'A');
    if (letter < L'A' || letter > L'Z')
        return {false, true, "The selected path does not name a drive letter; nothing was ejected."};
    std::string drive_text(1, static_cast<char>(letter));
    drive_text += ':';
    if (!drive_present(letter)) return {true, false, drive_text + " is already ejected."};

    // Flush, lock and dismount are best effort: without a writable volume handle
    // the shell verb below still detaches the device, and the success criterion
    // stays the same - the drive letter must be gone.
    bool prepared = false;
    std::string prepare_note;
    const std::wstring volume = std::wstring{L"\\\\.\\"} + letter + L":";
    HANDLE handle = CreateFileW(volume.c_str(), GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE)
        handle = CreateFileW(volume.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                             OPEN_EXISTING, 0, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        prepare_note = "Could not open the volume (" + last_error_text() + ").";
    } else {
        DWORD returned = 0;
        if (!FlushFileBuffers(handle)) {
            prepare_note = "Pending writes were not flushed (" + last_error_text() + ").";
        } else {
            // Another process holding a handle vetoes the eject later; locking
            // the volume with a short retry is what Explorer also does.
            bool locked = false;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (std::chrono::steady_clock::now() < deadline) {
                if (DeviceIoControl(handle, FSCTL_LOCK_VOLUME, nullptr, 0, nullptr, 0, &returned, nullptr)) {
                    locked = true;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
            }
            if (locked) {
                if (DeviceIoControl(handle, FSCTL_DISMOUNT_VOLUME, nullptr, 0, nullptr, 0, &returned, nullptr))
                    prepared = true;
                else
                    prepare_note = "Windows refused to dismount the volume (" + last_error_text() + ").";
                if (!prepared)
                    DeviceIoControl(handle, FSCTL_UNLOCK_VOLUME, nullptr, 0, nullptr, 0, &returned, nullptr);
            } else {
                prepare_note = "The volume is still in use (" + last_error_text() + ").";
            }
        }
        // Powering the media down only makes sense on a dismounted volume; the
        // shell verb below detaches the device in every case.
        if (prepared) DeviceIoControl(handle, IOCTL_STORAGE_EJECT_MEDIA, nullptr, 0, nullptr, 0, &returned, nullptr);
        CloseHandle(handle);
    }

    const std::wstring drive_root = std::wstring{letter, L':', L'\\'};
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC | SEE_MASK_INVOKEIDLIST;
    info.lpVerb = L"Eject";
    info.lpFile = drive_root.c_str();
    info.nShow = SW_SHOWNORMAL;
    const bool asked = ShellExecuteExW(&info) != 0;
    const auto shell_error = asked ? std::string{} : last_error_text();
    // Success is the drive letter disappearing, never the API return value.
    for (int attempt = 0; attempt < 100; ++attempt) {
        if (!drive_present(letter)) return {true, false, "Ejected " + drive_text + "."};
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    std::string message = "Windows did not eject " + drive_text + "; the drive is still mounted.";
    if (!asked)
        message = "Windows did not eject " + drive_text + " (" + shell_error + "); the drive is still mounted.";
    if (!prepared && !prepare_note.empty()) message += " " + prepare_note;
    return {false, false, message};
#else
    return {false, true, "Safe eject is implemented for Windows only in this port."};
#endif
}
} // namespace deintunes::ipod
