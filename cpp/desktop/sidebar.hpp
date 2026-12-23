// SPDX-License-Identifier: MIT
// Left-hand navigation pane of the desktop window. Mirrors the retained
// reference sidebar (native/src/iopenpod/gui/widgets/sidebar.py): the device
// block on top, the library categories below it, then the state lines for
// eject, tag fixes and the quick-write indicator. The reference announces
// changes with pyqtSignals; the port reports them through std::function so that
// neither Q_OBJECT nor a moc pass is needed (DESKTOP-PLAN.md §2a).
#pragma once
#include <QHash>
#include <QString>
#include <QWidget>
#include <functional>
#include <utility>

class QLabel;
class QListWidget;
class QPushButton;
class QProgressBar;
class QResizeEvent;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

namespace deintunes::desktop::qt {

// Category order of the reference library section (sidebar.py:1062): Tracks,
// Podcasts, Audiobooks, TV Shows, Movies, Videos, Playlists. The reference has no
// device and no photo row - the device card is the way home, photos come from the
// View menu - so the port keeps `kSidebarDeviceCategory` only as "nothing selected".
inline constexpr int kSidebarCategoryCount = 7;
inline constexpr int kSidebarMusicCategory = 0;
inline constexpr int kSidebarPodcastCategory = 1;
inline constexpr int kSidebarAudiobookCategory = 2;
inline constexpr int kSidebarSeriesCategory = 3;
inline constexpr int kSidebarMovieCategory = 4;
inline constexpr int kSidebarVideoCategory = 5;
inline constexpr int kSidebarPlaylistCategory = 6;
inline constexpr int kSidebarDeviceCategory = -1;

class Sidebar final : public QWidget {
public:
    explicit Sidebar(bool english = false, QWidget* parent = nullptr);
    QListWidget* playlistList() const { return playlist_list_; }
    QListWidget* downloadList() const { return downloads_; }
    void setDownloadCounts(int active, int waiting);

    // sidebar.py:1223 selectCategory. Unknown, hidden or disabled categories
    // fall back to the first visible one (sidebar.py:1145).
    void selectCategory(int category, bool force_emit = false);
    int selectedCategory() const noexcept { return selected_; }
    // library_navigation.py:75-76: the View menu marks the matching row as selected
    // without firing the category callback (setSelected of the reference button).
    void markCategory(int category);
    void setNavigationActive(bool active);
    // library_navigation.py:13: "Sync-Einstellungen…" needs an open device.
    void setSyncSettingsAvailable(bool available);
    // podcastDrag.py:31-36: the row under a drag is marked with podsyncDropActive;
    // -1 clears every mark.
    void setDropTarget(int category);

    // sidebar.py:1120 setEjectAvailable — the reference enables its eject
    // button; the port greys the state line because the eject itself stays in
    // the file menu until the sidebar action is wired.
    void setEjectAvailable(bool available);
    bool ejectAvailable() const;

    // sidebar.py:1179/1193 — capability gates of the device.
    void setVideoVisible(bool visible);
    void setPodcastVisible(bool visible);
    bool videoVisible() const { return video_visible_; }
    bool podcastVisible() const { return podcast_visible_; }

    // The reference reaches the device root through its card instead of a row, so
    // "no category selected" is a state of its own.
    void clearCategory();

    // sidebar.py:1027-1039 "VERWALTUNG": a section header with the backups row and
    // the tag-fix row below it.
    void setBackupsAvailable(bool available);
    bool backupsAvailable() const { return backups_available_; }

    // sidebar.py:1124 setTagFixesAvailable / :1128 setTagFixCount
    void setTagFixesAvailable(bool available);
    bool tagFixesAvailable() const;
    void setTagFixCount(int field_count, int track_count = 0);
    int tagFixCount() const;

    // Port-only helper for DESKTOP-PLAN.md §2a ("nicht portiert = sichtbar
    // deaktiviert statt weggelassen"): the reference gates whole sections
    // through the capability flags above, this keeps a row visible but
    // unclickable while its page does not exist yet.
    void setCategoryEnabled(int category, bool enabled);

    // sidebar.py:856 show_save_indicator — "saving" | "saved" | "error".
    void show_save_indicator(const QString& state);
    QString saveState() const { return save_state_; }

    // sidebar.py:1086 updateDeviceInfo / :1110 clearDeviceInfo. The remaining
    // reference arguments (database version, storage meters, technical detail
    // card) belong to the parts of the card the port has not built yet.
    void updateDeviceInfo(const QString& name, const QString& model, int tracks, int /*albums*/,
                          qint64 size_bytes, qint64 duration_ms);
    void clearDeviceInfo();

    // Product illustration of the device card (reference
    // native/src/iopenpod/device/images.py). The resolved asset file name for
    // the current model string; "iPodGeneric.png" when no product photo is
    // known (the sidebar keeps its painted placeholder then).
    QString deviceImageName() const;

    // sidebar.py:211-320: the two meters of the card ("Speicher" with "27 GB frei",
    // "Datenbank" with "2 % belegt"). The numbers are kept so retranslate() can
    // re-render them; a capacity of 0 keeps the block hidden (sidebar.py:319).
    void setDeviceStorage(quint64 capacity_bytes, quint64 free_bytes);
    void setDatabaseStorage(quint64 size_bytes, quint64 limit_bytes,
                            const QString& database_path);
    // sidebar.py:596-745: one row of the collapsible card. The labels are the
    // reference's own ("Model #", "Serial", …); an empty value shows "—".
    void setTechnicalValue(const QString& label, const QString& value,
                           const QString& tooltip = {});
    void clearTechnicalDetails();
    QString technicalValue(const QString& label) const;
    bool technicalDetailsExpanded() const { return tech_expanded_; }
    void setTechnicalDetailsExpanded(bool expanded);
    // sidebar.py:990/1009: "Neu einlesen" is enabled with an open device.
    void setRescanAvailable(bool available);

