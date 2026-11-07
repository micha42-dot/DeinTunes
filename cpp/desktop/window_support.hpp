// SPDX-License-Identifier: MIT
// Small text/path conversions shared by the window's translation units.
//
// window.cpp grew into one 8.800-line unit; its parts move into window_*.cpp files, and
// these helpers are what they all need. The overload set mirrors what window.cpp used
// locally, so a moved function keeps its behaviour exactly.
#pragma once
#include <QString>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace deintunes::desktop::qt::detail {

// UTF-8 bytes of the device/desktop layer to QString.
inline QString string(std::string_view value) {
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

inline QString optional(const std::optional<std::string>& value) {
    return value ? string(*value) : QString{};
}

// A filesystem path for the UI: the wide form is the only lossless one on Windows.
inline QString path(const std::filesystem::path& value) {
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
    return std::filesystem::path(value.toUtf8().toStdString());
#endif
}

inline std::filesystem::path path(const QString& value) {
    return fs_path(value);
}

} // namespace deintunes::desktop::qt::detail
