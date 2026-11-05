// SPDX-License-Identifier: MIT
// Left-hand navigation pane of the desktop window. Mirrors the retained
// reference sidebar (native/src/iopenpod/gui/widgets/sidebar.py): the device
// block on top, the library categories below it, then the state lines for
// eject, tag fixes and the quick-write indicator. The reference announces
// changes with pyqtSignals; the port reports them through std::function so that
// neither Q_OBJECT nor a moc pass is needed (DESKTOP-PLAN.md §2a).
#pragma once
#include <QString>
#include <QWidget>
#include <functional>
#include <utility>

class QLabel;
class QPushButton;
class QResizeEvent;

namespace deintunes::desktop::qt {

// Category order of the port, taken from the reference library section
// (sidebar.py:1062 — Tracks, Podcasts, Audiobooks, TV Shows, Movies, Videos,
// Playlists), reduced to the pages the port builds. Index 0 is the device page
// itself; the reference reaches it through the device card instead of a row.
inline constexpr int kSidebarCategoryCount = 5;
inline constexpr int kSidebarDeviceCategory = 0;
inline constexpr int kSidebarMusicCategory = 1;
inline constexpr int kSidebarVideoCategory = 2;
inline constexpr int kSidebarPodcastCategory = 3;
inline constexpr int kSidebarPhotoCategory = 4;

class Sidebar final : public QWidget {
public:
    explicit Sidebar(bool english = false, QWidget* parent = nullptr);

    // sidebar.py:1223 selectCategory. Unknown, hidden or disabled categories
    // fall back to the first visible one (sidebar.py:1145).
    void selectCategory(int category, bool force_emit = false);
    int selectedCategory() const noexcept { return selected_; }

    // sidebar.py:1120 setEjectAvailable — the reference enables its eject
    // button; the port greys the state line because the eject itself stays in
    // the file menu until the sidebar action is wired.
    void setEjectAvailable(bool available);
    bool ejectAvailable() const;

    // sidebar.py:1179/1193/1206 — capability gates of the device.
    void setVideoVisible(bool visible);
    void setPodcastVisible(bool visible);
    void setPhotoVisible(bool visible);
    bool videoVisible() const { return video_visible_; }
    bool podcastVisible() const { return podcast_visible_; }
    bool photoVisible() const { return photo_visible_; }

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

    // sidebar.py:1214 resetLibraryCategory
    void resetLibraryCategory();

    // Rebuilds every label from the stored state (see the dynamic properties
    // "available" and "count" below).
    void retranslate(bool english);

    QPushButton* categoryButton(int category) const;
    std::function<void(int)> category_changed;

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    QString text(const char* german, const char* english) const;
    QString summaryText() const;
    QString tagFixText() const;
    QString tagFixTooltip() const;
    QString saveText() const;
    void applySelection();
    void refreshDeviceLabels();
    void refreshTagFixes();
    void ensureSelectedVisible();
    bool categoryShown(int category) const;
    bool categoryUsable(int category) const;
    int firstVisibleCategory() const;

    bool english_ = false;
    int selected_ = kSidebarMusicCategory;
    bool video_visible_ = true;
    bool podcast_visible_ = true;
    bool photo_visible_ = true;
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
    QLabel* eject_label_ = nullptr;
    QLabel* tag_fixes_label_ = nullptr;
    QLabel* save_label_ = nullptr;
    QPushButton* categories_[kSidebarCategoryCount] = {};
};

} // namespace deintunes::desktop::qt
