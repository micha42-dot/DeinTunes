// SPDX-License-Identifier: MIT
// Device backups: a snapshot copies the database files, writes its manifest and
// appears in the list; a device without a database is refused instead of writing
// an empty backup (backupBrowser.py, backup_manager.py).
#include "backup_store.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>
#include <stdexcept>
#include <string>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void write_file(const QString& path, int bytes) {
    require(QDir().mkpath(QFileInfo(path).absolutePath()), "cannot create " + path.toStdString());
    QFile file(path);
    require(file.open(QIODevice::WriteOnly), "cannot write " + path.toStdString());
    file.write(QByteArray(bytes, 'x'));
    file.close();
}

QByteArray contents(const QString& path) {
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "cannot read " + path.toStdString());
    return file.readAll();
}

void write_manifest(const QString& directory, const QJsonObject& manifest) {
    QFile file(directory + "/snapshot.json");
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "cannot write test manifest");
    file.write(QJsonDocument(manifest).toJson());
}

void checks() {
    const auto base = QDir::tempPath() + "/deintunes-backup-store";
    QDir(base).removeRecursively();
    QDir().mkpath(base);
    const auto device = base + "/device";
    write_file(device + "/iPod_Control/iTunes/iTunesDB", 1000);
    write_file(device + "/iPod_Control/Artwork/ArtworkDB", 10);
    write_file(device + "/iPod_Control/Photos/Photo Database", 5);
    require(QDir().mkpath(device + "/iPod_Control/Device"), "cannot create the device identity folder");
    {
        QFile identity(device + "/iPod_Control/Device/SysInfo");
        require(identity.open(QIODevice::WriteOnly), "cannot write the device identity");
        identity.write("FirewireGuid: 0011223344556677\n");
    }
    const std::filesystem::path backups = (base + "/backups").toStdString();

    // ── A snapshot copies the three database files and writes its manifest. ──
    const auto created = create_device_backup(device.toStdString(), backups, "iPod nano");
    require(created.ok, "the backup was refused: " + created.error.toStdString());
    require(created.snapshot.files == 3, "the backup does not report three files");
    require(created.snapshot.bytes == 1015, "the backup size is wrong");
    require(created.snapshot.size == "1015.0 B", "the backup size text is wrong");
    require(created.snapshot.label == "iPod nano", "the backup label is wrong");
    QString copied = created.snapshot.directory + "/iPod_Control/iTunes/iTunesDB";
    require(QFileInfo::exists(copied) && QFileInfo(copied).size() == 1000,
            "the database was not copied with its size");
    require(QFileInfo::exists(created.snapshot.directory + "/iPod_Control/Artwork/ArtworkDB"),
            "the artwork database was not copied");
    require(QFileInfo::exists(created.snapshot.directory + "/snapshot.json"), "the manifest is missing");
    const auto manifest = QJsonDocument::fromJson(contents(created.snapshot.directory + "/snapshot.json")).object();
    require(manifest.value("version").toInt() == 2 &&
            manifest.value("device_identity").toString() == "guid:0011223344556677" &&
            manifest.value("files").toArray().at(0).toObject().value("sha256").toString().size() == 64,
            "New backups need a file integrity manifest");
    // The device itself stays untouched.
    require(QFileInfo(device + "/iPod_Control/iTunes/iTunesDB").size() == 1000,
            "the source file changed");

    // ── The list finds the snapshot, newest first. ──
    const auto listed = list_device_backups(backups);
    require(listed.size() == 1, "the snapshot list does not contain the backup");
    require(listed[0].label == "iPod nano" && listed[0].files == 3, "the listed snapshot is wrong");
    require(listed[0].created == created.snapshot.created, "the listed timestamp is wrong");

    // ── A directory without a manifest is not a backup. ──
    require(QDir().mkpath(base + "/backups/iPodnano/not-a-backup"), "cannot create the stray directory");
    require(list_device_backups(backups).size() == 1, "a directory without a manifest was listed");

    // ── A missing device and a device without a database are refused. ──
    const auto no_device = create_device_backup({}, backups, "iPod");
    require(!no_device.ok && !no_device.error.isEmpty(), "an empty device path was accepted");
    QDir().mkpath(base + "/empty/iPod_Control/iTunes");
    const auto no_database = create_device_backup((base + "/empty").toStdString(), backups, "iPod");
    require(!no_database.ok, "a device without a database was accepted");
    require(QDir(base + "/backups/iPod").entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty(),
            "a refused backup left a directory behind");

    // ── An unknown backup root lists nothing instead of throwing. ──
    require(list_device_backups((base + "/missing").toStdString()).isEmpty(),
            "a missing backup root reported entries");

    // ── A restore puts the backed-up files back. ──
    write_file(device + "/iPod_Control/iTunes/iTunesDB", 7);
    write_file(device + "/iPod_Control/Artwork/ArtworkDB", 8);
    write_file(device + "/iPod_Control/Photos/Photo Database", 9);
    const auto unchanged = [&] {
        require(contents(device + "/iPod_Control/iTunes/iTunesDB") == QByteArray(7, 'x') &&
                contents(device + "/iPod_Control/Artwork/ArtworkDB") == QByteArray(8, 'x') &&
                contents(device + "/iPod_Control/Photos/Photo Database") == QByteArray(9, 'x'),
                "A failed restore changed existing device metadata");
    };
    const auto photo = created.snapshot.directory + "/iPod_Control/Photos/Photo Database";
    require(QFile::rename(photo, photo + ".saved"), "cannot hide a later backup file");
    require(!restore_device_backup(device.toStdString(), backups, created.snapshot.id).ok,
            "A missing later backup file was accepted");
    unchanged();
    require(QFile::rename(photo + ".saved", photo), "cannot restore the backup fixture");
    {
        QFile file(photo);
        require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "cannot corrupt the backup fixture");
        file.write(QByteArray(5, 'z'));
    }
    require(!restore_device_backup(device.toStdString(), backups, created.snapshot.id).ok,
            "Same-size corruption passed the SHA-256 check");
    unchanged();
    write_file(photo, 5);
    auto invalid_manifest = manifest;
    auto entries = manifest.value("files").toArray();
    entries.append(entries.first());
    invalid_manifest.insert("files", entries);
    write_manifest(created.snapshot.directory, invalid_manifest);
    require(!restore_device_backup(device.toStdString(), backups, created.snapshot.id).ok,
            "A duplicate manifest target was accepted");
    unchanged();
    write_manifest(created.snapshot.directory, manifest);
