// SPDX-License-Identifier: MIT
// Settings file of the port: defaults, the redirect, unknown keys and the
// atomic save (reference: infrastructure/settings_persistence.py and
// settings_paths.py).
#include "settings_store.hpp"
#include "data_directory.hpp"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void write_text(const QString& path, const QByteArray& text) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "cannot write " + path.toStdString());
    file.write(text);
}

void checks() {
    const auto root = QDir::tempPath() + "/deintunes-settings";
    QDir(root).removeRecursively();
    QDir().mkpath(root);
    // The store resolves PODSYNC_NATIVE_DATA_DIR, so the test stays in the temp tree.
    qputenv("PODSYNC_NATIVE_DATA_DIR", root.toUtf8());

    // ── Defaults of a fresh directory (settings_schema.py:207-262). ──
    SettingsStore store;
    store.load();
    require(store.directory() == root + "/settings", "the portable settings directory is wrong");
    require(store.loaded() && store.loadError().isEmpty(), "a missing file must not be an error");
    require(store.language() == "de" && store.themeMode() == "auto" && store.logDirectory().isEmpty(),
            "the defaults differ from the reference");
    require(store.playbackVolume() == 70, "The initial playback volume is not usable");
    require(store.showArtworkInTracklist() && store.quickActions() &&
                store.backupDirectory().isEmpty() && store.maxBackups() == 5 &&
                store.windowWidth() == 1280 && store.windowHeight() == 720,
            "the ported option defaults differ from the reference");

    // ── The template's portable data directory is found above the executable. ──
    {
        const auto portable = root + "/portable";
        QDir().mkpath(portable + "/runtime/native-state/settings");
        QDir().mkpath(portable + "/app/sub");
        require(portable_data_directory(portable + "/app/sub") == portable + "/runtime/native-state",
                "the portable data directory was not found above the executable");
        QDir().mkpath(portable + "/app/runtime/native-state/data");
        require(portable_data_directory(portable + "/app") == portable + "/app/runtime/native-state",
                "the closest portable data directory was not preferred");
        QDir().mkpath(root + "/empty/deep");
        require(portable_data_directory(root + "/empty/deep").isEmpty(),
                "a tree without runtime/native-state must return empty");
    }

    // ── An existing file keeps unknown keys and its legacy theme. ──
    write_text(store.path(),
               R"({"ui_language":"en","theme":"dark","font_scale":"110%","media_folders":[{"path":"D:/Music"}]})");
    store.load();
    require(store.language() == "en", "ui_language was not read");
    require(store.themeMode() == "dark", "the legacy theme field was not used");
    store.setThemeMode("light");
    store.setLogDirectory("D:/Logs");
    store.setPlaybackVolume(35);
    require(store.backupReminder(), "The reminder should be enabled by default");
    store.setBackupReminder(false);
    store.setBackupReminderAt("serial:test", 1790000000);
    QString error;
    require(store.save(error), "saving failed: " + error.toStdString());

    // ── Round trip: changed values survive, unknown keys too. ──
    SettingsStore again;
    again.load();
    require(again.playbackVolume() == 35, "The player volume did not survive an atomic settings save");
    require(!again.backupReminder() && again.backupReminderAt("serial:test") == 1790000000 &&
            again.backupReminderAt("serial:other") == 0, "The device reminder settings did not round-trip");
    require(again.language() == "en" && again.themeMode() == "light" && again.logDirectory() == "D:/Logs",
            "the changed values did not survive the save");
    QFile file(again.path());
    require(file.open(QIODevice::ReadOnly), "cannot read the settings file");
    const auto document = QJsonDocument::fromJson(file.readAll()).object();
    file.close();
    require(document.value("font_scale").toString() == "110%", "an unknown scalar was dropped");
    require(document.value("media_folders").toArray().size() == 1, "an unknown list was dropped");
    require(document.value("theme").toString() == "dark", "the legacy theme field was rewritten");

    // ── A broken file keeps the defaults and is left alone. ──
    write_text(again.path(), "{ not json");
    SettingsStore broken;
    broken.load();
    require(broken.loaded() && !broken.loadError().isEmpty(), "a broken file was not reported");
    require(broken.language() == "de" && broken.themeMode() == "auto",
            "a broken file did not fall back to the defaults");
    QFile untouched(broken.path());
    require(untouched.open(QIODevice::ReadOnly) && untouched.readAll() == QByteArray("{ not json"),
            "a broken file was overwritten");
    untouched.close();

    // ── The scanned folders keep the reference's entry shape. ──
    {
        SettingsStore folders;
        folders.load();
        require(folders.mediaFolders().isEmpty(), "a fresh file already lists folders");
        QJsonObject entry;
        entry.insert("directory", "D:/Musik");
        entry.insert("recurse", true);
        entry.insert("media_types", QJsonArray{"music", "video"});
        folders.setMediaFolders(QJsonArray{entry});
        QString save_error;
        require(folders.save(save_error), "saving the folders failed: " + save_error.toStdString());
        SettingsStore reloaded;
        reloaded.load();
        const auto stored = reloaded.mediaFolders();
        require(stored.size() == 1 && stored[0].toObject().value("directory").toString() == "D:/Musik",
                "the folder entry did not survive the save");
        require(stored[0].toObject().value("media_types").toArray().size() == 2,
                "the media types of the entry were dropped");
    }
    // ── A legacy single "media_folder" string reads as one entry. ──
    // A change before the first load must survive the save: the window saves the
    // chosen music folder from a store that has not read the file yet, and save()
    // used to load first and drop the new entry (the folder looked "not saved").
    {
        SettingsStore pending;
        QJsonObject entry;
        entry.insert("directory", "D:/VorLaden");
        entry.insert("recurse", true);
        pending.setMediaFolders(QJsonArray{entry});
        QString save_error;
        require(pending.save(save_error),
                "saving before the first load failed: " + save_error.toStdString());
        SettingsStore reloaded;
        reloaded.load();
        const auto stored = reloaded.mediaFolders();
        require(stored.size() == 1 &&
                    stored[0].toObject().value("directory").toString() == "D:/VorLaden",
                "a folder chosen before the first load was dropped");
    }

    // ── The open PC collection survives the restart. ──
    {
        SettingsStore remembered;
        remembered.load();
        remembered.setHostCollection("71b74f9aab48167717b7965d33264f05");
        QString save_error;
        require(remembered.save(save_error), "saving the collection failed: " + save_error.toStdString());
        SettingsStore reloaded;
        reloaded.load();
        require(reloaded.hostCollection() == "71b74f9aab48167717b7965d33264f05",
                "the open PC collection was not stored");
        reloaded.setHostCollection(QString{});
        require(reloaded.save(save_error), "clearing the collection failed: " + save_error.toStdString());
        SettingsStore cleared;
        cleared.load();
        require(cleared.hostCollection().isEmpty(), "clearing the collection left a key");
    }

    {
        write_text(root + "/settings/settings.json", R"({"media_folder":"D:/Alt"})");
        SettingsStore legacy;
        legacy.load();
        const auto entries = legacy.mediaFolders();
        require(entries.size() == 1 &&
                    entries[0].toObject().value("directory").toString() == "D:/Alt",
                "the legacy folder was not read");
        require(entries[0].toObject().value("media_types").toArray().size() == 4,
                "the legacy entry misses the default media types");
    }

    // ── The ported options of the settings page survive and clamp. ──
    {
        SettingsStore options;
        options.load();
        options.setShowArtworkInTracklist(false);
        options.setQuickActions(false);
        options.setBackupDirectory("D:/Sicherungen");
        options.setMaxBackups(42); // settings schema: 1..10
        require(options.maxBackups() == 10, "the snapshot limit was not clamped");
        QString save_error;
        require(options.save(save_error),
                "saving the ported options failed: " + save_error.toStdString());
        SettingsStore reloaded;
        reloaded.load();
        require(!reloaded.showArtworkInTracklist() && !reloaded.quickActions() &&
                    reloaded.backupDirectory() == "D:/Sicherungen" && reloaded.maxBackups() == 10,
                "the ported options did not survive the save");
        reloaded.setMaxBackups(0);
        require(reloaded.maxBackups() == 1, "a snapshot limit below one was stored");
        reloaded.setWindowSize(1024, 704);
        require(reloaded.windowWidth() == 1024 && reloaded.windowHeight() == 704,
                "the window size was not stored");
        reloaded.setBackupDirectory(QString{});
        require(reloaded.save(save_error), "clearing the backup folder failed");
        SettingsStore cleared;
        cleared.load();
        require(cleared.backupDirectory().isEmpty(), "clearing the backup folder left a key");
    }

    // Mute must persist as zero; malformed preferences must not silently turn
    // playback up to full volume.
    {
        SettingsStore volume; volume.load(); volume.setPlaybackVolume(0);
        QString error; require(volume.save(error), "Cannot persist muted playback");
        SettingsStore muted; muted.load(); require(muted.playbackVolume() == 0, "Mute did not persist");
        for (const auto& malformed : {QJsonValue("loud"), QJsonValue(-1), QJsonValue(101), QJsonValue(12.5)}) {
            write_text(muted.path(), QJsonDocument(QJsonObject{{"playback_volume", malformed}}).toJson());
            muted.load(); require(muted.playbackVolume() == 70, "Invalid volume has no safe default");
        }
    }

    // ── A redirect at the default location switches the directory. ──
    const auto custom = root + "/custom";
    QDir().mkpath(custom);
    write_text(root + "/settings/settings.json",
               QStringLiteral(R"({"settings_dir":"%1"})").arg(custom).toUtf8());
    SettingsStore redirected;
    redirected.load();
    require(redirected.directory() == custom, "the redirect was not followed");
    require(redirected.logDirectory().isEmpty(), "the redirect document was read as settings");
    QDir(root).removeRecursively();
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated the settings file: defaults, redirect, unknown keys and atomic save\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
