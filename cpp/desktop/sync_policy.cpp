// SPDX-License-Identifier: MIT
#include "sync_policy.hpp"
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonObject>
#include <QJsonValue>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>
#include <algorithm>
#include <filesystem>

namespace deintunes::desktop::qt {
namespace {

// media_folders.py:75-76 — absolute path, resolved when it exists.
QString normalized_folder(const QString& directory) {
    const QFileInfo info(directory);
    const auto canonical = info.canonicalFilePath();
    if (!canonical.isEmpty()) return QDir::cleanPath(canonical);
    return QDir::cleanPath(info.absoluteFilePath());
}

// The reference folds the case on Windows (os.path.normcase) and nowhere else.
QString fold_case(QString value) {
#ifdef Q_OS_WIN
    value = value.toCaseFolded();
#endif
    return value;
}

// media_folders.py:_MEDIA_ALIASES — every accepted spelling maps to one bucket.
const QHash<QString, QString>& media_aliases() {
    static const QHash<QString, QString> aliases = {
        {QStringLiteral("audio"), QStringLiteral("music")},
        {QStringLiteral("track"), QStringLiteral("music")},
        {QStringLiteral("tracks"), QStringLiteral("music")},
        {QStringLiteral("song"), QStringLiteral("music")},
        {QStringLiteral("songs"), QStringLiteral("music")},
        {QStringLiteral("music"), QStringLiteral("music")},
        {QStringLiteral("movie"), QStringLiteral("video")},
        {QStringLiteral("movies"), QStringLiteral("video")},
        {QStringLiteral("video"), QStringLiteral("video")},
        {QStringLiteral("videos"), QStringLiteral("video")},
        {QStringLiteral("image"), QStringLiteral("photo")},
        {QStringLiteral("images"), QStringLiteral("photo")},
        {QStringLiteral("photo"), QStringLiteral("photo")},
        {QStringLiteral("photos"), QStringLiteral("photo")},
        {QStringLiteral("picture"), QStringLiteral("photo")},
        {QStringLiteral("pictures"), QStringLiteral("photo")},
        {QStringLiteral("playlist"), QStringLiteral("playlists")},
        {QStringLiteral("playlists"), QStringLiteral("playlists")},
        {QStringLiteral("playlist_file"), QStringLiteral("playlists")},
        {QStringLiteral("playlist_files"), QStringLiteral("playlists")},
    };
    return aliases;
}

// media_folders.py:_coerce_bool — a string token is understood, anything else
// keeps the default.
bool coerce_bool(const QJsonValue& value, bool fallback) {
    if (value.isBool()) return value.toBool();
    if (value.isString()) {
        const auto token = value.toString().trimmed().toCaseFolded();
        if (token == QLatin1String("1") || token == QLatin1String("true") ||
            token == QLatin1String("yes") || token == QLatin1String("on"))
            return true;
        if (token == QLatin1String("0") || token == QLatin1String("false") ||
            token == QLatin1String("no") || token == QLatin1String("off"))
            return false;
    }
    return fallback;
}

// media_folders.py:_coerce_entry — one stored value becomes a folder entry.
std::optional<MediaFolderEntry> coerce_entry(const QJsonValue& value) {
    MediaFolderEntry entry;
    if (value.isObject()) {
        const auto object = value.toObject();
        QString directory = object.value(QStringLiteral("directory")).toString();
        if (directory.isEmpty()) directory = object.value(QStringLiteral("path")).toString();
        if (directory.isEmpty()) directory = object.value(QStringLiteral("folder")).toString();
        if (directory.isEmpty()) directory = object.value(QStringLiteral("root")).toString();
        entry.directory = directory;
        entry.recurse = coerce_bool(object.value(QStringLiteral("recurse")), true);
        QJsonValue media;
        for (const auto& key : {QStringLiteral("media_types"), QStringLiteral("media_allowlist"),
                                QStringLiteral("media")}) {
            if (object.contains(key)) {
                media = object.value(key);
                break;
            }
        }
        if (media.isUndefined() || media.isNull()) {
            entry.mediaTypes = media_type_order();
        } else if (media.isString()) {
            entry.mediaTypes = normalize_media_types(media.toString());
        } else if (media.isArray()) {
            QStringList values;
            for (const auto& item : media.toArray()) values << item.toString();
            entry.mediaTypes = normalize_media_types(values);
        } else {
            entry.mediaTypes = media_type_order();
        }
    } else if (value.isString()) {
        // An old settings file stores a plain list of folder paths.
        entry.directory = value.toString();
        entry.recurse = true;
        entry.mediaTypes = media_type_order();
    } else {
        return std::nullopt;
    }
    entry.directory = entry.directory.trimmed();
    if (entry.directory.isEmpty()) return std::nullopt;
    return entry;
}

QString mode_text(PodcastMode mode) {
    switch (mode) {
    case PodcastMode::manual: return QStringLiteral("manual");
    case PodcastMode::mirror: return QStringLiteral("mirror");
    case PodcastMode::session: return QStringLiteral("session");
    case PodcastMode::rules: return QStringLiteral("rules");
    }
    return QStringLiteral("manual");
}

QString baseline_key(const QString& directory, bool recurse) {
    return folder_key(directory) + (recurse ? QStringLiteral("|1") : QStringLiteral("|0"));
}

} // namespace

QString sync_mode_name(SyncMode mode) {
    switch (mode) {
    case SyncMode::manual: return QStringLiteral("manual");
    case SyncMode::mirror: return QStringLiteral("mirror");
    case SyncMode::session: return QStringLiteral("session");
    }
    return QStringLiteral("manual");
}

std::optional<SyncMode> parse_sync_mode(const QString& name) {
    const auto token = name.trimmed().toCaseFolded();
    if (token == QLatin1String("manual")) return SyncMode::manual;
    if (token == QLatin1String("mirror")) return SyncMode::mirror;
    if (token == QLatin1String("session")) return SyncMode::session;
    return std::nullopt;
}

QString podcast_mode_name(PodcastMode mode) { return mode_text(mode); }

std::optional<PodcastMode> parse_podcast_mode(const QString& name) {
    const auto token = name.trimmed().toCaseFolded();
    if (token == QLatin1String("manual")) return PodcastMode::manual;
    if (token == QLatin1String("mirror")) return PodcastMode::mirror;
    if (token == QLatin1String("session")) return PodcastMode::session;
    if (token == QLatin1String("rules")) return PodcastMode::rules;
    return std::nullopt;
}

QStringList media_type_order() {
    // media_folders.py:20-32.
    return {QStringLiteral("music"), QStringLiteral("video"), QStringLiteral("photo"),
            QStringLiteral("playlists")};
}

QStringList normalize_media_types(const QStringList& values) {
    QStringList normalized;
    for (const auto& value : values) {
        const auto bucket = media_aliases().value(value.trimmed().toCaseFolded());
        if (bucket.isEmpty() || normalized.contains(bucket)) continue;
        normalized << bucket;
    }
    return normalized;
}

QStringList normalize_media_types(const QString& value) {
    return normalize_media_types(QStringList{value});
}

std::vector<MediaFolderEntry> normalize_media_folder_entries(const QJsonArray& entries) {
    std::vector<MediaFolderEntry> normalized;
    QSet<QString> seen;
    for (const auto& value : entries) {
        auto entry = coerce_entry(value);
        if (!entry) continue;
        const auto key = folder_key(entry->directory);
        if (key.isEmpty() || seen.contains(key)) continue;
        seen.insert(key);
        if (entry->mediaTypes.isEmpty()) entry->mediaTypes = media_type_order();
        normalized.push_back(std::move(*entry));
    }
    return normalized;
}

QJsonArray media_folder_entries_to_settings(const std::vector<MediaFolderEntry>& entries) {
    QJsonArray array;
    for (const auto& entry : entries) {
        QJsonObject object;
        object.insert(QStringLiteral("directory"), entry.directory);
        object.insert(QStringLiteral("recurse"), entry.recurse);
        object.insert(QStringLiteral("media_types"), QJsonArray::fromStringList(entry.mediaTypes));
        array.append(object);
    }
    return array;
}

QString folder_key(const QString& directory) {
    if (directory.trimmed().isEmpty()) return QString{};
    return fold_case(normalized_folder(directory.trimmed()));
}

QJsonObject DeviceSyncPolicy::to_json() const {
    // sync_policy.py:70 — asdict(policy).
    QJsonObject object;
    object.insert(QStringLiteral("music"), sync_mode_name(music));
    object.insert(QStringLiteral("podcasts"), podcast_mode_name(podcasts));
    object.insert(QStringLiteral("folders"), media_folder_entries_to_settings(folders));
    return object;
}

DeviceSyncPolicy DeviceSyncPolicy::from_json(const QJsonObject& value) {
    DeviceSyncPolicy policy;
    policy.music = parse_sync_mode(value.value(QStringLiteral("music")).toString())
                       .value_or(SyncMode::manual);
    policy.podcasts = parse_podcast_mode(value.value(QStringLiteral("podcasts")).toString())
                          .value_or(PodcastMode::manual);
    policy.folders = normalize_media_folder_entries(
        value.value(QStringLiteral("folders")).toArray());
    return policy;
}

QString policy_device_key(const QString& firewireGuid, const QString& serial,
                          const QString& volumeKey, QString& error) {
    error.clear();
    // Never associate destructive preferences with a reusable drive letter.
    const auto guid = firewireGuid.trimmed().toCaseFolded();
    if (!guid.isEmpty()) return QStringLiteral("firewire_guid:") + guid;
    const auto serial_number = serial.trimmed().toCaseFolded();
    if (!serial_number.isEmpty()) return QStringLiteral("serial:") + serial_number;
    const auto volume = volumeKey.trimmed();
    if (!volume.isEmpty()) return QStringLiteral("volume:") + volume;
    error = QStringLiteral(
        "Dieser iPod hat noch keine verlässliche Gerätekennung. Bitte neu einlesen; "
        "bis dahin bleibt die Verwaltung manuell.");
    return QString{};
}

struct SyncPolicyStore::Impl {
    QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
    bool opened = false;
    ~Impl() {
        database.close();
        database = {};
        QSqlDatabase::removeDatabase(name);
    }
};

SyncPolicyStore::SyncPolicyStore(QString path) : path_(std::move(path)),
                                                impl_(std::make_unique<Impl>()) {}

SyncPolicyStore::~SyncPolicyStore() = default;

bool SyncPolicyStore::open(QString& error) {
    error.clear();
    if (impl_->opened) return true;
    const auto directory = QFileInfo(path_).absolutePath();
    if (!QDir().mkpath(directory)) {
        error = QStringLiteral("cannot create ") + QDir::toNativeSeparators(directory);
        return false;
    }
    impl_->database.setDatabaseName(path_);
    if (!impl_->database.open()) {
        error = impl_->database.lastError().text();
        return false;
    }
    QSqlQuery query(impl_->database);
    // sync_policy.py:48 — the host-side table of the reference.
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS policies (device TEXT PRIMARY KEY, value TEXT NOT NULL)"))) {
        error = query.lastError().text();
        impl_->database.close();
        return false;
    }
    impl_->opened = true;
    return true;
}

