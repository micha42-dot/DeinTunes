// SPDX-License-Identifier: MIT
// Path conversions that stay correct on Windows.
//
// std::filesystem::path::string() returns the native narrow form, which is the ANSI
// code page on Windows, while QString::fromStdString() reads UTF-8: a path with an
// umlaut comes out as mojibake and the reverse direction looks for a file that does not
// exist. These helpers always use the wide form where the platform has one. (The Qt
// window keeps its own copies of the same two helpers; they predate this header and are
// file-local there.)
#pragma once
#include <QString>
#include <filesystem>

namespace deintunes::desktop::qt {

inline QString qt_path(const std::filesystem::path& value) {
#ifdef _WIN32
    return QString::fromStdWString(value.native());
#else
    return QString::fromUtf8(value.native());
#endif
}

inline std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}

} // namespace deintunes::desktop::qt
