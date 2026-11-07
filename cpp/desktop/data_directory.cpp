// SPDX-License-Identifier: MIT
// The template's launcher keeps settings and the library below
// <install root>/runtime/native-state (start_windows.ps1:11). A start from the build
// tree, the deployed app folder or an old "PodSync" folder must find the same data;
// otherwise every normal start reads the empty ~/iOpenPod fallback, and the shows look
// forgotten and their cached artwork is not found.
#include "data_directory.hpp"
#include <QDir>
#include <QFileInfo>
#include <QStringList>

namespace deintunes::desktop::qt {
namespace {

bool looks_like_data(const QString& directory) {
    return QFileInfo::exists(directory + QStringLiteral("/settings")) ||
           QFileInfo::exists(directory + QStringLiteral("/data"));
}

} // namespace

QString portable_data_directory(const QString& executable_directory) {
    QDir directory(executable_directory);
    for (int depth = 0; depth < 6; ++depth) {
        const auto candidate = directory.filePath(QStringLiteral("runtime/native-state"));
        if (looks_like_data(candidate)) return QDir::cleanPath(candidate);
        if (!directory.cdUp()) break;
    }
    return {};
}

QString legacy_portable_data_directory() {
    const auto home = QDir::homePath();
    QStringList bases{
        QDir(home).filePath(QStringLiteral("Desktop/PodSync")),
        QDir(home).filePath(QStringLiteral("PodSync")),
        QDir(home).filePath(QStringLiteral("Desktop/DeinTunes")),
        QDir(home).filePath(QStringLiteral("DeinTunes")),
    };
    const auto local_app_data = QString::fromLocal8Bit(qgetenv("LOCALAPPDATA"));
    if (!local_app_data.isEmpty())
        bases << QDir(local_app_data).filePath(QStringLiteral("PodSync"));
    for (const auto& base : bases) {
        const auto candidate = QDir(base).filePath(QStringLiteral("runtime/native-state"));
        if (looks_like_data(candidate)) return QDir::cleanPath(candidate);
    }
    // A portable copy somewhere on the desktop: the usual place of the old install.
    const QDir desktop(QDir(home).filePath(QStringLiteral("Desktop")));
    for (const auto& entry : desktop.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto candidate =
            QDir(desktop.filePath(entry)).filePath(QStringLiteral("runtime/native-state"));
        if (looks_like_data(candidate)) return QDir::cleanPath(candidate);
    }
    return {};
}

} // namespace deintunes::desktop::qt
