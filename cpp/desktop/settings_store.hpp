// SPDX-License-Identifier: MIT
// The port's subset of the reference settings file.
//
// Reference: infrastructure/settings_persistence.py (JSON object, indent 2, UTF-8,
// atomic replace) and infrastructure/settings_paths.py (default directory plus
// the "settings_dir" redirect). The port keeps the whole document: keys it does
// not interpret stay untouched, so an existing settings.json survives the port
// and no other tool loses its values.
#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QString>

namespace deintunes::desktop::qt {

// Platform directory of the reference (settings_paths.py:54-70).
QString default_settings_directory();

class SettingsStore {
public:
    // Resolves the directory, follows the redirect and reads the document.
    void load();
    // Writes the document atomically (temp file + replace) like
    // settings_persistence.py:53-66 and keeps a redirect when a custom directory
    // is in use. `error` names the reason of a failure.
    bool save(QString& error);

    QString directory() const { return directory_; }
    QString path() const { return path_; }
    bool loaded() const { return loaded_; }
    QString loadError() const { return load_error_; }

    // Interpreted keys. Unknown values keep their type check: a value of the
    // wrong type is ignored instead of overwriting the file.
    QString language() const;           // "de" | "en"
    void setLanguage(const QString& value);
    QString themeMode() const;          // "auto" | "light" | "dark"
    void setThemeMode(const QString& value);
    QString logDirectory() const;       // empty means the data directory
    void setLogDirectory(const QString& value);
    // "Zähler bei Podcastreihen" (podsyncHeader.py:208-214): "unplayed" or
    // "not_transferred", stored as the reference's podsync_podcast_badge.
    QString podcastBadge() const;
    void setPodcastBadge(const QString& value);
    // The PC index keeps one snapshot per folder configuration. Remember the one the
    // window opened last so the next start opens it instead of asking
    // (infrastructure/local_index.py restores the matching snapshot).
    QString hostCollection() const;
    void setHostCollection(const QString& value);
    // The reference's scanned folders (settings_schema.py:214-215,
    // infrastructure/media_folders.py): one {directory, recurse, media_types}
    // entry per folder. Entries the port does not interpret stay untouched.
    QJsonArray mediaFolders() const;
    void setMediaFolders(const QJsonArray& entries);
    // gui/widgets/MBListView.py:663-676: the persisted column widths per content type
    // (`track_list_columns_by_content`, keys music/podcast/video/playlist/audiobook).
    // Empty when the file has no usable entry.
    QMap<QString, int> columnWidths(const QString& content) const;
    // settings.json `show_art_in_tracklist`: the reference's artwork column.
    bool showArtworkInTracklist() const;
    void setShowArtworkInTracklist(bool value);
    // gui/widgets/podcastBrowser.py:1363 reads `podsync_quick_actions`: the compact
    // episode row shows its play/download button only while this is on. The port's
    // card carried the glyph from the start, so an absent key reads as "on" (the
    // reference's schema defaults it to off).
    bool quickActions() const;
    void setQuickActions(bool value);
    int playbackVolume() const; // 0 ... 100, default 70
    void setPlaybackVolume(int value);
    // backupBrowser.py keeps full snapshots below <data>/backups; settings_schema.py:216
    // lets the file name a custom root. Empty means the default.
    QString backupDirectory() const;
    void setBackupDirectory(const QString& value);
    // settings_schema.py:282: snapshots kept per device (1-10, the schema's default is 5).
    int maxBackups() const;
    void setMaxBackups(int value);
    bool backupReminder() const;
    void setBackupReminder(bool value);
    qint64 backupReminderAt(const QString& device) const;
    void setBackupReminderAt(const QString& device, qint64 timestamp);
    // settings_schema.py:271-272: the window opens with the last size (default 1280x720).
    int windowWidth() const;
    int windowHeight() const;
    void setWindowSize(int width, int height);

private:
    // Resolves the directory and the redirect without touching the document.
    void resolve_paths();

    QJsonObject document_;
    QString directory_, path_, load_error_;
    bool loaded_ = false;
};

} // namespace deintunes::desktop::qt