void SyncPolicyStore::close() {
    if (!impl_->opened) return;
    impl_->database.close();
    impl_->opened = false;
}

bool SyncPolicyStore::opened() const { return impl_->opened; }

DeviceSyncPolicy SyncPolicyStore::get(const QString& deviceKey) {
    // sync_policy.py:59-65 — an unknown device keeps the reference's default.
    if (!impl_->opened || deviceKey.isEmpty()) return DeviceSyncPolicy{};
    QSqlQuery query(impl_->database);
    query.prepare(QStringLiteral("SELECT value FROM policies WHERE device = ?"));
    query.addBindValue(deviceKey);
    if (!query.exec() || !query.next()) return DeviceSyncPolicy{};
    QJsonParseError parse{};
    const auto document = QJsonDocument::fromJson(query.value(0).toString().toUtf8(), &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject()) return DeviceSyncPolicy{};
    return DeviceSyncPolicy::from_json(document.object());
}

bool SyncPolicyStore::save(const QString& deviceKey, const DeviceSyncPolicy& policy, QString& error) {
    error.clear();
    if (!impl_->opened) {
        error = QStringLiteral("the policy store is not open");
        return false;
    }
    if (deviceKey.isEmpty()) {
        error = QStringLiteral("a policy needs a device key");
        return false;
    }
    QSqlQuery query(impl_->database);
    // sync_policy.py:69-70 — INSERT … ON CONFLICT(device) DO UPDATE.
    query.prepare(QStringLiteral(
        "INSERT INTO policies VALUES (?, ?) ON CONFLICT(device) DO UPDATE SET value=excluded.value"));
    query.addBindValue(deviceKey);
    query.addBindValue(QString::fromUtf8(
        QJsonDocument(policy.to_json()).toJson(QJsonDocument::Compact)));
    if (!query.exec()) {
        error = query.lastError().text();
        return false;
    }
    return true;
}
QStringList SyncPolicyStore::all_folders() {
    QStringList folders;
    if (!impl_->opened) return folders;
    QSqlQuery query(impl_->database);
    if (!query.exec(QStringLiteral("SELECT value FROM policies"))) return folders;
    QJsonArray merged;
    while (query.next()) {
        QJsonParseError parse{};
        const auto document = QJsonDocument::fromJson(query.value(0).toString().toUtf8(), &parse);
        if (parse.error != QJsonParseError::NoError || !document.isObject()) continue;
        for (const auto& entry : document.object().value(QStringLiteral("folders")).toArray())
            merged.append(entry);
    }
    // sync_policy.py:72-75 — every folder of every policy, deduplicated.
    for (const auto& entry : normalize_media_folder_entries(merged)) folders << entry.directory;
    return folders;
}

