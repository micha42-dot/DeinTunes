// SPDX-License-Identifier: MIT
// Device discovery of the desktop shell: the reference lists the iPods its
// device service finds (podsyncHeader.py:96 window.selectDevice). The port has no
// service, so it looks for the marker every iPod carries:
// <root>/iPod_Control/iTunes/iTunesDB.
#pragma once
#include <filesystem>
#include <vector>

namespace deintunes::desktop::qt {

struct DiscoveredDevice {
    // Mount point the scan looked at, e.g. "E:\" or "/media/user/IPOD".
    std::filesystem::path root;
    // "<root>/iPod_Control/iTunes/iTunesDB".
    std::filesystem::path database;
};

// Checks the given mount points; the order of `roots` is kept. A root without a
// readable database is not reported, and nothing is opened or written.
std::vector<DiscoveredDevice> scan_ipod_roots(const std::vector<std::filesystem::path>& roots);

// The mount points of this machine: ready drives on Windows, the usual mount
// directories elsewhere. Missing directories are skipped.
std::vector<std::filesystem::path> candidate_device_roots();

// Convenience: candidate_device_roots() through scan_ipod_roots().
std::vector<DiscoveredDevice> scan_for_ipods();

} // namespace deintunes::desktop::qt