#ifdef _WIN32
    {
        const auto locked_file = (device + "/iPod_Control/Artwork/ArtworkDB").toStdWString();
        HANDLE handle = CreateFileW(locked_file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                     OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        require(handle != INVALID_HANDLE_VALUE, "cannot lock the later restore target");
        const auto failed = restore_device_backup(device.toStdString(), backups, created.snapshot.id);
        CloseHandle(handle);
        require(!failed.ok && failed.error.contains("previous metadata was restored"),
                "A later replacement failure did not roll back the earlier replacement");
        unchanged();
    }
#endif
    {
        std::filesystem::create_directory(std::filesystem::path(device.toStdString()) /
                                          "iPod_Control" / ".deintunes-writer-lock");
        const auto blocked = restore_device_backup(device.toStdString(), backups, created.snapshot.id);
        require(!blocked.ok, "A restore ignored a running device writer");
        require(!create_device_backup(device.toStdString(), backups, "Concurrent").ok,
                "A backup ignored a running device writer");
        std::filesystem::remove(std::filesystem::path(device.toStdString()) /
                                "iPod_Control" / ".deintunes-writer-lock");
        unchanged();
    }
    require(QFileInfo(device + "/iPod_Control/iTunes/iTunesDB").size() == 7,
            "the device file was not changed for the restore test");
    const auto restored = restore_device_backup(device.toStdString(), backups, created.snapshot.id);
    require(restored.ok, "the restore was refused: " + restored.error.toStdString());
    require(QFileInfo(device + "/iPod_Control/iTunes/iTunesDB").size() == 1000,
            "the database was not restored");
    require(QFileInfo(device + "/iPod_Control/Artwork/ArtworkDB").size() == 10,
            "the artwork database was not restored");
    // Existing manifests remain readable, including timestamp-only IDs.
    auto legacy = manifest;
    legacy.insert("version", 1);
    entries = legacy.value("files").toArray();
    for (int at = 0; at < entries.size(); ++at) {
        auto file = entries[at].toObject();
        file.remove("sha256");
        entries[at] = file;
    }
    legacy.insert("files", entries);
    write_manifest(created.snapshot.directory, legacy);
    const auto timestamp = QFileInfo(created.snapshot.directory).fileName();
    require(restore_device_backup(device.toStdString(), backups, timestamp).ok,
            "An unambiguous legacy backup was refused");
    write_manifest(created.snapshot.directory, manifest);
    // Identical timestamps from different devices must identify distinct backups.
    const auto other_directory = base + "/backups/OtherDevice/" + timestamp;
    QDir().mkpath(other_directory);
    write_manifest(other_directory, manifest);
    require(!restore_device_backup(device.toStdString(), backups, timestamp).ok &&
            !delete_device_backup(backups, timestamp),
            "An ambiguous timestamp selected an arbitrary device backup");
    const auto distinct = list_device_backups(backups);
    require(distinct.size() == 2 && distinct[0].id != distinct[1].id,
            "Backups from different devices have ambiguous identifiers");
    require(delete_device_backup(backups, "OtherDevice/" + timestamp),
            "A qualified backup identifier was refused");
    // A stored hardware identity binds a new snapshot to its original iPod.
    auto other_device = manifest;
    other_device.insert("device_identity", "guid:8877665544332211");
    write_manifest(created.snapshot.directory, other_device);
    require(!restore_device_backup(device.toStdString(), backups, created.snapshot.id).ok,
            "A backup from another device was accepted");
    write_manifest(created.snapshot.directory, manifest);
    {
        const auto other_root = base + "/other-ipod";
        write_file(other_root + "/iPod_Control/iTunes/iTunesDB", 11);
        require(QDir().mkpath(other_root + "/iPod_Control/Device"), "cannot create the other device identity folder");
        {
            QFile identity(other_root + "/iPod_Control/Device/SysInfo");
            require(identity.open(QIODevice::WriteOnly), "cannot write the other device identity");
            identity.write("FirewireGuid: 8877665544332211\n");
        }
        const auto other_backup = create_device_backup(other_root.toStdString(), backups, "iPod nano");
        require(other_backup.ok &&
                QFileInfo(other_backup.snapshot.directory).absolutePath() !=
                    QFileInfo(created.snapshot.directory).absolutePath(),
                "Two iPods with the same name share a backup retention directory");
        require(!restore_device_backup(other_root.toStdString(), backups, created.snapshot.id).ok &&
                contents(other_root + "/iPod_Control/iTunes/iTunesDB") == QByteArray(11, 'x'),
                "A backup from the other iPod overwrote this device");
        require(delete_device_backup(backups, other_backup.snapshot.id),
                "The other device backup could not be deleted by its own ID");
        require(QFileInfo::exists(created.snapshot.directory), "Deleting the other backup deleted this device's backup");
    }

    // ── An unknown snapshot and a path that escapes the tree are refused. ──
    const auto missing = restore_device_backup(device.toStdString(), backups, "2000-01-01_00-00-00");
    require(!missing.ok && !missing.error.isEmpty(), "a missing snapshot was restored");
    const auto escape = restore_device_backup(device.toStdString(), backups, "../escape");
    require(!escape.ok, "a path outside the backup tree was restored");
    QString delete_error;
    require(!delete_device_backup(backups, "../escape", &delete_error) && !delete_error.isEmpty(),
            "a path outside the backup tree was deleted");

    // ── Deleting the snapshot removes its directory and the list entry. ──
    require(delete_device_backup(backups, created.snapshot.id, &delete_error),
            "the backup was not deleted: " + delete_error.toStdString());
    require(list_device_backups(backups).isEmpty(), "a deleted backup still appears in the list");
    require(!QFileInfo::exists(created.snapshot.directory), "the backup directory survived the delete");
    require(!delete_device_backup(backups, created.snapshot.id, &delete_error),
            "a deleted backup was deleted twice");

    QDir(base).removeRecursively();
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated device backups: snapshot, manifest, list, restore, delete, refusals\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
