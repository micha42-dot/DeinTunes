// SPDX-License-Identifier: MIT
// The template's portable data directory (settings + library).
#pragma once
#include <QString>

namespace deintunes::desktop::qt {

// <install root>/runtime/native-state below `executable_directory` or one of its
// ancestors, when that directory carries `settings` or `data` (start_windows.ps1:11).
// Empty when no portable install is around.
QString portable_data_directory(const QString& executable_directory);

// The same for the old portable installs of the pre-rename application (PodSync /
// DeinTunes below the desktop or the profile). Empty when none exists.
QString legacy_portable_data_directory();

} // namespace deintunes::desktop::qt
