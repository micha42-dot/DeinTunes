// SPDX-License-Identifier: MIT
#include "backup_store.hpp"
#include "storage_report.hpp"
#include "deintunes/ipod/device_write.hpp"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <algorithm>
#include <system_error>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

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

void check_member(const std::filesystem::path& root, const std::filesystem::path& relative) {
    if (relative.empty() || relative.is_absolute()) throw std::runtime_error("Invalid backup path");
    auto current = root;
    for (const auto& part : relative) {
        if (part == "." || part == "..") throw std::runtime_error("Invalid backup path");
        current /= part;
        std::error_code error;
        const auto status = std::filesystem::symlink_status(current, error);
        if (error == std::errc::no_such_file_or_directory || status.type() == std::filesystem::file_type::not_found) break;
        if (error) throw std::system_error(error, "Cannot inspect backup path");
        if (std::filesystem::is_symlink(status)) throw std::runtime_error("Linked backup paths are unsupported");
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(current.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES)
            throw std::system_error(GetLastError(), std::system_category(), "Cannot inspect backup path");
        if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
            throw std::runtime_error("Linked backup paths are unsupported");
#endif
    }
}

QByteArray file_hash(const std::filesystem::path& path) {
    QFile file(path_text(path));
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("The backup file could not be read");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) throw std::runtime_error("The backup file could not be verified");
    return hash.result().toHex();
}

void check_writer(const std::filesystem::path& root) {
    if (std::filesystem::exists(root / "iPod_Control" / ".deintunes-writer-lock"))
        throw std::runtime_error("Another device write is active. Retry the backup after it finishes.");
}

