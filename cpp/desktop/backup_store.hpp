// SPDX-License-Identifier: MIT
// Device backups of the desktop shell. Reference: sync/backup_manager.py (a
// content-addressable repository) and gui/widgets/backupBrowser.py ("Backup Now",
// snapshot list, "Open"). The port takes a plain file snapshot: one directory per
// backup below <data>/backups/<device>/<timestamp>/ with a snapshot.json manifest.
// The content-addressable object store and the restore path of the reference are
// not ported.
#pragma once
#include <QString>
#include <QVector>
#include <filesystem>

namespace deintunes::desktop::qt {

struct BackupSnapshot {
    QString id;        // "<device>/<timestamp>", relative to the backup directory
    QString label;     // device label from the manifest
    QString created;   // ISO-8601 text from the manifest
    QString size;      // format_storage_size(bytes)
    quint64 bytes = 0;
    int files = 0;
    QString directory;
};

struct BackupOutcome {
    bool ok = false;
    QString error;
    BackupSnapshot snapshot;
};

// <data>/backups, the port's counterpart of _resolve_default_backup_dir()
// (backup_manager.py:72-83).
QString device_backup_directory(const QString& data_directory);

// Copies iTunesDB, iTunesCDB, ArtworkDB and the Photo Database (only those that
// exist) into a fresh directory and writes its manifest. Nothing on the device is
// touched. SHA-256 checks verify the copies and that every source stayed stable.
// An active device writer is refused; the backup itself only reads the iPod.
// A half-written backup is removed again.
BackupOutcome create_device_backup(const std::filesystem::path& device_root,
                                   const std::filesystem::path& backup_directory,
                                   const QString& label);

// Every backup below `backup_directory` with a readable manifest, newest first.
// Entries without a manifest are skipped instead of being guessed.
QVector<BackupSnapshot> list_device_backups(const std::filesystem::path& backup_directory);

// Restores the database files of `snapshot_id` onto `device_root`. Every file is
// verified and staged before any target is replaced. A failed replacement rolls
// back previously replaced files. A rollback failure retains recovery files and
// reports their location. Timestamp-only legacy IDs must be unambiguous.
BackupOutcome restore_device_backup(const std::filesystem::path& device_root,
                                    const std::filesystem::path& backup_directory,
                                    const QString& snapshot_id);

// Deletes one snapshot directory. The tree is only removed when `snapshot_id`
// names a direct child of a device directory below `backup_directory`; a
// missing snapshot, a missing manifest or a path that escapes the tree is
// refused and fills `error`.
bool delete_device_backup(const std::filesystem::path& backup_directory,
                          const QString& snapshot_id, QString* error = nullptr);

} // namespace deintunes::desktop::qt