    // sidebar.py:1214 resetLibraryCategory
    void resetLibraryCategory();

    // Rebuilds every label from the stored state (see the dynamic properties
    // "available" and "count" below).
    void retranslate(bool english);

    QPushButton* categoryButton(int category) const;
    std::function<void(int)> category_changed;
    // The tag-fix row is a click target (sidebar.py:1032): the window opens the
    // normalizer. A QLabel carries no signal, so the row reports through this.
    std::function<void()> tag_fixes_activated;
    // The backups row of the "VERWALTUNG" section (sidebar.py:1029).
    std::function<void()> backups_activated;
    // The command group of sidebar.py:976-1021 and the storage block (:217-222):
    // "Auswählen…" (:988), "Auswerfen" (:190), "Sync-Einstellungen…" (:1013),
    // "Neu einlesen" (:990, inside the technical details) and the storage meter.
    std::function<void()> select_device_activated;
    std::function<void()> rescan_device_activated;
    std::function<void()> sync_settings_activated;
    std::function<void()> eject_activated;
    std::function<void()> storage_manage_activated;

protected:
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QString text(const char* german, const char* english) const;
    QString summaryText() const;
    QString tagFixText() const;
    // sidebar.py:1128 setBadgeCount: the count of the row, `(12)` / `(999+)`, or
    // empty when there is nothing to fix.
    QString tagFixBadge() const;
    QString tagFixTooltip() const;
    QString saveText() const;
    void applySelection();
    void refreshDeviceLabels();
    void refreshDeviceImage();
    void refreshTagFixes();
    // sidebar.py:970-1021: the card, its meters, the technical rows and the command
    // group are built once; the builders keep the constructor readable.
    QListWidget* playlist_list_;
    QListWidget* downloads_ = nullptr;
    QLabel* download_heading_ = nullptr;
    QLabel* download_counts_ = nullptr;
    void buildDeviceCard(QVBoxLayout* device_layout);
    void buildCapacityBlock(QVBoxLayout* device_layout);
    void buildTechnicalDetails(QVBoxLayout* device_layout);
    void buildDeviceActions(QVBoxLayout* layout);
    // sidebar.py:723-735 / :777-827: the two meters, re-rendered from the stored
    // numbers so a language change keeps the same values.
    void refreshCapacity();
    void refreshDatabase();
    void refreshDeviceActions();
    void ensureSelectedVisible();
    bool categoryShown(int category) const;
    bool categoryUsable(int category) const;
    int firstVisibleCategory() const;

    bool english_ = false;
    int selected_ = kSidebarMusicCategory;
    bool navigation_active_ = true;
    bool video_visible_ = true;
    bool podcast_visible_ = true;
    bool backups_available_ = false;
    QString device_name_;
    QString device_model_;
    int tracks_ = 0;
    // Kept for the storage line of the reference card (sidebar.py:829-854); the
    // port shows it in no widget yet, so retranslate() only rebuilds the summary.
    qint64 size_bytes_ = 0;
    qint64 duration_ms_ = 0;
    int tag_fix_tracks_ = 0;
    QString save_state_;
    int save_token_ = 0;
    QLabel* device_name_label_ = nullptr;
    QLabel* device_detail_label_ = nullptr;
    QLabel* device_summary_label_ = nullptr;
    // Section headers of the reference: "AUF DIESEM IPOD" above the categories and
    // "VERWALTUNG" above backups and tag fixes (sidebar.py:1027, podsyncShell.py).
    QLabel* device_section_label_ = nullptr;
    QLabel* maintenance_section_label_ = nullptr;
    QPushButton* backup_button_ = nullptr;
    // sidebar.py:970-1021: the card of the reference. The cover keeps the
    // illustration's 64x88 box (:161); the meters live in one clickable block
    // (:217-222 storageManageButton); the technical rows sit in a collapsible,
    // scrollable container (:322-443).
    QLabel* device_cover_ = nullptr;
    QWidget* capacity_widget_ = nullptr;
    QPushButton* storage_manage_button_ = nullptr;
    QProgressBar* storage_bar_ = nullptr;
    QWidget* database_storage_widget_ = nullptr;
    QProgressBar* database_bar_ = nullptr;
    QLabel* storage_label_ = nullptr;
    QLabel* storage_value_ = nullptr;
    QLabel* database_label_ = nullptr;
    QLabel* database_value_ = nullptr;
    QToolButton* tech_toggle_ = nullptr;
    QScrollArea* tech_container_ = nullptr;
    QWidget* tech_content_ = nullptr;
    QPushButton* select_device_button_ = nullptr;
    QPushButton* eject_button_ = nullptr;
    QPushButton* sync_settings_button_ = nullptr;
    QPushButton* rescan_button_ = nullptr;
    // Keyed by the reference's own row labels ("Model #", "Serial", …).
    QHash<QString, QWidget*> tech_rows_;
    quint64 capacity_bytes_ = 0;
    quint64 free_bytes_ = 0;
    quint64 database_bytes_ = 0;
    quint64 database_limit_bytes_ = 0;
    QString database_path_;
    bool tech_expanded_ = false;
    bool rescan_available_ = false;
    QLabel* tag_fixes_label_ = nullptr;
    // The count of the tag-fix row (SidebarNavButton.setBadgeCount). Appended to
    // the wording it ran past the sidebar width and lost its end, so it is its own
    // label on the right of the row: the wording elides, the count never does.
    QLabel* tag_fixes_badge_ = nullptr;
    QLabel* save_label_ = nullptr;
    QPushButton* categories_[kSidebarCategoryCount] = {};
};

} // namespace deintunes::desktop::qt
