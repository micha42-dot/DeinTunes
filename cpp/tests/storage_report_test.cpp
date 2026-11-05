// SPDX-License-Identifier: MIT
// Storage report: real file sizes below an iPod root, the SQLite variant and the
// byte formatting of the reference (sync_executor.py:205-212).
#include "storage_report.hpp"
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
    require(file.size() == bytes, "wrong size for " + path.toStdString());
}

const StorageEntry* find(const DatabaseStorageReport& report, const QString& label) {
    for (const auto& entry : report.entries)
        if (entry.label == label) return &entry;
    return nullptr;
}

void checks() {
    // ── Formatting: 1024 steps, one decimal (sync_executor.py:205-212). ──
    require(format_storage_size(0) == "0.0 B", "0 bytes formatted wrong");
    require(format_storage_size(1023) == "1023.0 B", "1023 bytes formatted wrong");
    require(format_storage_size(1024) == "1.0 KB", "1024 bytes formatted wrong");
    require(format_storage_size(1536) == "1.5 KB", "1536 bytes formatted wrong");
    require(format_storage_size(5ULL << 30) == "5.0 GB", "5 GiB formatted wrong");
    require(format_storage_size(2ULL << 40) == "2.0 TB", "2 TiB formatted wrong");

    const auto base = QDir::tempPath() + "/deintunes-storage-report";
    QDir(base).removeRecursively();
    const auto root = base + "/IPOD";
    const auto database = root + "/iPod_Control/iTunes/iTunesDB";
    write_file(database, 1000);
    write_file(root + "/iPod_Control/Artwork/ArtworkDB", 10);
    write_file(root + "/iPod_Control/Artwork/F00/F1055_1.ithmb", 200);
    write_file(root + "/iPod_Control/Photos/Photo Database", 5);
    write_file(root + "/iPod_Control/Photos/Thumbs/F1055_1.ithmb", 300);
    // A file that is not a shard must not be counted.
    write_file(root + "/iPod_Control/Photos/Thumbs/readme.txt", 4000);

    // ── Classic device: one database file plus the media folders. ──
    const auto report = analyze_database_storage(QDir(database).absolutePath().toStdString());
    require(report.mode == "classic", "a classic database was not recognised");
    require(report.physical_bytes == 1000, "the database size is wrong");
    require(report.physical_size == "1000.0 B", "the database size text is wrong");
    const auto* artwork = find(report, "Artwork");
    require(artwork && artwork->bytes == 210, "the artwork size is wrong");
    require(artwork->details == "ArtworkDB + 1 x .ithmb", "the artwork details are wrong");
    const auto* photos = find(report, "Photos");
    require(photos && photos->bytes == 305, "the photo size is wrong");
    require(photos->details == "Photo Database + 1 x .ithmb", "the photo details are wrong");
    require(photos->limit == "4.0 GB", "the record limit is wrong");
    require(report.capacity_bytes > 0 && report.free_bytes > 0, "the volume sizes were not read");
    require(!report.free_size.isEmpty(), "the free space text is empty");

    // ── A missing component reports zero instead of an invented size. ──
    QDir(root + "/iPod_Control/Artwork").removeRecursively();
    const auto without_artwork = analyze_database_storage(QDir(database).absolutePath().toStdString());
    const auto* none = find(without_artwork, "Artwork");
    require(none && none->bytes == 0 && none->details == "- + 0 x .ithmb",
            "a missing artwork folder was not reported as empty");

    // ── SQLite device: the .itdb files replace the classic database. ──
    const auto sqlite_root = base + "/NANO";
    const auto sqlite = sqlite_root + "/iPod_Control/iTunes/iTunes Library.itlp";
    write_file(sqlite + "/Library.itdb", 500);
    write_file(sqlite + "/Locations.itdb", 100);
    const auto nano = analyze_database_storage(
        QDir(sqlite_root + "/iPod_Control/iTunes/iTunesDB").absolutePath().toStdString());
    require(nano.mode == "sqlite", "an SQLite device was not recognised");
    require(nano.physical_bytes == 600, "the SQLite database sizes are wrong");
    require(nano.entries.size() >= 6, "the SQLite components are missing");
    const auto* library = find(nano, "Library.itdb");
    require(library && library->bytes == 500, "Library.itdb was not reported");

    // ── No database: an explicit note instead of a silent zero. ──
    const auto empty = analyze_database_storage({});
    require(empty.entries.isEmpty() && !empty.note.isEmpty(), "a closed database was not reported");

    QDir(base).removeRecursively();
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated the storage report: formatting, classic and SQLite devices, "
                     "missing components\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
