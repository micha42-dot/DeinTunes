// SPDX-License-Identifier: MIT
// Device backups: a snapshot copies the database files, writes its manifest and
// appears in the list; a device without a database is refused instead of writing
// an empty backup (backupBrowser.py, backup_manager.py).
#include "backup_store.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <iostream>
#include <stdexcept>
#include <string>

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

void checks() {
    const auto base = QDir::tempPath() + "/deintunes-backup-store";
    QDir(base).removeRecursively();
    QDir().mkpath(base);
    const auto device = base + "/device";
    write_file(device + "/iPod_Control/iTunes/iTunesDB", 1000);
    write_file(device + "/iPod_Control/Artwork/ArtworkDB", 10);
    write_file(device + "/iPod_Control/Photos/Photo Database", 5);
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

    QDir(base).removeRecursively();
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated device backups: snapshot, manifest, list, refusals\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