QStringList audio_extensions() {
    // sync/_formats.py:13-16 and :28-35 — the native formats plus the ones the
    // reference transcodes. Video, photos and playlists are separate buckets.
    return {QStringLiteral("mp3"), QStringLiteral("m4a"), QStringLiteral("m4p"),
            QStringLiteral("m4b"), QStringLiteral("aac"), QStringLiteral("flac"),
            QStringLiteral("wav"), QStringLiteral("aif"), QStringLiteral("aiff"),
            QStringLiteral("ogg"), QStringLiteral("opus"), QStringLiteral("wma"),
            QStringLiteral("aa"), QStringLiteral("aax")};
}

bool scan_audio(const std::vector<MediaFolderEntry>& entries, bool missingOk,
                AudioInventory& inventory, QString& error) {
    error.clear();
    inventory = AudioInventory{};
    const auto extensions = audio_extensions();
    for (const auto& entry : entries) {
        const QFileInfo root(entry.directory);
        // sync_policy.py:89-91 — a missing source is only tolerated when the
        // caller allows it; it must never become an empty mirror.
        if (!root.exists()) {
            if (missingOk) continue;
            error = QStringLiteral("Quellordner nicht erreichbar: ") +
                    QDir::toNativeSeparators(entry.directory);
            return false;
        }
        if (!root.isDir()) {
            error = QStringLiteral("Quellordner ist kein Verzeichnis: ") +
                    QDir::toNativeSeparators(entry.directory);
            return false;
        }
        // sync_policy.py:98-101 — links and junctions are not followed silently.
        if (root.isSymLink() || root.isJunction()) {
            error = QStringLiteral("Verknüpfter Quellordner muss separat gewählt werden: ") +
                    QDir::toNativeSeparators(entry.directory);
            return false;
        }
        QDirIterator::IteratorFlags flags = QDirIterator::NoIteratorFlags;
        if (entry.recurse) flags |= QDirIterator::Subdirectories;
        QDirIterator iterator(entry.directory, QDir::Files | QDir::NoDotAndDotDot, flags);
        while (iterator.hasNext()) {
            const auto path = iterator.next();
            const auto info = iterator.fileInfo();
            if (!extensions.contains(info.suffix().toCaseFolded())) continue;
            // sync_policy.py:102-105 — a linked file and an unreadable file are
            // both errors instead of being skipped.
            if (info.isSymLink()) {
                error = QStringLiteral("Verknüpfte Quelldatei muss separat importiert werden: ") +
                        QDir::toNativeSeparators(path);
                return false;
            }
            if (info.size() < 0) {
                error = QStringLiteral("Quelldatei nicht lesbar: ") +
                        QDir::toNativeSeparators(path);
                return false;
            }
            const auto key = folder_key(path);
            if (key.isEmpty() || inventory.keys.contains(key)) continue;
            inventory.keys.insert(key);
            inventory.files << path;
        }
    }
    // A stable order keeps the review and its tests reproducible.
    std::sort(inventory.files.begin(), inventory.files.end());
    return true;
}

