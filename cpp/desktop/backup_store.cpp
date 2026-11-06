// SPDX-License-Identifier: MIT
#include "backup_store.hpp"
#include "storage_report.hpp"
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <system_error>
#include <vector>

namespace deintunes::desktop::qt {
namespace {

std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}

QString path_text(const std::filesystem::path& value) {
#ifdef _WIN32
    return QString::fromStdWString(value.wstring());
#else
    return QString::fromStdString(value.string());
#endif
}

// The files a snapshot keeps. Everything else on the device is media and stays
// where it is (backup_manager.py:9-14 excludes the payloads as well).
const char* const k_device_files[] = {
    "iPod_Control/iTunes/iTunesDB",
    "iPod_Control/iTunes/iTunesCDB",
    "iPod_Control/Artwork/ArtworkDB",
    "iPod_Control/Photos/Photo Database",
};

QString device_slug(const QString& label) {
    QString slug;
    for (const auto& character : label)
        if (character.isLetterOrNumber() || character == QLatin1Char('-') || character == QLatin1Char('_'))
            slug.append(character);
    if (slug.isEmpty()) slug = QStringLiteral("device");
    return slug.left(48);
}

bool write_manifest(const std::filesystem::path& target, const QJsonObject& manifest) {
    // Atomic like the settings file: temp file, then replace.
    const auto file = target / "snapshot.json";
    const auto temp = target / "snapshot.json.tmp";
    QFile out(path_text(temp));
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    const auto document = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    if (out.write(document) != document.size()) {
        out.close();
        return false;
    }
    out.close();
    std::error_code error;
    std::filesystem::rename(temp, file, error);
    return !error;
}

// The snapshot directory with `id` below any device directory, or empty. The id
// is one directory name and never a path, so no snapshot can escape the tree.
std::filesystem::path find_snapshot(const std::filesystem::path& backup_directory, const QString& id) {
    if (id.isEmpty() || id.contains(QLatin1Char('/')) || id.contains(QLatin1Char('\\')) ||
        id.contains(QStringLiteral("..")))
        return {};
    std::error_code error;
    if (!std::filesystem::is_directory(backup_directory, error) || error) return {};
    std::filesystem::directory_iterator device_it(backup_directory, error);
    const std::filesystem::directory_iterator end;
    while (!error && device_it != end) {
        std::error_code sub_error;
        if (device_it->is_directory(sub_error) && !sub_error) {
            const auto candidate = device_it->path() / fs_path(id);
            if (std::filesystem::is_regular_file(candidate / "snapshot.json", sub_error) && !sub_error)
                return candidate;
        }
        error.clear();
        device_it.increment(error);
    }
    return {};
}

} // namespace

QString device_backup_directory(const QString& data_directory) {
    return QDir(data_directory).filePath(QStringLiteral("backups"));
}

