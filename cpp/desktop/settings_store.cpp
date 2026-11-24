// SPDX-License-Identifier: MIT
#include "settings_store.hpp"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <algorithm>

namespace deintunes::desktop::qt {
namespace {

constexpr auto kFileName = "settings.json";

QString string_value(const QJsonObject& document, const char* key) {
    const auto value = document.value(QLatin1String(key));
    return value.isString() ? value.toString() : QString{};
}

// settings_schema.py:29-31 and :201-204: the three modes, unknown ids fall back
// to the automatic choice; the legacy "theme" field carried the palette.
QString theme_mode_of(const QJsonObject& document) {
    const auto value = string_value(document, "theme_mode");
    if (value == QLatin1String("light") || value == QLatin1String("dark") ||
        value == QLatin1String("auto"))
        return value;
    const auto legacy = string_value(document, "theme");
    if (legacy == QLatin1String("light") || legacy == QLatin1String("dark")) return legacy;
    return QStringLiteral("auto");
}

} // namespace

QString default_settings_directory() {
    // settings_paths.py:54-70.
    const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR");
    if (!portable.isEmpty()) return QDir(portable).filePath(QStringLiteral("settings"));
    const auto appdata = qEnvironmentVariable("APPDATA");
    const auto base = appdata.isEmpty() ? QDir::homePath() : appdata;
    return QDir(base).filePath(QStringLiteral("iOpenPod"));
}

void SettingsStore::resolve_paths() {
    const auto standard = default_settings_directory();
    directory_ = standard;
    path_ = QDir(directory_).filePath(QLatin1String(kFileName));
    // settings_paths.py:73-95: a redirect at the default location names the real
    // directory, but only when it exists.
    QFile redirect(path_);
    if (redirect.exists() && redirect.open(QIODevice::ReadOnly)) {
        const auto data = redirect.readAll();
        redirect.close();
        QJsonParseError parse{};
        const auto parsed = QJsonDocument::fromJson(data, &parse);
        if (parse.error == QJsonParseError::NoError && parsed.isObject()) {
            const auto custom = parsed.object().value(QLatin1String("settings_dir")).toString();
            if (!custom.isEmpty() && custom != standard && QDir(custom).exists()) {
                directory_ = custom;
                path_ = QDir(directory_).filePath(QLatin1String(kFileName));
            }
        }
    }
}

void SettingsStore::load() {
    document_ = QJsonObject{};
    load_error_.clear();
    loaded_ = false;
    resolve_paths();
    QFile file(path_);
    loaded_ = true; // a missing file is the default state, not an error
    if (!file.exists()) return;
    if (!file.open(QIODevice::ReadOnly)) {
        load_error_ = file.errorString();
        return;
    }
    const auto data = file.readAll();
    file.close();
    QJsonParseError parse{};
    const auto parsed = QJsonDocument::fromJson(data, &parse);
    if (parse.error != QJsonParseError::NoError) {
        // settings_persistence.py:144 keeps the defaults and leaves the file alone.
        load_error_ = parse.errorString();
        return;
    }
    if (!parsed.isObject()) {
        load_error_ = QStringLiteral("settings file is not an object");
        return;
    }
    document_ = parsed.object();
}

bool SettingsStore::save(QString& error) {
    error.clear();
    // A caller may set a value before the first load (the window saves the chosen
    // music folder from a store that has not read the file yet). Loading the
    // document here used to reset it and the new entry never reached the file.
    // The pending values are merged over the loaded ones instead, so neither the
    // change nor the unknown keys of an existing file are lost.
    if (directory_.isEmpty()) resolve_paths();
    if (!loaded_) {
        const auto pending = document_;
        load();
        for (auto it = pending.begin(); it != pending.end(); ++it)
            document_.insert(it.key(), it.value());
    }
    if (!QDir().mkpath(directory_)) {
        error = QStringLiteral("cannot create ") + directory_;
        return false;
    }
    // settings_persistence.py:53-66 writes indent 2 and UTF-8 atomically; QSaveFile
    // replaces the target the same way (temp file + rename, no visible half file).
    QSaveFile file(path_);
    if (!file.open(QIODevice::WriteOnly)) {
        error = file.errorString();
        return false;
    }
    file.write(QJsonDocument(document_).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        error = file.errorString();
        return false;
    }
    // settings_persistence.py:48-50, :68-77: a custom directory keeps a minimal
    // redirect at the default location.
    const auto standard = default_settings_directory();
    if (directory_ != standard) {
        QDir().mkpath(standard);
        QSaveFile redirect(QDir(standard).filePath(QLatin1String(kFileName)));
        if (redirect.open(QIODevice::WriteOnly)) {
            QJsonObject only;
            only.insert(QStringLiteral("settings_dir"), directory_);
            redirect.write(QJsonDocument(only).toJson(QJsonDocument::Indented));
            redirect.commit();
        }
    }
    return true;
}

QString SettingsStore::language() const {
    // settings_schema.py:210 defaults to German.
    return string_value(document_, "ui_language") == QLatin1String("en") ? QStringLiteral("en")
                                                                         : QStringLiteral("de");
}

void SettingsStore::setLanguage(const QString& value) {
    document_.insert(QStringLiteral("ui_language"),
                     value == QLatin1String("en") ? QStringLiteral("en") : QStringLiteral("de"));
}

QString SettingsStore::themeMode() const { return theme_mode_of(document_); }

void SettingsStore::setThemeMode(const QString& value) {
    document_.insert(QStringLiteral("theme_mode"),
                     value == QLatin1String("light") ? QStringLiteral("light")
                     : value == QLatin1String("dark") ? QStringLiteral("dark")
                                                      : QStringLiteral("auto"));
    // The legacy "theme" field stays untouched: the reference only migrates it
    // while loading (settings_persistence.py:129-132).
}

QString SettingsStore::logDirectory() const { return string_value(document_, "log_dir"); }

void SettingsStore::setLogDirectory(const QString& value) {
    document_.insert(QStringLiteral("log_dir"), value);
}

QString SettingsStore::podcastBadge() const {
    // settings_schema.py:262 defaults to "unplayed"; an unknown value falls back.
    return string_value(document_, "podsync_podcast_badge") == QLatin1String("not_transferred")
               ? QStringLiteral("not_transferred")
               : QStringLiteral("unplayed");
}

void SettingsStore::setPodcastBadge(const QString& value) {
    document_.insert(QStringLiteral("podsync_podcast_badge"),
                     value == QLatin1String("not_transferred") ? QStringLiteral("not_transferred")
                                                               : QStringLiteral("unplayed"));
}

QString SettingsStore::hostCollection() const {
    return string_value(document_, "podsync_host_collection");
}

void SettingsStore::setHostCollection(const QString& value) {
    if (value.isEmpty()) document_.remove(QStringLiteral("podsync_host_collection"));
    else document_.insert(QStringLiteral("podsync_host_collection"), value);
}

QJsonArray SettingsStore::mediaFolders() const {
    // infrastructure/media_folders.py keeps a list of entry objects; a file
    // written before that change only had the single "media_folder" string.
    const auto value = document_.value(QStringLiteral("media_folders"));
    if (value.isArray()) return value.toArray();
    const auto legacy = string_value(document_, "media_folder");
    if (legacy.isEmpty()) return QJsonArray{};
    QJsonObject entry;
    entry.insert(QStringLiteral("directory"), legacy);
    entry.insert(QStringLiteral("recurse"), true);
    entry.insert(QStringLiteral("media_types"),
                 QJsonArray{QStringLiteral("music"), QStringLiteral("video"),
                            QStringLiteral("photo"), QStringLiteral("playlists")});
    return QJsonArray{entry};
}

void SettingsStore::setMediaFolders(const QJsonArray& entries) {
    document_.insert(QStringLiteral("media_folders"), entries);
}

QMap<QString, int> SettingsStore::columnWidths(const QString& content) const {
    // MBListView.py:663-676 normalizes the persisted layout: string keys with plain
    // integer widths; anything else is ignored instead of being trusted.
    QMap<QString, int> widths;
    const auto layouts = document_.value(QStringLiteral("track_list_columns_by_content"));
    if (!layouts.isObject()) return widths;
    const auto layout = layouts.toObject().value(content);
    if (!layout.isObject()) return widths;
    const auto object = layout.toObject();
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!it.value().isDouble()) continue;
        const auto value = it.value().toInt();
        if (value > 0) widths.insert(it.key(), value);
    }
    return widths;
}

