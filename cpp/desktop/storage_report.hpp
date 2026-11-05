// SPDX-License-Identifier: MIT
// Storage accounting of the desktop shell. Reference: application/database_storage.py
// visualised by gui/widgets/databaseStorageBrowser.py (columns "Component", "Size",
// "Limit", "Details"). The port reports real file sizes per component; the
// byte-level split into chunks (mhbd/mhsd/mhlt/mhod) of the reference is not
// ported and is named as such in DatabaseStorageReport::note.
#pragma once
#include <QString>
#include <QVector>
#include <filesystem>

namespace deintunes::desktop::qt {

struct StorageEntry {
    QString label;
    QString size;      // format_storage_size(bytes)
    QString limit;     // the 32-bit record range of the component, empty if none
    QString details;   // file count / path
    quint64 bytes = 0;
};

struct DatabaseStorageReport {
    QString mode;          // "classic" or "sqlite"
    QString database;      // path that was opened, empty when nothing is open
    QString root;          // iPod mount point
    QString physical_size; // format_storage_size(physical_bytes)
    quint64 physical_bytes = 0;
    QString free_size;
    quint64 free_bytes = 0;
    QString capacity_size;
    quint64 capacity_bytes = 0;
    QVector<StorageEntry> entries;
    QString note;
};

// format_bytes of sync/sync_executor.py:205-212: one decimal, 1024 steps.
QString format_storage_size(quint64 bytes);

// Reads sizes below the iPod root of `database_path`. Nothing is written; a
// missing component is reported with zero bytes instead of being invented.
DatabaseStorageReport analyze_database_storage(const std::filesystem::path& database_path);

} // namespace deintunes::desktop::qt
