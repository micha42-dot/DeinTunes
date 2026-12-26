// SPDX-License-Identifier: MIT
#include "library_sync.hpp"
#include "library_sync_exec.hpp"
#include "deintunes/ipod/device_write.hpp"
#include "deintunes/ipod/media_transfer.hpp"
#include <QDir>
#include <QFileInfo>
#include <system_error>
#include <utility>
#include <variant>

namespace deintunes::desktop::qt {
namespace {

using ipod::DatabaseContent;
using ipod::MediaRecord;
using ipod::RecordIndex;

// MHOD types of the fields the matcher reads (desktop_library.cpp:65).
constexpr std::uint32_t k_mhod_title = 1, k_mhod_location = 2, k_mhod_album = 3,
                       k_mhod_artist = 4, k_mhod_genre = 5;

std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}

QString q_text(const std::string& value) {
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

std::uint64_t number(const DatabaseContent& database, const RecordIndex& record,
                     std::string_view name) {
    const auto value = database.field(record, name);
    if (!value) return 0;
    if (const auto* unsigned_value = std::get_if<std::uint64_t>(&*value)) return *unsigned_value;
    if (const auto* signed_value = std::get_if<std::int64_t>(&*value))
        return *signed_value < 0 ? 0 : static_cast<std::uint64_t>(*signed_value);
    if (const auto* real = std::get_if<float>(&*value))
        return *real <= 0.0f ? 0 : static_cast<std::uint64_t>(*real);
    return 0; // a range field carries no number
}

// Last definition wins, exactly like the track projection of the core.
std::string text_of(const MediaRecord& record, std::uint32_t type) {
    std::string result;
    for (const auto& object : record.metadata)
        if (object.type && *object.type == type && object.text) result = *object.text;
    return result;
}

int as_int(std::uint64_t value) {
    return value > 0x7fffffffULL ? 0x7fffffff : static_cast<int>(value);
}

} // namespace

std::optional<PcTagFacts> read_media_tags_facts(const QString& file) {
    PcTagFacts facts;
    try {
        // read_media_tags rejects malformed files instead of guessing.
        const auto tags = ipod::read_media_tags(fs_path(file));
        facts.mediaType = static_cast<std::uint32_t>(library_sync_media_kind(file, tags));
        facts.title = q_text(tags.title);
        facts.artist = q_text(tags.artist);
        facts.album = q_text(tags.album);
        facts.genre = q_text(tags.genre);
        facts.year = as_int(tags.year);
        facts.trackNumber = as_int(tags.track_number);
        facts.discNumber = as_int(tags.disc_number);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    return facts;
}

std::vector<PcTrackFacts> read_pc_track_facts(const QStringList& files, QStringList& unreadable,
                                              const PcTagReader& reader, std::stop_token stop) {
    unreadable.clear();
    std::vector<PcTrackFacts> tracks;
    tracks.reserve(static_cast<std::size_t>(files.size()));
    const auto& read = reader ? reader : PcTagReader(read_media_tags_facts);
    for (const auto& file : files) {
        if (stop.stop_requested()) break;
        std::error_code error;
        const auto path = fs_path(file);
        const auto size = std::filesystem::file_size(path, error);
        if (error) {
            unreadable << file;
            continue;
        }
        const auto tags = read(file);
        if (!tags) {
            unreadable << file;
            continue;
        }
        PcTrackFacts facts;
        facts.path = file;
        facts.title = tags->title;
        facts.artist = tags->artist;
        facts.album = tags->album;
        facts.genre = tags->genre;
        facts.year = tags->year;
        facts.trackNumber = tags->trackNumber;
        facts.discNumber = tags->discNumber;
        facts.durationMs = tags->durationMs;
        facts.mediaType = tags->mediaType;
        facts.bytes = static_cast<quint64>(size);
        tracks.push_back(std::move(facts));
    }
    return tracks;
}

std::vector<DeviceTrackFacts> read_device_library_tracks(const DatabaseContent& database) {
    std::vector<DeviceTrackFacts> rows;
    rows.reserve(database.tracks.size());
    for (const auto& record : database.tracks) {
        DeviceTrackFacts row;
        row.trackId = static_cast<std::uint32_t>(number(database, record.chunk, "track_id"));
        // media_type 1 is audio; a record without the field counts as music, like
        // the reference's `int(track.get("media_type", 1))`.
        const auto media_type = number(database, record.chunk, "media_type");
        row.mediaType = static_cast<std::uint32_t>(media_type == 0 ? 1 : media_type);
        row.title = q_text(text_of(record, k_mhod_title));
        row.artist = q_text(text_of(record, k_mhod_artist));
        row.album = q_text(text_of(record, k_mhod_album));
        row.genre = q_text(text_of(record, k_mhod_genre));
        row.location = q_text(text_of(record, k_mhod_location));
        row.year = as_int(number(database, record.chunk, "year"));
        row.trackNumber = as_int(number(database, record.chunk, "track_number"));
        row.discNumber = as_int(number(database, record.chunk, "disc_number"));
        row.durationMs = static_cast<qint64>(number(database, record.chunk, "length"));
        row.bytes = number(database, record.chunk, "size");
        rows.push_back(std::move(row));
    }
    return rows;
}
QString device_policy_key(const std::filesystem::path& device_root, QString& error) {
    error.clear();
    std::string guid, serial;
    try {
        const auto info = ipod::inspect_device(device_root);
        guid = info.identity.firewire_guid_hex;
        serial = info.identity.serial_number;
    } catch (const std::exception&) {
        // A device without readable identity keeps the manual management; the
        // mount point is still a usable (weaker) key, see below.
    }
    // The mount point stands in for the reference's volume identity.
    QString volume;
    if (!device_root.empty()) {
#ifdef _WIN32
        volume = QDir::toNativeSeparators(QString::fromStdWString(device_root.wstring()));
#else
        volume = QDir::toNativeSeparators(QString::fromStdString(device_root.string()));
#endif
    }
    return policy_device_key(q_text(guid), q_text(serial), volume, error);
}

QString sync_policy_database_path(const QString& settings_directory) {
    if (settings_directory.isEmpty()) return QString{};
    return QDir(settings_directory).filePath(QStringLiteral("sync-policies.sqlite3"));
}

LibrarySyncOutcome build_library_sync(const LibrarySyncRequest& request,
                                      const ipod::DatabaseContent& database,
                                      const SessionInventory& session, std::stop_token stop) {
    LibrarySyncOutcome outcome;
    if (request.policy.music == SyncMode::manual) {
        // A manual policy plans nothing (sync_policy.py:169); the preview still
        // reports the device rows it looked at.
        outcome.deviceRows = database.tracks.size();
        bind_review(outcome.review, request.devicePath, request.deviceKey, request.generation);
        return outcome;
    }
    if (request.policy.folders.empty()) {
        outcome.error = QStringLiteral(
            "Für dieses Gerät sind keine Musikordner hinterlegt. Erst „Musikordner "
            "festlegen…“ ausführen, dann die Vorschau erneut öffnen.");
        return outcome;
    }
    // The inventory: every file for a mirror, only the additions for a session.
    AudioInventory inventory;
    QString error;
    if (request.policy.music == SyncMode::session) {
        if (!session.additions(request.policy.folders, false, inventory, error)) {
            outcome.error = error;
            return outcome;
        }
    } else if (!scan_audio(request.policy.folders, false, inventory, error)) {
        outcome.error = error;
        return outcome;
    }
    outcome.files = inventory.size();
    if (stop.stop_requested()) {
        outcome.error = QStringLiteral("Die Vorschau wurde abgebrochen.");
        return outcome;
    }
    const auto pc = read_pc_track_facts(inventory.files, outcome.unreadable, request.reader, stop);
    const auto device = read_device_library_tracks(database);
    outcome.deviceRows = device.size();
    auto review = build_library_review(pc, device, request.policy.music, request.minimumScore);
    if (request.policy.music == SyncMode::session)
        review = scope_review(std::move(review), request.policy.music, inventory.keys);
    bind_review(review, request.devicePath, request.deviceKey, request.generation);
    outcome.review = std::move(review);
    return outcome;
}

} // namespace deintunes::desktop::qt