bool SettingsStore::showArtworkInTracklist() const {
    // settings_schema defaults the switch to on, like the reference's settings page.
    const auto value = document_.value(QStringLiteral("show_art_in_tracklist"));
    return value.isBool() ? value.toBool() : true;
}

void SettingsStore::setShowArtworkInTracklist(bool value) {
    document_.insert(QStringLiteral("show_art_in_tracklist"), value);
}

bool SettingsStore::quickActions() const {
    // The port keeps its card glyph until the user turns it off: the switch was
    // ported after the card already carried it.
    const auto value = document_.value(QStringLiteral("podsync_quick_actions"));
    return value.isBool() ? value.toBool() : true;
}

void SettingsStore::setQuickActions(bool value) {
    document_.insert(QStringLiteral("podsync_quick_actions"), value);
}

int SettingsStore::playbackVolume() const {
    const auto value = document_.value(QStringLiteral("playback_volume"));
    const int number = value.toInt(-1);
    return value.isDouble() && value.toDouble() == number && number >= 0 && number <= 100 ? number : 70;
}
void SettingsStore::setPlaybackVolume(int value) {
    document_.insert(QStringLiteral("playback_volume"), std::clamp(value, 0, 100));
}

QString SettingsStore::backupDirectory() const { return string_value(document_, "backup_dir"); }

