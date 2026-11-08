// SPDX-License-Identifier: MIT
// Read-only sync preview of the open device: which podcast episodes the storage
// rules would remove, which downloaded episodes belong on the device and which
// wanted ones are still missing. Reference: the review iOpenPod shows before a
// sync (gui/syncReview.py, gui/syncSummary.py), composed from the building
// blocks the port already has (plan_podcast_slots, the episode files and the
// volume's free space). Nothing is written, downloaded or deleted here.
//
// The dialog below is the full sync setup of the reference's settings page:
// one QDialog with the music mode (manual/mirror/session), the podcast mode
// (manual/mirror/session/rules), the shared folder list and the mode
// explanation. Playlists stay manual and have no row here.
#pragma once
#include "podcast_feed.hpp"
#include "podcast_sync.hpp"
#include "sync_policy.hpp"
#include <QDialog>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

class QComboBox;
class QDialogButtonBox;
class QLabel;
class QListWidget;
class QPushButton;

namespace deintunes::desktop::qt {

struct SyncPlanItem {
    enum class Action { remove, add, skip };
    Action action = Action::add;
    std::string show, title;
    // Device file size for removals, file size on the PC for additions.
    std::uint64_t bytes = 0;
};

struct SyncPlan {
    // Removals first, then additions, then the wanted episodes that are missing.
    std::vector<SyncPlanItem> items;
    std::uint64_t bytes_to_add = 0, bytes_to_remove = 0, free_bytes = 0;
    // Removals free their space before the additions need it.
    bool fits = true;
    std::string error;
    std::size_t count(SyncPlanItem::Action action) const;
    bool empty() const noexcept { return items.empty(); }
};

// Plans the podcast part of a sync for the tracks the device holds. `now` is Unix
// seconds for the age rules, `free_bytes` the volume's free space.
SyncPlan plan_podcast_sync(const std::vector<PodcastFeed>& feeds,
                           const std::vector<DevicePodcastTrack>& tracks,
                           std::int64_t now, std::uint64_t free_bytes);

// Counts and space, e.g. "2 Folgen entfernen · 3 übertragen · 1 nicht geladen ·
// 12.3 MB benötigt, 40.0 MB frei". A plan that does not fit says so.
std::string sync_plan_summary(const SyncPlan& plan, bool english);
// One line per item in the order of `items`.
std::vector<std::string> sync_plan_lines(const SyncPlan& plan, bool english);

// The full sync dialog (QDialog): music mode, podcast mode, folder list and
// the shared explanation. There is no Q_OBJECT in this codebase (DESKTOP-PLAN
// §2a), so the caller passes its language flag and reads the result back.
// Playlists have no row: they stay manual.
class SyncSettingsDialog final : public QDialog {
public:
    // `policy` seeds the two mode combos, `folders` the folder list (the
    // stored {directory, recurse, media_types} entries of media_folders.py).
    // `browse` opens the folder picker; it returns the picked directory or an
    // empty string. The dialog never writes: accept() only stores the rows for
    // policy() and folders().
    using BrowseCallback = std::function<QString()>;
    explicit SyncSettingsDialog(const DeviceSyncPolicy& policy, const QJsonArray& folders,
                                bool english, BrowseCallback browse = {},
                                QWidget* parent = nullptr);
    DeviceSyncPolicy policy() const;
    QJsonArray folders() const;

private:
    void retranslate();
    void refreshFolders();
    void addFolder();
    void removeFolder();

    bool english_ = false;
    BrowseCallback browse_;
    QComboBox* music_mode_ = nullptr;
    QComboBox* podcast_mode_ = nullptr;
    QListWidget* folder_list_ = nullptr;
    QLabel* explanation_ = nullptr;
    QLabel* playlist_note_ = nullptr;
    QLabel* folders_hint_ = nullptr;
    QPushButton* add_button_ = nullptr;
    QPushButton* remove_button_ = nullptr;
    QDialogButtonBox* buttons_ = nullptr;
    std::vector<MediaFolderEntry> folders_;
};

} // namespace deintunes::desktop::qt
