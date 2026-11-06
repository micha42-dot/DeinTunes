// SPDX-License-Identifier: MIT
#include "library_backup.hpp"
#include "storage_report.hpp"
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>
#include <algorithm>
#include <map>
#include <set>

namespace deintunes::desktop::qt {
namespace {

constexpr auto k_manifest_name = "manifest.json";
constexpr auto k_manifest_kind = "deintunes-library-metadata";
constexpr auto k_pending_name = ".pending-restore.json";

// A snapshot id names a directory, never a path: no separators, no parent hop.
// schedule_library_restore writes such a name; a marker that carries anything
// else was edited or came from somewhere else and must not be resolved.
bool valid_snapshot_id(const QString& id) {
    return !id.isEmpty() && !id.contains(QLatin1Char('/')) &&
           !id.contains(QLatin1Char('\\')) && id != QLatin1String("..") &&
           id != QLatin1String(".");
}

QString path_text(const std::filesystem::path& value) {
#ifdef _WIN32
    return QString::fromStdWString(value.wstring());
#else
    return QString::fromStdString(value.string());
#endif
}

std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}

quint64 file_bytes(const std::filesystem::path& file) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return 0;
    const auto size = std::filesystem::file_size(file, error);
    return error ? 0 : static_cast<quint64>(size);
}

// SQLite's own snapshot: consistent even while the database is open with a
// write-ahead log, which a plain copy is not.
bool snapshot_sqlite(const std::filesystem::path& source, const std::filesystem::path& target,
                     QString* error) {
    const auto connection = QStringLiteral("deintunes-library-backup");
    bool ok = false;
    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        database.setDatabaseName(path_text(source));
        database.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (!database.open()) {
            if (error) *error = database.lastError().text();
        } else {
            auto escaped = path_text(target);
            escaped.replace(QLatin1Char('\''), QLatin1String("''"));
            QSqlQuery query(database);
            if (query.exec(QStringLiteral("VACUUM INTO '%1'").arg(escaped)))
                ok = true;
            else if (error)
                *error = query.lastError().text();
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(connection);
    return ok;
}

bool copy_file(const std::filesystem::path& source, const std::filesystem::path& target,
               QString* error) {
    std::error_code failure;
    std::filesystem::copy_file(source, target, std::filesystem::copy_options::overwrite_existing,
                               failure);
    if (failure) {
        if (error) *error = QString::fromStdString(failure.message());
        return false;
    }
    return true;
}

} // namespace

std::vector<LibraryMetadataFile> library_metadata_files(
    const std::filesystem::path& settings_directory, const std::filesystem::path& library_directory) {
    // The reference keeps settings.json, sync-policies.sqlite3 and the library
    // stores (library_backup.py:16-25). The port has the same and the PC index.
    std::vector<LibraryMetadataFile> files;
    files.push_back({QStringLiteral("settings.json"), settings_directory / "settings.json"});
    files.push_back(
        {QStringLiteral("sync-policies.sqlite3"), settings_directory / "sync-policies.sqlite3"});
    files.push_back({QStringLiteral("media-index.sqlite3"), library_directory / "media-index.sqlite3"});
    files.push_back({QStringLiteral("playlists.sqlite3"), library_directory / "playlists.sqlite3"});
    files.push_back({QStringLiteral("playback.sqlite3"), library_directory / "playback.sqlite3"});
    return files;
}

std::filesystem::path library_backup_root(const std::filesystem::path& settings_directory) {
    return settings_directory / "backups" / "library";
}

