// SPDX-License-Identifier: MIT
// Backups of the desktop metadata. Reference: application/library_backup.py (a
// ZIP of the metadata files with a manifest; the SQLite files are copied through
// the database's own backup API) and podsyncHeader.py:46 ("Lokale Mediathek
// sichern / übernehmen…").
//
// The port keeps the device-backup convention instead of a ZIP: one directory
// per backup below <settings>/backups/library/<timestamp>/ with a manifest.json.
// A SQLite file is copied through `VACUUM INTO`, which produces a consistent
// snapshot without reading a write-ahead log by hand; a plain copy would not.
//
// A restore is *scheduled*, exactly like the reference: the databases are open
// while the window runs, so the files are replaced at the next start, before any
// of them is opened.
#pragma once
#include <QString>
#include <QVector>
#include <filesystem>
#include <vector>

namespace deintunes::desktop::qt {

struct LibraryMetadataFile {
    QString name; // file name inside the backup
    std::filesystem::path path;
};

// The metadata the port keeps: settings.json and sync-policies.sqlite3 in the
// settings directory, the playlist store, the playback journal and the PC index
// in the library directory. Missing files are simply skipped.
std::vector<LibraryMetadataFile> library_metadata_files(const std::filesystem::path& settings_directory,
                                                       const std::filesystem::path& library_directory);

struct LibraryBackupSnapshot {
    QString id;      // directory name, "YYYY-MM-DD_HH-MM-SS"
    QString created; // ISO-8601 text from the manifest
    QString size;    // format_storage_size(bytes)
    quint64 bytes = 0;
    int files = 0;
    QString directory;
};

struct LibraryBackupOutcome {
    bool ok = false;
    QString error;
    LibraryBackupSnapshot snapshot;
};

// <settings>/backups/library — the counterpart of the reference's
// <data>/library-backups, one level below the device backups.
std::filesystem::path library_backup_root(const std::filesystem::path& settings_directory);

// Copies every metadata file into a fresh directory and writes its manifest. A
// half-written backup is removed again; nothing outside the backup root changes.
LibraryBackupOutcome create_library_backup(const std::filesystem::path& settings_directory,
                                          const std::filesystem::path& library_directory);

// Every backup below `backup_root` with a readable manifest, newest first. A
// directory without a manifest is skipped instead of guessed.
QVector<LibraryBackupSnapshot> list_library_backups(const std::filesystem::path& backup_root);

// Writes the pending-restore marker. The id must name a directory directly below
// `backup_root`; anything else is refused, so a marker cannot escape the tree.
bool schedule_library_restore(const std::filesystem::path& backup_root, const QString& snapshot_id,
                             QString* error = nullptr);

// True when a restore is waiting.
bool has_pending_library_restore(const std::filesystem::path& backup_root);

// Applies a scheduled restore: every file is staged next to its target and
// replaced atomically, stale -wal/-shm files are removed, then the marker goes
// away. Call this before any store opens its database. A missing marker is not an
// error and returns false.
bool apply_pending_library_restore(const std::filesystem::path& backup_root,
                                  const std::filesystem::path& settings_directory,
                                  const std::filesystem::path& library_directory,
                                  QString* error = nullptr);

} // namespace deintunes::desktop::qt