QString device_identity(const std::filesystem::path& root) {
    check_member(root, "iPod_Control/Device/SysInfo");
    QFile file(path_text(root / "iPod_Control" / "Device" / "SysInfo"));
    if (!file.exists()) return {};
    if (!file.open(QIODevice::ReadOnly) || file.size() > 256 * 1024)
        throw std::runtime_error("The iPod identity could not be read");
    QString serial, guid;
    for (const auto& line : QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'))) {
        const auto colon = line.indexOf(QLatin1Char(':'));
        if (colon < 0) continue;
        const auto name = line.left(colon).trimmed();
        const auto value = line.mid(colon + 1).trimmed();
        if (name == QLatin1String("pszSerialNumber")) serial = value.toCaseFolded();
        if (name == QLatin1String("FirewireGuid")) guid = value.toLower();
    }
    if (guid.startsWith(QLatin1String("0x"))) guid.remove(0, 2);
    const bool valid_guid = guid.size() == 16 && guid != QLatin1String("0000000000000000") &&
        std::all_of(guid.begin(), guid.end(), [](QChar ch) {
            return (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
                   (ch >= QLatin1Char('a') && ch <= QLatin1Char('f'));
        });
    if (valid_guid) return QStringLiteral("guid:") + guid;
    return serial.isEmpty() ? QString{} : QStringLiteral("serial:") + serial;
}

void replace_file(const std::filesystem::path& source, const std::filesystem::path& target) {
#ifdef _WIN32
    if (!MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::system_error(GetLastError(), std::system_category(), "Could not replace the device metadata file");
#else
    std::filesystem::rename(source, target);
#endif
}

// Qualified IDs identify both device and snapshot. Old timestamp-only IDs
// remain readable when exactly one snapshot matches.
std::filesystem::path find_snapshot(const std::filesystem::path& backup_directory, const QString& id) {
    try {
        const auto parts = id.split(QLatin1Char('/'));
        if (parts.empty() || parts.size() > 2) return {};
        for (const auto& part : parts) {
            if (part.isEmpty() || part == QLatin1String(".") || part.contains(QStringLiteral("..")) ||
                part.endsWith(QLatin1Char('.')) || part.endsWith(QLatin1Char(' '))) return {};
            for (const auto character : part)
                if (character.unicode() < 32 || QStringLiteral("<>:\"|?*\\").contains(character)) return {};
        }
        std::error_code error;
        if (!std::filesystem::is_directory(backup_directory, error) || error) return {};
        if (parts.size() == 2) {
            const auto relative = fs_path(id);
            check_member(backup_directory, relative / "snapshot.json");
            const auto candidate = backup_directory / relative;
            return std::filesystem::is_regular_file(candidate / "snapshot.json", error) && !error
                       ? candidate : std::filesystem::path{};
        }
        std::filesystem::path found;
        std::filesystem::directory_iterator device_it(backup_directory, error);
        const std::filesystem::directory_iterator end;
        while (!error && device_it != end) {
            std::error_code sub_error;
            if (device_it->is_directory(sub_error) && !sub_error) {
                const auto candidate = device_it->path() / fs_path(id);
                if (std::filesystem::is_regular_file(candidate / "snapshot.json", sub_error) && !sub_error) {
                    check_member(backup_directory, candidate.lexically_relative(backup_directory) / "snapshot.json");
                    if (!found.empty()) return {};
                    found = candidate;
                }
            }
            error.clear();
            device_it.increment(error);
        }
        return found;
    } catch (const std::exception&) {
        return {};
    }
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
    std::filesystem::path created_directory;
    try {
        check_member(device_root, "iPod_Control");
        check_writer(device_root);
        const auto identity = device_identity(device_root);
        const auto device_directory = identity.isEmpty() ? device_slug(label)
            : QStringLiteral("device-") + QString::fromLatin1(
                QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
        // Only what exists is copied; a device without a database has nothing to keep.
        std::vector<std::pair<QString, std::filesystem::path>> sources;
        std::error_code error;
        for (const auto* relative : k_device_files) {
            const auto source = device_root / fs_path(QString::fromLatin1(relative));
            check_member(device_root, fs_path(QString::fromLatin1(relative)));
            if (std::filesystem::is_regular_file(source, error) && !error)
                sources.emplace_back(QString::fromLatin1(relative), source);
            error.clear();
        }
        if (sources.empty()) {
            outcome.error = QStringLiteral("The device has no database to back up.");
            return outcome;
        }
        std::vector<QByteArray> source_hashes;
        source_hashes.reserve(sources.size());
        for (const auto& source : sources) source_hashes.push_back(file_hash(source.second));

        const auto now = QDateTime::currentDateTime();
        const auto stamp = now.toString(QStringLiteral("yyyy-MM-dd_HH-mm-ss-zzz"));
        const auto target = backup_directory / fs_path(device_directory) / fs_path(stamp);
        check_member(backup_directory, target.lexically_relative(backup_directory));
        if (std::filesystem::exists(target, error)) {
            outcome.error = QStringLiteral("A backup with this timestamp exists already.");
            return outcome;
        }
        std::filesystem::create_directories(target, error);
        if (error) {
            outcome.error = QStringLiteral("The backup directory could not be created.");
            return outcome;
        }
        created_directory = target;

        const auto discard = [&target] {
            std::error_code ignored;
            std::filesystem::remove_all(target, ignored);
        };
        QJsonArray entries;
        quint64 total = 0;
        for (std::size_t at = 0; at < sources.size(); ++at) {
            const auto& [relative, source] = sources[at];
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
            const auto hash = file_hash(destination);
            if (hash != source_hashes[at]) throw std::runtime_error("A copied backup file differs from its source");
            entries.append(QJsonObject{{QStringLiteral("path"), relative},
                                       {QStringLiteral("bytes"), static_cast<qint64>(bytes)},
                                       {QStringLiteral("sha256"), QString::fromLatin1(hash)}});
        }
        check_writer(device_root);
        for (std::size_t at = 0; at < sources.size(); ++at)
            if (file_hash(sources[at].second) != source_hashes[at])
                throw std::runtime_error("The device metadata changed during backup");
        for (const auto* relative : k_device_files) {
            const auto source = device_root / fs_path(QString::fromLatin1(relative));
            const bool copied = std::any_of(sources.begin(), sources.end(), [&](const auto& entry) {
                return entry.second == source;
            });
            if (std::filesystem::is_regular_file(source) != copied)
                throw std::runtime_error("The device metadata changed during backup");
        }

        QJsonObject manifest;
        manifest.insert(QStringLiteral("version"), 2);
        if (identity != device_identity(device_root))
            throw std::runtime_error("The connected iPod changed during backup");
        manifest.insert(QStringLiteral("device_identity"), identity);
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
        outcome.snapshot.id = device_directory + QLatin1Char('/') + stamp;
        outcome.snapshot.label = label;
        outcome.snapshot.created = now.toString(Qt::ISODate);
        outcome.snapshot.bytes = total;
        outcome.snapshot.size = format_storage_size(total);
        outcome.snapshot.files = entries.size();
        outcome.snapshot.directory = path_text(target);
        return outcome;
    } catch (const std::exception& error) {
        outcome.ok = false;
        outcome.error = QString::fromUtf8(error.what());
        if (!created_directory.empty()) {
            std::error_code ignored;
            std::filesystem::remove_all(created_directory, ignored);
        }
        return outcome;
    }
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
                    const auto id = QDir::fromNativeSeparators(
                        path_text(snapshot_it->path().lexically_relative(backup_directory)));
                    if (find_snapshot(backup_directory, id) == snapshot_it->path() &&
                        manifest.size() <= 1024 * 1024 && manifest.open(QIODevice::ReadOnly)) {
                        const auto document = QJsonDocument::fromJson(manifest.readAll());
                        const auto object = document.object();
                        // A directory without a readable manifest is not a backup of
                        // this port and stays untouched.
                        if (object.contains(QStringLiteral("created"))) {
                            BackupSnapshot snapshot;
                            snapshot.id = id;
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
    try {
        check_member(device_root, "iPod_Control");
        ipod::DeviceLock lock(device_root / "iPod_Control");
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
        if (manifest_file.size() > 1024 * 1024) throw std::runtime_error("The backup manifest is too large");
        QJsonParseError parse_error;
        const auto manifest_document = QJsonDocument::fromJson(manifest_file.readAll(), &parse_error);
        if (parse_error.error != QJsonParseError::NoError || !manifest_document.isObject())
            throw std::runtime_error("The backup manifest is invalid");
        const auto manifest = manifest_document.object();
        const auto version = manifest.value(QStringLiteral("version")).toInt();
        if (version != 1 && version != 2) throw std::runtime_error("Unsupported backup version");
        const auto identity = manifest.value(QStringLiteral("device_identity")).toString();
        if (!identity.isEmpty() && identity != device_identity(device_root))
            throw std::runtime_error("This backup belongs to a different iPod");
        const auto entries = manifest.value(QStringLiteral("files")).toArray();
        if (entries.isEmpty() || entries.size() > 4) {
            outcome.error = QStringLiteral("The backup contains no files.");
            return outcome;
        }
        struct RestoreFile {
            QString relative;
            std::filesystem::path source, target, staged, previous;
            QByteArray hash, previous_hash;
            bool existed = false, applied = false;
        };
        std::vector<RestoreFile> files;
        files.reserve(static_cast<std::size_t>(entries.size()));
        QSet<QString> seen;
        for (const auto& value : entries) {
            const auto entry = value.toObject();
            const auto relative = entry.value(QStringLiteral("path")).toString();
            bool known = false;
            for (const auto* device_file : k_device_files)
                if (relative == QString::fromLatin1(device_file)) { known = true; break; }
            if (!known || seen.contains(relative)) throw std::runtime_error("Invalid or repeated backup file path");
            seen.insert(relative);
            check_member(snapshot_dir, fs_path(relative));
            check_member(device_root, fs_path(relative));
            const auto source = snapshot_dir / fs_path(relative);
            const auto target = device_root / fs_path(relative);
            std::error_code error;
            if (!std::filesystem::is_regular_file(source, error) || error) {
                outcome.error = QStringLiteral("The backup file %1 is missing.").arg(relative);
                return outcome;
            }
            const auto expected_size = entry.value(QStringLiteral("bytes")).toInteger(-1);
            if (expected_size < 0 || std::filesystem::file_size(source) != static_cast<std::uint64_t>(expected_size))
                throw std::runtime_error("A backup file has changed size");
            const auto hash = file_hash(source);
            if ((version == 2 || entry.contains(QStringLiteral("sha256"))) &&
                hash != entry.value(QStringLiteral("sha256")).toString().toLatin1())
                throw std::runtime_error("A backup file failed its SHA-256 check");
            const bool existed = std::filesystem::exists(target);
            if (existed && !std::filesystem::is_regular_file(target))
                throw std::runtime_error("A device metadata target is not a regular file");
            RestoreFile file;
            file.relative = relative;
            file.source = source;
            file.target = target;
            file.hash = hash;
            file.existed = existed;
            files.push_back(std::move(file));
        }
        QTemporaryDir staging(path_text(device_root / "iPod_Control" / ".deintunes-restore-XXXXXX"));
        if (!staging.isValid()) throw std::runtime_error("Could not create the restore staging directory");
        const auto working = fs_path(staging.path());
        for (std::size_t at = 0; at < files.size(); ++at) {
            auto& file = files[at];
            file.staged = working / ("new-" + std::to_string(at));
            file.previous = working / ("old-" + std::to_string(at));
            std::filesystem::copy_file(file.source, file.staged);
            if (file_hash(file.staged) != file.hash) throw std::runtime_error("A staged backup file failed verification");
            if (file.existed) {
                file.previous_hash = file_hash(file.target);
                std::filesystem::copy_file(file.target, file.previous);
                if (file_hash(file.previous) != file.previous_hash)
                    throw std::runtime_error("The existing device metadata could not be saved for rollback");
            }
            std::filesystem::create_directories(file.target.parent_path());
        }
        for (const auto& file : files) {
            check_member(device_root, fs_path(file.relative));
            if (std::filesystem::exists(file.target) != file.existed ||
                (file.existed && file_hash(file.target) != file.previous_hash))
                throw std::runtime_error("The device metadata changed during restore preparation");
        }
        try {
            for (auto& file : files) {
                check_member(device_root, fs_path(file.relative));
                replace_file(file.staged, file.target);
                file.applied = true;
            }
        } catch (const std::exception& failure) {
            bool recovered = true;
            for (auto it = files.rbegin(); it != files.rend(); ++it) {
                if (!it->applied) continue;
                try {
                    check_member(device_root, fs_path(it->relative));
                    if (it->existed) replace_file(it->previous, it->target);
                    else std::filesystem::remove(it->target);
                } catch (const std::exception&) {
                    recovered = false;
                }
            }
            if (!recovered) {
                staging.setAutoRemove(false);
                outcome.error = QStringLiteral("Restore failed. Recovery files were kept in %1. %2")
                    .arg(staging.path(), QString::fromUtf8(failure.what()));
            } else {
                outcome.error = QStringLiteral("Restore failed. The previous metadata was restored. %1")
                    .arg(QString::fromUtf8(failure.what()));
            }
            return outcome;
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
    } catch (const std::exception& error) {
        outcome.ok = false;
        outcome.error = QString::fromUtf8(error.what());
        return outcome;
    }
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
    try {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(snapshot_dir))
            check_member(snapshot_dir, entry.path().lexically_relative(snapshot_dir));
        std::filesystem::remove_all(snapshot_dir, remove_error);
    } catch (const std::exception& failure) {
        if (error) *error = QString::fromUtf8(failure.what());
        return false;
    }
    if (remove_error) {
        if (error) *error = QStringLiteral("The backup could not be deleted.");
        return false;
    }
    return true;
}

} // namespace deintunes::desktop::qt