void SettingsStore::setBackupDirectory(const QString& value) {
    if (value.isEmpty()) document_.remove(QStringLiteral("backup_dir"));
    else document_.insert(QStringLiteral("backup_dir"), value);
}

int SettingsStore::maxBackups() const {
    // settings_schema.py:282 with the page's 1-10 range (settingsPage.py:1413-1421).
    const auto value = document_.value(QStringLiteral("max_backups"));
    if (!value.isDouble()) return 5;
    return std::clamp(value.toInt(), 1, 10);
}

void SettingsStore::setMaxBackups(int value) {
    document_.insert(QStringLiteral("max_backups"), std::clamp(value, 1, 10));
}

bool SettingsStore::backupReminder() const {
    return document_.value(QStringLiteral("backup_reminder_enabled")).toBool(true);
}

void SettingsStore::setBackupReminder(bool value) {
    document_.insert(QStringLiteral("backup_reminder_enabled"), value);
}

qint64 SettingsStore::backupReminderAt(const QString& device) const {
    return document_.value(QStringLiteral("device_backup_reminder_at")).toObject().value(device).toInteger();
}

void SettingsStore::setBackupReminderAt(const QString& device, qint64 timestamp) {
    auto dates = document_.value(QStringLiteral("device_backup_reminder_at")).toObject();
    dates.insert(device, timestamp);
    document_.insert(QStringLiteral("device_backup_reminder_at"), dates);
}

namespace {

// settings_schema.py:271-272 keeps the last window size; anything outside a usable
// range (a corrupt file, a screen that shrank) falls back to the schema's default.
int window_extent(const QJsonObject& document, const char* key, int fallback) {
    const auto value = document.value(QLatin1String(key));
    if (!value.isDouble()) return fallback;
    const auto extent = value.toInt();
    return extent >= 320 && extent <= 10000 ? extent : fallback;
}

} // namespace

int SettingsStore::windowWidth() const { return window_extent(document_, "window_width", 1280); }

int SettingsStore::windowHeight() const { return window_extent(document_, "window_height", 720); }

void SettingsStore::setWindowSize(int width, int height) {
    if (width >= 320 && width <= 10000) document_.insert(QStringLiteral("window_width"), width);
    if (height >= 320 && height <= 10000) document_.insert(QStringLiteral("window_height"), height);
}

} // namespace deintunes::desktop::qt