bool SessionInventory::observe(const std::vector<MediaFolderEntry>& entries, bool missingOk,
                               QString& error) {
    error.clear();
    for (const auto& entry : entries) {
        const auto key = baseline_key(entry.directory, entry.recurse);
        if (baselines_.contains(key)) continue;
        AudioInventory baseline;
        if (!scan_audio({entry}, missingOk, baseline, error)) return false;
        baselines_.insert(key, baseline);
    }
    return true;
}

bool SessionInventory::additions(const std::vector<MediaFolderEntry>& entries, bool missingOk,
                                 AudioInventory& added, QString& error) const {
    error.clear();
    added = AudioInventory{};
    for (const auto& entry : entries) {
        const auto baseline = baselines_.find(baseline_key(entry.directory, entry.recurse));
        if (baseline == baselines_.end()) {
            // sync_policy.py:126-127 — a folder without a baseline is refused.
            error = QStringLiteral(
                "Für diesen neuen Quellordner fehlt der Sitzungsbeginn. Einstellungen "
                "speichern und danach neue Dateien hinzufügen.");
            return false;
        }
        AudioInventory current;
        if (!scan_audio({entry}, missingOk, current, error)) return false;
        for (const auto& file : current.files) {
            const auto file_key = folder_key(file);
            if (baseline->keys.contains(file_key)) continue;
            // Two configured folders can overlap (a folder and one of its subfolders, or
            // the same folder listed twice). The file is new for both baselines, but it
            // belongs in the add list once: a second entry puts the same track on the
            // device again, and the list shows the title twice.
            if (added.keys.contains(file_key)) continue;
            added.keys.insert(file_key);
            added.files << file;
        }
    }
    std::sort(added.files.begin(), added.files.end());
    return true;
}

bool SessionInventory::observed(const QString& directory, bool recurse) const {
    return baselines_.contains(baseline_key(directory, recurse));
}

void SessionInventory::clear() { baselines_.clear(); }

} // namespace deintunes::desktop::qt

