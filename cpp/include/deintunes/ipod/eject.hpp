// SPDX-License-Identifier: MIT
#pragma once
#include <filesystem>
#include <string>

namespace deintunes::ipod {
// Safe eject of the volume behind `root`, in the order the retained reference
// uses: refuse anything that is not the root of its own volume, flush pending
// writes, ask Windows to detach the drive, and only report success once the
// drive letter is gone. A virtual iPod (a folder carrying iPodInfo.json) is an
// ordinary host directory: it is closed without handing it to any OS eject.
struct EjectResult {
    bool ejected = false; // true: the drive is gone (or never needed an eject)
    bool refused = false; // true: nothing was attempted; `message` says why
    std::string message;
};
// `root` is the volume root that contains iPod_Control (e.g. "D:/").
// Never throws; a failure returns ejected=false with an explanation.
EjectResult eject_device(const std::filesystem::path& root);
} // namespace deintunes::ipod
