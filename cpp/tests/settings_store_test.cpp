// SPDX-License-Identifier: MIT
// Settings file of the port: defaults, the redirect, unknown keys and the
// atomic save (reference: infrastructure/settings_persistence.py and
// settings_paths.py).
#include "settings_store.hpp"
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

    // ── An existing file keeps unknown keys and its legacy theme. ──
    write_text(store.path(),
               R"({"ui_language":"en","theme":"dark","font_scale":"110%","media_folders":[{"path":"D:/Music"}]})");
    store.load();
    require(store.language() == "en", "ui_language was not read");
    require(store.themeMode() == "dark", "the legacy theme field was not used");
    store.setThemeMode("light");
    store.setLogDirectory("D:/Logs");
    QString error;
    require(store.save(error), "saving failed: " + error.toStdString());

    // ── Round trip: changed values survive, unknown keys too. ──
    SettingsStore again;
    again.load();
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
