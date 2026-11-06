// SPDX-License-Identifier: MIT
// Metadata backups and the deferred restore (application/library_backup.py).
#include "library_backup.hpp"
#include <QCoreApplication>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

std::filesystem::path fs_path_of(const QString& text) {
    return std::filesystem::path(text.toStdWString());
}

void write_text(const std::filesystem::path& path, const std::string& contents) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    stream << contents;
    require(stream.good(), "could not write " + path.string());
}

void make_database(const std::filesystem::path& path, int marker) {
    const auto name = QStringLiteral("library-backup-write");
    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        database.setDatabaseName(QString::fromStdWString(path.wstring()));
        require(database.open(), "could not create the test database");
        QSqlQuery query(database);
        require(query.exec(QStringLiteral("CREATE TABLE marker (value INTEGER)")),
                "could not create the marker table");
        require(query.exec(QStringLiteral("INSERT INTO marker VALUES (%1)").arg(marker)),
                "could not write the marker");
        database.close();
    }
    QSqlDatabase::removeDatabase(name);
}

int read_marker(const std::filesystem::path& path) {
    const auto name = QStringLiteral("library-backup-read");
    int value = -1;
    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        database.setDatabaseName(QString::fromStdWString(path.wstring()));
        if (database.open()) {
            QSqlQuery query(database);
            if (query.exec(QStringLiteral("SELECT value FROM marker")) && query.next())
                value = query.value(0).toInt();
            database.close();
        }
    }
    QSqlDatabase::removeDatabase(name);
    return value;
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QTemporaryDir temporary;
    require(temporary.isValid(), "no temporary directory");
    const auto root = fs_path_of(temporary.path());
    const auto settings = root / "settings";
    const auto library = root / "data";
    std::filesystem::create_directories(settings);
    std::filesystem::create_directories(library);
    try {
        write_text(settings / "settings.json", "{\"language\":\"de\"}");
        make_database(library / "playlists.sqlite3", 7);

        // The metadata set is the reference's files plus the PC index.
        require(library_metadata_files(settings, library).size() == 5, "five metadata files");
        require(library_backup_root(settings) == settings / "backups" / "library",
                "the backup root sits below the settings directory");

        const auto created = create_library_backup(settings, library);
        require(created.ok, "backup failed: " + created.error.toStdString());
        require(created.snapshot.files == 2, "only the files that exist are backed up");
        require(created.snapshot.bytes > 0, "the backup has a size");
        require(!created.snapshot.size.isEmpty(), "the backup size is readable");
        const auto snapshot_directory = fs_path_of(created.snapshot.directory);
        require(std::filesystem::exists(snapshot_directory / "manifest.json"),
                "the manifest was written");
        // The SQLite copy is a database of its own, not a byte copy of a log.
        require(read_marker(snapshot_directory / "playlists.sqlite3") == 7,
                "the SQLite snapshot is readable");

        // A second backup within the same second gets its own directory.
        const auto second = create_library_backup(settings, library);
        require(second.ok, "second backup failed: " + second.error.toStdString());
        require(second.snapshot.id != created.snapshot.id, "backups do not share a directory");
        require(list_library_backups(library_backup_root(settings)).size() == 2,
                "two backups are listed");
        require(second.snapshot.id > created.snapshot.id, "the list orders by age");

        std::cout << "backup ok: " << created.snapshot.files << " files, "
                  << created.snapshot.size.toStdString() << "\n";

        // A scheduled restore only writes a marker; nothing is replaced while the
        // databases of the running window are open.
        QString error;
        require(!schedule_library_restore(library_backup_root(settings), QStringLiteral("../escape"),
                                          &error),
                "path-like ids are refused");
        require(!schedule_library_restore(library_backup_root(settings),
                                          QStringLiteral("1999-01-01_00-00-00"), &error),
                "unknown ids are refused");
        require(!has_pending_library_restore(library_backup_root(settings)),
                "a refused schedule leaves no marker");
        require(schedule_library_restore(library_backup_root(settings), created.snapshot.id, &error),
                "schedule failed: " + error.toStdString());
        require(has_pending_library_restore(library_backup_root(settings)), "the marker exists");

        // The next start replaces the database that was clobbered in the meantime.
        write_text(library / "playlists.sqlite3", "broken");
        require(read_marker(library / "playlists.sqlite3") == -1, "the database is broken");
        require(apply_pending_library_restore(library_backup_root(settings), settings, library,
                                              &error),
                "restore failed: " + error.toStdString());
        require(read_marker(library / "playlists.sqlite3") == 7, "the database was restored");
        require(!has_pending_library_restore(library_backup_root(settings)), "the marker is gone");
        require(!apply_pending_library_restore(library_backup_root(settings), settings, library,
                                              &error),
                "a second start has nothing left to do");

        // A marker that can never be honoured is dropped and reported: otherwise it
        // would keep the backup dialog's apply button disabled forever.
        {
            const auto marker = library_backup_root(settings) / ".pending-restore.json";
            write_text(marker, R"({"id":"../escape"})");
            require(has_pending_library_restore(library_backup_root(settings)),
                    "the planted marker exists");
            require(!apply_pending_library_restore(library_backup_root(settings), settings,
                                                   library, &error),
                    "an invalid id must not be applied");
            require(error.contains(QStringLiteral("invalid")),
                    "the refusal must name the cause: " + error.toStdString());
            require(!has_pending_library_restore(library_backup_root(settings)),
                    "an impossible marker is dropped");
            // A marker naming a snapshot that is gone is dropped as well.
            write_text(marker, R"({"id":"1999-01-01_00-00-00"})");
            require(!apply_pending_library_restore(library_backup_root(settings), settings,
                                                   library, &error),
                    "a missing snapshot must not be applied");
            require(error.contains(QStringLiteral("unreadable")),
                    "the refusal must name the cause: " + error.toStdString());
            require(!has_pending_library_restore(library_backup_root(settings)),
                    "a marker without a backup is dropped");
        }
        std::cout << "restore refusals ok\n";
        std::cout << "restore ok\n";
    } catch (const std::exception& failure) {
        std::cerr << "library-backup: " << failure.what() << "\n";
        return 1;
    }
    return 0;
}