BackupOutcome create_device_backup(const std::filesystem::path& device_root,
                                   const std::filesystem::path& backup_directory,
                                   const QString& label) {
    BackupOutcome outcome;
    if (device_root.empty()) {
        outcome.error = QStringLiteral("No device is open.");
        return outcome;
    }
    // Only what exists is copied; a device without a database has nothing to keep.
    std::vector<std::pair<QString, std::filesystem::path>> sources;
    std::error_code error;
    for (const auto* relative : k_device_files) {
        const auto source = device_root / fs_path(QString::fromLatin1(relative));
        if (std::filesystem::is_regular_file(source, error) && !error)
            sources.emplace_back(QString::fromLatin1(relative), source);
        error.clear();
    }
    if (sources.empty()) {
        outcome.error = QStringLiteral("The device has no database to back up.");
        return outcome;
    }

    const auto now = QDateTime::currentDateTime();
    const auto stamp = now.toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss"));
    const auto target = backup_directory / fs_path(device_slug(label)) / fs_path(stamp);
    if (std::filesystem::exists(target, error)) {
        outcome.error = QStringLiteral("A backup with this timestamp exists already.");
        return outcome;
    }
    std::filesystem::create_directories(target, error);
    if (error) {
        outcome.error = QStringLiteral("The backup directory could not be created.");
        return outcome;
    }

    const auto discard = [&target] {
        std::error_code ignored;
        std::filesystem::remove_all(target, ignored);
    };
    QJsonArray entries;
    quint64 total = 0;
    for (const auto& [relative, source] : sources) {
        const auto destination = target / fs_path(relative);
        std::filesystem::create_directories(destination.parent_path(), error);
        if (!error)
            std::filesystem::copy_file(source, destination,
                                       std::filesystem::copy_options::overwrite_existing, error);
        if (error) {
            discard();
            outcome.error = QStringLiteral("A database file could not be copied.");
            return outcome;
        }
        const auto bytes = std::filesystem::file_size(destination, error);
        if (error) {
            discard();
            outcome.error = QStringLiteral("A copied file cannot be measured.");
            return outcome;
        }
        total += static_cast<quint64>(bytes);
        entries.append(QJsonObject{{QStringLiteral("path"), relative},
                                   {QStringLiteral("bytes"), static_cast<qint64>(bytes)}});
    }

    QJsonObject manifest;
    manifest.insert(QStringLiteral("version"), 1);
    manifest.insert(QStringLiteral("created"), now.toString(Qt::ISODate));
    manifest.insert(QStringLiteral("label"), label);
    manifest.insert(QStringLiteral("device"), path_text(device_root));
    manifest.insert(QStringLiteral("bytes"), static_cast<qint64>(total));
    manifest.insert(QStringLiteral("files"), entries);
    if (!write_manifest(target, manifest)) {
        discard();
        outcome.error = QStringLiteral("The manifest could not be written.");
        return outcome;
    }

    outcome.ok = true;
    outcome.snapshot.id = stamp;
    outcome.snapshot.label = label;
    outcome.snapshot.created = now.toString(Qt::ISODate);
    outcome.snapshot.bytes = total;
    outcome.snapshot.size = format_storage_size(total);
    outcome.snapshot.files = entries.size();
    outcome.snapshot.directory = path_text(target);
    return outcome;
}

QVector<BackupSnapshot> list_device_backups(const std::filesystem::path& backup_directory) {
    QVector<BackupSnapshot> snapshots;
    std::error_code error;
    if (!std::filesystem::is_directory(backup_directory, error) || error) return snapshots;
    // <backups>/<device>/<timestamp>/snapshot.json
    std::filesystem::directory_iterator device_it(backup_directory, error);
    const std::filesystem::directory_iterator end;
    while (!error && device_it != end) {
        std::error_code device_error;
        if (device_it->is_directory(device_error) && !device_error) {
            std::filesystem::directory_iterator snapshot_it(device_it->path(), device_error);
            while (!device_error && snapshot_it != end) {
                if (snapshot_it->is_directory(device_error) && !device_error) {
                    QFile manifest(path_text(snapshot_it->path() / "snapshot.json"));
                    if (manifest.open(QIODevice::ReadOnly)) {
                        const auto document = QJsonDocument::fromJson(manifest.readAll());
                        const auto object = document.object();
                        // A directory without a readable manifest is not a backup of
                        // this port and stays untouched.
                        if (object.contains(QStringLiteral("created"))) {
                            BackupSnapshot snapshot;
                            snapshot.id = path_text(snapshot_it->path().filename());
                            snapshot.label = object.value(QStringLiteral("label")).toString();
                            snapshot.created = object.value(QStringLiteral("created")).toString();
                            snapshot.bytes = static_cast<quint64>(
                                object.value(QStringLiteral("bytes")).toInteger());
                            snapshot.size = format_storage_size(snapshot.bytes);
                            snapshot.files = object.value(QStringLiteral("files")).toArray().size();
                            snapshot.directory = path_text(snapshot_it->path());
                            snapshots.push_back(snapshot);
                        }
                    }
                }
                device_error.clear();
                snapshot_it.increment(device_error);
            }
        }
        error.clear();
        device_it.increment(error);
    }
    // Newest first; the timestamp id orders like an ISO date.
    std::sort(snapshots.begin(), snapshots.end(), [](const BackupSnapshot& left, const BackupSnapshot& right) {
        return left.created > right.created;
    });
    return snapshots;
}

