// SPDX-License-Identifier: MIT
#include "device_scan.hpp"
#include <QDir>
#include <QStringList>
#include <system_error>

namespace deintunes::desktop::qt {
namespace {

std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}

} // namespace

std::vector<DiscoveredDevice> scan_ipod_roots(const std::vector<std::filesystem::path>& roots) {
    // The marker is the same one the reference's device service checks: a readable
    // iTunesDB below iPod_Control/iTunes. A root without it is not a device.
    std::vector<DiscoveredDevice> devices;
    for (const auto& root : roots) {
        const auto database = root / "iPod_Control" / "iTunes" / "iTunesDB";
        std::error_code error;
        if (!std::filesystem::is_regular_file(database, error)) continue;
        devices.push_back({root, database});
    }
    return devices;
}

std::vector<std::filesystem::path> candidate_device_roots() {
    std::vector<std::filesystem::path> roots;
#ifdef _WIN32
    // Every drive the shell reports; a missing iPod_Control removes it again.
    for (const auto& drive : QDir::drives()) roots.push_back(fs_path(drive.absolutePath()));
#else
    // Where removable media appear on Linux and macOS, one and two levels deep.
    const QStringList bases{QStringLiteral("/media"), QStringLiteral("/run/media"),
                            QStringLiteral("/Volumes"), QStringLiteral("/mnt")};
    for (const auto& base : bases) {
        QDir directory(base);
        if (!directory.exists()) continue;
        const auto entries = directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const auto& entry : entries) {
            const QDir nested(directory.filePath(entry));
            roots.push_back(fs_path(nested.absolutePath()));
            for (const auto& inner : nested.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                roots.push_back(fs_path(nested.filePath(inner)));
        }
    }
#endif
    return roots;
}

std::vector<DiscoveredDevice> scan_for_ipods() { return scan_ipod_roots(candidate_device_roots()); }

} // namespace deintunes::desktop::qt