LibraryBackupOutcome create_library_backup(const std::filesystem::path& settings_directory,
                                          const std::filesystem::path& library_directory) {
    LibraryBackupOutcome outcome;
    const auto root = library_backup_root(settings_directory);
    const auto stamp = QDateTime::currentDateTime();
    auto id = stamp.toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    // Two backups inside one second would otherwise share a directory and the
    // second manifest would describe the first backup's files.
    for (int suffix = 2; std::filesystem::exists(root / fs_path(id)); ++suffix)
        id = stamp.toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss")) + QStringLiteral("-%1").arg(suffix);
    const auto directory = root / fs_path(id);
    std::error_code created;
    std::filesystem::create_directories(directory, created);
    if (created) {
        outcome.error = QStringLiteral("Could not create the backup directory: %1")
                            .arg(QString::fromStdString(created.message()));
        return outcome;
    }

    QJsonArray entries;
    QStringList copied;
    quint64 total = 0;
    // A half-written backup is removed again instead of being left as a
    // candidate the list would later offer.
    const auto give_up = [&](const QString& message) {
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
        outcome.error = message;
        return outcome;
    };
    for (const auto& file : library_metadata_files(settings_directory, library_directory)) {
        if (file_bytes(file.path) == 0) continue; // a store that does not exist yet
        const auto target = directory / fs_path(file.name);
        QString failure;
        const bool written = file.name.endsWith(QLatin1String(".sqlite3"))
                                 ? snapshot_sqlite(file.path, target, &failure)
                                 : copy_file(file.path, target, &failure);
        if (!written)
            return give_up(QStringLiteral("Could not back up %1: %2").arg(file.name, failure));
        const auto size = file_bytes(target);
        total += size;
        copied.append(file.name);
        entries.append(QJsonObject{{QStringLiteral("name"), file.name},
                                   {QStringLiteral("size"), static_cast<qint64>(size)}});
    }
    if (copied.isEmpty())
        return give_up(QStringLiteral("There is no metadata to back up yet."));

    QJsonObject manifest{{QStringLiteral("version"), 1},
                         {QStringLiteral("kind"), QString::fromLatin1(k_manifest_kind)},
                         {QStringLiteral("created"), stamp.toUTC().toString(Qt::ISODate)},
                         {QStringLiteral("files"), entries}};
    QFile handle(path_text(directory / k_manifest_name));
    if (!handle.open(QIODevice::WriteOnly) ||
        handle.write(QJsonDocument(manifest).toJson(QJsonDocument::Compact)) <= 0)
        return give_up(QStringLiteral("Could not write the backup manifest."));
    handle.close();

    outcome.ok = true;
    outcome.snapshot.id = id;
    outcome.snapshot.created = stamp.toUTC().toString(Qt::ISODate);
    outcome.snapshot.bytes = total;
    outcome.snapshot.size = format_storage_size(total);
    outcome.snapshot.files = copied.size();
    outcome.snapshot.directory = path_text(directory);
    return outcome;
}

QVector<LibraryBackupSnapshot> list_library_backups(const std::filesystem::path& backup_root) {
    QVector<LibraryBackupSnapshot> snapshots;
    std::error_code error;
    if (!std::filesystem::is_directory(backup_root, error) || error) return snapshots;
    for (std::filesystem::directory_iterator it(backup_root, error), end; it != end && !error;
         it.increment(error)) {
        QFile handle(path_text(it->path() / k_manifest_name));
        if (!handle.open(QIODevice::ReadOnly)) continue;
        const auto parsed = QJsonDocument::fromJson(handle.readAll()).object();
        if (parsed.value(QStringLiteral("kind")).toString() != QLatin1String(k_manifest_kind))
            continue;
        LibraryBackupSnapshot snapshot;
        snapshot.id = path_text(it->path().filename());
        snapshot.created = parsed.value(QStringLiteral("created")).toString();
        snapshot.directory = path_text(it->path());
        for (const auto& entry : parsed.value(QStringLiteral("files")).toArray()) {
            snapshot.bytes +=
                static_cast<quint64>(entry.toObject().value(QStringLiteral("size")).toDouble());
            ++snapshot.files;
        }
        snapshot.size = format_storage_size(snapshot.bytes);
        snapshots.push_back(snapshot);
    }
    // The directory name is a timestamp, so sorting by name sorts by age.
    std::sort(snapshots.begin(), snapshots.end(),
              [](const auto& left, const auto& right) { return left.id > right.id; });
    return snapshots;
}

bool schedule_library_restore(const std::filesystem::path& backup_root, const QString& snapshot_id,
                             QString* error) {
    if (error) error->clear();
    // The id names a directory, never a path: no separators, no parent hop.
    if (!valid_snapshot_id(snapshot_id)) {
        if (error) *error = QStringLiteral("Invalid backup name.");
        return false;
    }
    if (!std::filesystem::exists(backup_root / fs_path(snapshot_id) / k_manifest_name)) {
        if (error) *error = QStringLiteral("That backup does not exist.");
        return false;
    }
    std::error_code created;
    std::filesystem::create_directories(backup_root, created);
    QFile handle(path_text(backup_root / k_pending_name));
    if (!handle.open(QIODevice::WriteOnly)) {
        if (error) *error = handle.errorString();
        return false;
    }
    const QJsonObject marker{{QStringLiteral("id"), snapshot_id}};
    handle.write(QJsonDocument(marker).toJson(QJsonDocument::Compact));
    handle.close();
    return true;
}