BackupOutcome restore_device_backup(const std::filesystem::path& device_root,
                                    const std::filesystem::path& backup_directory,
                                    const QString& snapshot_id) {
    BackupOutcome outcome;
    if (device_root.empty()) {
        outcome.error = QStringLiteral("No device is open.");
        return outcome;
    }
    const auto snapshot_dir = find_snapshot(backup_directory, snapshot_id);
    if (snapshot_dir.empty()) {
        outcome.error = QStringLiteral("The backup was not found.");
        return outcome;
    }
    QFile manifest_file(path_text(snapshot_dir / "snapshot.json"));
    if (!manifest_file.open(QIODevice::ReadOnly)) {
        outcome.error = QStringLiteral("The manifest could not be read.");
        return outcome;
    }
    const auto manifest = QJsonDocument::fromJson(manifest_file.readAll()).object();
    const auto entries = manifest.value(QStringLiteral("files")).toArray();
    if (entries.isEmpty()) {
        outcome.error = QStringLiteral("The backup contains no files.");
        return outcome;
    }
    for (const auto& value : entries) {
        const auto relative = value.toObject().value(QStringLiteral("path")).toString();
        if (relative.isEmpty()) continue;
        // Only the four snapshot files may be restored; a manifest never
        // redirects a restore outside the device's metadata files.
        bool known = false;
        for (const auto* device_file : k_device_files)
            if (relative == QString::fromLatin1(device_file)) { known = true; break; }
        if (!known) continue;
        const auto source = snapshot_dir / fs_path(relative);
        std::error_code error;
        if (!std::filesystem::is_regular_file(source, error) || error) {
            outcome.error = QStringLiteral("The backup file %1 is missing.").arg(relative);
            return outcome;
        }
        // Stage next to the target and replace atomically; a failed copy leaves
        // the device file it replaces untouched.
        const auto target = device_root / fs_path(relative);
        std::filesystem::create_directories(target.parent_path(), error);
        auto temp = target;
        temp += fs_path(QStringLiteral(".restore.tmp"));
        std::filesystem::copy_file(source, temp, std::filesystem::copy_options::overwrite_existing, error);
        if (error) {
            outcome.error = QStringLiteral("Could not stage %1.").arg(relative);
            return outcome;
        }
        std::filesystem::rename(temp, target, error);
        if (error) {
            std::error_code cleanup;
            std::filesystem::remove(temp, cleanup);
            outcome.error = QStringLiteral("Could not replace %1.").arg(relative);
            return outcome;
        }
    }
    outcome.ok = true;
    outcome.snapshot.id = snapshot_id;
    outcome.snapshot.label = manifest.value(QStringLiteral("label")).toString();
    outcome.snapshot.created = manifest.value(QStringLiteral("created")).toString();
    outcome.snapshot.bytes = static_cast<quint64>(manifest.value(QStringLiteral("bytes")).toInteger());
    outcome.snapshot.size = format_storage_size(outcome.snapshot.bytes);
    outcome.snapshot.files = entries.size();
    outcome.snapshot.directory = path_text(snapshot_dir);
    return outcome;
}

bool delete_device_backup(const std::filesystem::path& backup_directory,
                          const QString& snapshot_id, QString* error) {
    if (error) error->clear();
    const auto snapshot_dir = find_snapshot(backup_directory, snapshot_id);
    if (snapshot_dir.empty()) {
        if (error) *error = QStringLiteral("The backup was not found.");
        return false;
    }
    std::error_code remove_error;
    std::filesystem::remove_all(snapshot_dir, remove_error);
    if (remove_error) {
        if (error) *error = QStringLiteral("The backup could not be deleted.");
        return false;
    }
    return true;
}

} // namespace deintunes::desktop::qt


