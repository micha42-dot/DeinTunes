// SPDX-License-Identifier: MIT
// Device-specific, opt-in sync policies and the read-only inventory of the PC
// media folders. Reference: application/sync_policy.py (modes, device key, the
// policy store and the folder inventory), application/sync_options.py and
// infrastructure/media_folders.py (the stored {directory, recurse, media_types}
// entries). Nothing in this unit writes to a device.
#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <memory>
#include <optional>
#include <vector>

namespace deintunes::desktop::qt {

// sync_policy.py:16 — "manual" leaves the device alone, "mirror" compares the
// whole folder, "session" only the files that appeared while the app is running.
enum class SyncMode { manual, mirror, session };

// Podcasts additionally know the per-feed storage rules the port already applies
// (sync_policy.py:26 — MODES | {"rules"}).
enum class PodcastMode { manual, mirror, session, rules };

QString sync_mode_name(SyncMode mode);                     // "manual" | "mirror" | "session"
std::optional<SyncMode> parse_sync_mode(const QString& name);
QString podcast_mode_name(PodcastMode mode);               // the three modes plus "rules"
std::optional<PodcastMode> parse_podcast_mode(const QString& name);

// media_folders.py:MediaFolderEntry — one folder plus its scan settings.
struct MediaFolderEntry {
    QString directory;
    bool recurse = true;
    QStringList mediaTypes; // music, video, photo, playlists (reference order)
};

// The four media types of media_folders.py:20-32 with their aliases.
QStringList media_type_order();
QStringList normalize_media_types(const QString& value);
QStringList normalize_media_types(const QStringList& values);

// normalize_media_folder_entries of media_folders.py:172-188: empty entries are
// dropped, aliases resolved and a repeated folder keeps its first entry.
std::vector<MediaFolderEntry> normalize_media_folder_entries(const QJsonArray& entries);
QJsonArray media_folder_entries_to_settings(const std::vector<MediaFolderEntry>& entries);

// Absolute, case-folded path key (media_folders._folder_key, sync_policy.path_key).
QString folder_key(const QString& directory);

// sync_policy.py:19-28 — the per-device policy. The default is fully manual.
struct DeviceSyncPolicy {
    SyncMode music = SyncMode::manual;
    PodcastMode podcasts = PodcastMode::manual;
    std::vector<MediaFolderEntry> folders;
    QJsonObject to_json() const;
    static DeviceSyncPolicy from_json(const QJsonObject& value);
};

// sync_policy.py:30-39 — "firewire_guid:" first, then "serial:", then the
// volume. A device without any of them keeps manual management (`error` says so).
QString policy_device_key(const QString& firewireGuid, const QString& serial,
                          const QString& volumeKey, QString& error);

// sync_policy.py:42-75 — one JSON policy per device key in a host-side SQLite
// file. Saving a policy never writes an iPod.
class SyncPolicyStore {
public:
    explicit SyncPolicyStore(QString path);
    ~SyncPolicyStore();
    SyncPolicyStore(const SyncPolicyStore&) = delete;
    SyncPolicyStore& operator=(const SyncPolicyStore&) = delete;

    bool open(QString& error);
    void close();
    bool opened() const;

    // An unknown key returns the reference's default policy.
    DeviceSyncPolicy get(const QString& deviceKey);
    bool save(const QString& deviceKey, const DeviceSyncPolicy& policy, QString& error);
    // Every folder of every stored policy (sync_policy.py:72-75).
    QStringList all_folders();

private:
    struct Impl;
    QString path_;
    std::unique_ptr<Impl> impl_;
};

// Shared sync dialog copy: the mode rows read like the settings page of the
// reference (translations.json: Sync-Einstellungen, the three MODES of
// sync_policy.py plus the podcast "rules", and the mode explanation that
// names all four). "Playlists bleiben manuell" keeps the dialog to two mode
// rows: playlists are always transferred by hand.
QString sync_dialog_title(bool english);
QString sync_dialog_music_label(bool english);
QString sync_dialog_podcasts_label(bool english);
QString sync_dialog_folders_label(bool english);
QString sync_dialog_manual_mode(bool english);
QString sync_dialog_mirror_mode(bool english);
QString sync_dialog_session_mode(bool english);
QString sync_dialog_rules_mode(bool english);
QStringList sync_dialog_music_modes(bool english);
QStringList sync_dialog_podcast_modes(bool english);
// The folder row: one line per {directory, recurse} entry, like the entries of
// media_folders.py, plus the empty hint and the playlist note of window.cpp.
QString sync_dialog_folder_line(const MediaFolderEntry& entry, bool english);
QString sync_dialog_no_folders_hint(bool english);
QString sync_dialog_playlist_note(bool english);
QString sync_dialog_explanation(bool english);
QString sync_dialog_add_folder(bool english);
QString sync_dialog_remove_folder(bool english);

// The extensions sync/_formats.py counts as audio (native formats plus the ones
// that need transcoding).
QStringList audio_extensions();

// Shared sync dialog copy: the mode rows read like the settings page of the
// reference (translations.json: Sync-Einstellungen, the three MODES of
// sync_policy.py plus the podcast "rules", and the mode explanation that
// names all four). "Playlists bleiben manuell" keeps the dialog to two rows:
// playlists are always transferred by hand.
QString sync_dialog_title(bool english);
QString sync_dialog_music_label(bool english);
QString sync_dialog_podcasts_label(bool english);
QString sync_dialog_folders_label(bool english);
QStringList sync_dialog_music_modes(bool english);
QStringList sync_dialog_podcast_modes(bool english);
QString sync_dialog_manual_mode(bool english);
QString sync_dialog_mirror_mode(bool english);
QString sync_dialog_session_mode(bool english);
QString sync_dialog_rules_mode(bool english);
// The folder row: one line per {directory, recurse} entry, like the entries of
// media_folders.py, plus the empty hint and the playlist note.
QString sync_dialog_folder_line(const MediaFolderEntry& entry, bool english);
QString sync_dialog_no_folders_hint(bool english);
QString sync_dialog_playlist_note(bool english);
QString sync_dialog_explanation(bool english);
QString sync_dialog_add_folder(bool english);
QString sync_dialog_remove_folder(bool english);

// Every audio file of the given folders (sync_policy.py:82-106). An unreachable
// folder is an error instead of an empty mirror, a linked folder or file is
// refused, and `recurse == false` keeps the scan flat. The result is sorted.
struct AudioInventory {
    QStringList files;   // absolute paths
    QSet<QString> keys;  // folder_key() of every file
    bool empty() const noexcept { return files.isEmpty(); }
    std::size_t size() const noexcept { return static_cast<std::size_t>(files.size()); }
};

bool scan_audio(const std::vector<MediaFolderEntry>& entries, bool missingOk,
                AudioInventory& inventory, QString& error);

// sync_policy.py:109-134 — baselines of the folders for the whole app run.
class SessionInventory {
public:
    // Records the state of every folder once; later calls keep the first one.
    bool observe(const std::vector<MediaFolderEntry>& entries, bool missingOk, QString& error);
    // Files that appeared since the baseline. A folder that was never observed
    // is an error, so a session sync never silently becomes a mirror.
    bool additions(const std::vector<MediaFolderEntry>& entries, bool missingOk,
                   AudioInventory& added, QString& error) const;
    bool observed(const QString& directory, bool recurse) const;
    void clear();

private:
    QHash<QString, AudioInventory> baselines_;
};

} // namespace deintunes::desktop::qt