bool has_pending_library_restore(const std::filesystem::path& backup_root) {
    std::error_code error;
    return std::filesystem::is_regular_file(backup_root / k_pending_name, error) && !error;
}




bool apply_pending_library_restore(const std::filesystem::path& backup_root,
                                  const std::filesystem::path& settings_directory,
                                  const std::filesystem::path& library_directory,
                                  QString* error) {
    if (error) error->clear();
    const auto marker = backup_root / k_pending_name;
    std::error_code exists;
    if (!std::filesystem::is_regular_file(marker, exists) || exists) return false;

    QFile marker_file(path_text(marker));
    if (!marker_file.open(QIODevice::ReadOnly)) {
        if (error) *error = marker_file.errorString();
        return false;
    }
    const auto id = QJsonDocument::fromJson(marker_file.readAll())
                        .object()
                        .value(QStringLiteral("id"))
                        .toString();
    marker_file.close();
    // A marker that can never be honoured is dropped: it is the only thing that
    // keeps the backup dialog's apply button disabled, so leaving it would lock
    // the feature for good. A failure *while* restoring keeps it for a retry.
    const auto drop_marker = [&marker] {
        std::error_code ignored;
        std::filesystem::remove(marker, ignored);
    };
    if (!valid_snapshot_id(id)) {
        // A marker naming a path is refused before anything is resolved.
        drop_marker();
        if (error)
            *error = QStringLiteral(
                "The scheduled library restore names an invalid backup; it was dropped.");
        return false;
    }
    const auto directory = backup_root / fs_path(id);
    QFile manifest(path_text(directory / k_manifest_name));
    if (!manifest.open(QIODevice::ReadOnly)) {
        drop_marker();
        if (error)
            *error = QStringLiteral(
                "The scheduled library restore is unreadable (the backup is gone); it was "
                "dropped.");
        return false;
    }
    const auto files = QJsonDocument::fromJson(manifest.readAll())
                           .object()
                           .value(QStringLiteral("files"))
                           .toArray();
    manifest.close();

    // Only the names the port knows are restored, so a manifest can never write
    // outside the settings and library directories.
    std::map<QString, std::filesystem::path> targets;
    for (const auto& file : library_metadata_files(settings_directory, library_directory))
        targets.emplace(file.name, file.path);

    bool restored = false;
    bool failed = false;
    for (const auto& entry : files) {
        const auto name = entry.toObject().value(QStringLiteral("name")).toString();
        const auto found = targets.find(name);
        if (found == targets.end()) continue;
        const auto source = directory / fs_path(name);
        if (file_bytes(source) == 0) continue;
        const auto target = found->second;
        std::error_code created;
        std::filesystem::create_directories(target.parent_path(), created);
        auto staged = target;
        staged += ".restore.tmp";
        std::error_code copy_error;
        std::filesystem::copy_file(source, staged,
                                   std::filesystem::copy_options::overwrite_existing, copy_error);
        if (copy_error) {
            if (error) *error = QStringLiteral("Could not restore %1: %2")
                                    .arg(name, QString::fromStdString(copy_error.message()));
            failed = true;
            continue;
        }
        std::error_code rename_error;
        std::filesystem::rename(staged, target, rename_error);
        if (rename_error) {
            std::error_code cleanup;
            std::filesystem::remove(staged, cleanup);
            if (error) *error = QStringLiteral("Could not replace %1: %2")
                                    .arg(name, QString::fromStdString(rename_error.message()));
            failed = true;
            continue;
        }
        // A write-ahead log belongs to the database that was just replaced.
        for (const auto* suffix : {"-wal", "-shm"}) {
            auto sidecar = target;
            sidecar += suffix;
            std::error_code ignored;
            std::filesystem::remove(sidecar, ignored);
        }
        restored = true;
    }
    if (!failed) {
        std::error_code ignored;
        std::filesystem::remove(marker, ignored);
    }
    return !failed && restored;
}

} // namespace deintunes::desktop::qt
