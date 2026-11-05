// SPDX-License-Identifier: MIT
#include "storage_report.hpp"
#include <QFileInfo>
#include <limits>
#include <system_error>

namespace deintunes::desktop::qt {
namespace {

QString path_text(const std::filesystem::path& value) {
#ifdef _WIN32
    return QString::fromStdWString(value.wstring());
#else
    return QString::fromStdString(value.string());
#endif
}

quint64 file_bytes(const std::filesystem::path& file) {
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error) return 0;
    const auto size = std::filesystem::file_size(file, error);
    return error ? 0 : static_cast<quint64>(size);
}

struct FolderSize {
    quint64 bytes = 0;
    int files = 0;
};

// The reference counts the data objects inside the shards (database_storage.py
// walks every mhii); the port counts the shard files they live in.
FolderSize sum_ithmb(const std::filesystem::path& directory) {
    FolderSize size;
    std::error_code error;
    if (!std::filesystem::is_directory(directory, error) || error) return size;
    std::filesystem::recursive_directory_iterator it(
        directory, std::filesystem::directory_options::skip_permission_denied, error);
    const std::filesystem::recursive_directory_iterator end;
    while (!error && it != end) {
        if (it->path().extension() == ".ithmb") {
            size.bytes += file_bytes(it->path());
            ++size.files;
        }
        it.increment(error);
    }
    return size;
}

// The 32-bit record range every database file shares with the photo shards
// (photo_image.cpp:122-127).
QString record_limit() {
    return format_storage_size(static_cast<quint64>(std::numeric_limits<std::uint32_t>::max()));
}

StorageEntry file_entry(const QString& label, const std::filesystem::path& file) {
    StorageEntry entry;
    entry.label = label;
    entry.bytes = file_bytes(file);
    entry.size = format_storage_size(entry.bytes);
    entry.limit = record_limit();
    entry.details = entry.bytes == 0 ? QStringLiteral("-") : path_text(file.filename());
    return entry;
}

// Artwork and photos: the database file plus the shards beside it. The port
// writes photo shards into Photos/Thumbs (photo_image.cpp:216).
void add_media_entries(DatabaseStorageReport& report, const std::filesystem::path& root) {
    struct Part {
        const char* label;
        std::filesystem::path database;
        std::filesystem::path shards;
    };
    const Part parts[] = {
        {"Artwork", root / "iPod_Control" / "Artwork" / "ArtworkDB", root / "iPod_Control" / "Artwork"},
        {"Photos", root / "iPod_Control" / "Photos" / "Photo Database", root / "iPod_Control" / "Photos"},
    };
    for (const auto& part : parts) {
        const auto database = file_bytes(part.database);
        const auto shards = sum_ithmb(part.shards);
        StorageEntry entry;
        entry.label = QString::fromLatin1(part.label);
        entry.bytes = database + shards.bytes;
        entry.size = format_storage_size(entry.bytes);
        entry.limit = record_limit();
        entry.details = QStringLiteral("%1 + %2 x .ithmb")
                            .arg(database > 0 ? path_text(part.database.filename()) : QStringLiteral("-"))
                            .arg(shards.files);
        report.entries.push_back(entry);
    }
}

} // namespace

QString format_storage_size(quint64 bytes) {
    // sync_executor.py:205-212.
    double value = static_cast<double>(bytes);
    const char* units[] = {"B", "KB", "MB", "GB"};
    for (const auto* unit : units) {
        if (value < 1024.0)
            return QString::number(value, 'f', 1) + QLatin1Char(' ') + QLatin1String(unit);
        value /= 1024.0;
    }
    return QString::number(value, 'f', 1) + QLatin1String(" TB");
}

DatabaseStorageReport analyze_database_storage(const std::filesystem::path& database_path) {
    DatabaseStorageReport report;
    if (database_path.empty()) {
        report.note = QStringLiteral("No database is open.");
        return report;
    }
    report.database = path_text(database_path);
    const auto itunes = database_path.parent_path();       // <root>/iPod_Control/iTunes
    const auto root = itunes.parent_path().parent_path();  // <root>
    report.root = path_text(root);

    // database_storage.py:308-323: classic devices keep one database file, an
    // SQLite-era device keeps the library in "iTunes Library.itlp".
    const auto sqlite_directory = itunes / "iTunes Library.itlp";
    const char* sqlite_order[] = {"Library.itdb",      "Locations.itdb", "Dynamic.itdb",
                                  "Extras.itdb",       "Genius.itdb",    "Locations.itdb.cbk"};
    std::error_code error;
    const bool sqlite = std::filesystem::is_directory(sqlite_directory, error) && !error;
    report.mode = sqlite ? QStringLiteral("sqlite") : QStringLiteral("classic");

    quint64 physical = 0;
    if (sqlite) {
        for (const auto* name : sqlite_order) {
            const auto entry = file_entry(QString::fromLatin1(name), sqlite_directory / name);
            physical += entry.bytes;
            report.entries.push_back(entry);
        }
    } else {
        const auto database = file_entry(QStringLiteral("iTunesDB"), itunes / "iTunesDB");
        physical += database.bytes;
        report.entries.push_back(database);
    }
    // iTunesCDB is the compressed companion; on SQLite devices it stays a
    // compatibility file only.
    const auto cdb = file_entry(QStringLiteral("iTunesCDB"), itunes / "iTunesCDB");
    if (cdb.bytes > 0) {
        physical += cdb.bytes;
        report.entries.push_back(cdb);
    }
    report.physical_bytes = physical;
    report.physical_size = format_storage_size(physical);

    add_media_entries(report, root);

    // Free space of the volume that carries the device.
    std::error_code space_error;
    const auto space = std::filesystem::space(root, space_error);
    if (space_error) {
        report.note = QStringLiteral("The free space of the volume could not be read.");
    } else {
        report.free_bytes = static_cast<quint64>(space.available);
        report.capacity_bytes = static_cast<quint64>(space.capacity);
        report.free_size = format_storage_size(report.free_bytes);
        report.capacity_size = format_storage_size(report.capacity_bytes);
    }
    return report;
}

} // namespace deintunes::desktop::qt

