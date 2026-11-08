// SPDX-License-Identifier: MIT
// Read-only sync preview of the open device (reference: gui/syncReview.py and
// gui/syncSummary.py), composed from plan_podcast_slots and the episode files.
// The full sync setup lives here too: SyncSettingsDialog (QDialog) with the
// music mode, the podcast mode, the folder list and the mode explanation.
#include "sync_plan.hpp"
#include "podcast_plan.hpp"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <utility>

namespace deintunes::desktop::qt {
namespace {

// 1024-based size with one decimal, like the reference's formatter.
std::string human_bytes(std::uint64_t bytes) {
    constexpr double kKb = 1024.0;
    const auto value = static_cast<double>(bytes);
    const auto format = [](double number, const char* unit) {
        char buffer[32];
        std::snprintf(buffer, sizeof buffer, "%.1f %s", number, unit);
        return std::string(buffer);
    };
    if (value >= kKb * kKb * kKb) return format(value / (kKb * kKb * kKb), "GB");
    if (value >= kKb * kKb) return format(value / (kKb * kKb), "MB");
    if (value >= kKb) return format(value / kKb, "KB");
    return std::to_string(bytes) + (bytes == 1 ? " Byte" : " Bytes");
}

std::uint64_t device_size_of(const std::vector<DevicePodcastTrack>& tracks, std::uint32_t track_id) {
    for (const auto& track : tracks)
        if (track.track_id == track_id) return track.size_bytes;
    return 0;
}

// File size of a downloaded episode; 0 when the path is empty or gone.
std::uint64_t downloaded_size(const PodcastEpisode& episode, bool& present) {
    present = false;
    if (episode.downloaded_path.empty()) return 0;
    std::error_code error;
    const std::filesystem::path file(episode.downloaded_path);
    if (!std::filesystem::is_regular_file(file, error) || error) return 0;
    present = true;
    const auto size = std::filesystem::file_size(file, error);
    return error ? 0 : static_cast<std::uint64_t>(size);
}

std::string item_title(const PodcastEpisode& episode) {
    return episode.title.empty() ? episode.guid : episode.title;
}

} // namespace

std::size_t SyncPlan::count(SyncPlanItem::Action action) const {
    std::size_t total = 0;
    for (const auto& item : items)
        if (item.action == action) ++total;
    return total;
}

SyncPlan plan_podcast_sync(const std::vector<PodcastFeed>& feeds,
                           const std::vector<DevicePodcastTrack>& tracks,
                           std::int64_t now, std::uint64_t free_bytes) {
    SyncPlan plan;
    plan.free_bytes = free_bytes;
    const auto planned = plan_podcast_slots(feeds, tracks, now);
    // The preview keeps the planner's order: the removals first, then the
    // additions, so it reads like the list the reference confirms.
    for (const auto& entry : planned.remove) {
        if (entry.feed >= feeds.size() || entry.episode >= feeds[entry.feed].episodes.size()) continue;
        const auto& feed = feeds[entry.feed];
        const auto& episode = feed.episodes[entry.episode];
        SyncPlanItem item;
        item.action = SyncPlanItem::Action::remove;
        item.show = feed.title;
        item.title = item_title(episode);
        if (episode.ipod_db_track_id) item.bytes = device_size_of(tracks, episode.ipod_db_track_id);
        plan.bytes_to_remove += item.bytes;
        plan.items.push_back(std::move(item));
    }
    for (const auto& entry : planned.add) {
        if (entry.feed >= feeds.size() || entry.episode >= feeds[entry.feed].episodes.size()) continue;
        const auto& feed = feeds[entry.feed];
        const auto& episode = feed.episodes[entry.episode];
        SyncPlanItem item;
        item.show = feed.title;
        item.title = item_title(episode);
        bool present = false;
        item.bytes = downloaded_size(episode, present);
        // A wanted episode that is not on disk stays off the device for now.
        item.action = present ? SyncPlanItem::Action::add : SyncPlanItem::Action::skip;
        if (present) plan.bytes_to_add += item.bytes;
        plan.items.push_back(std::move(item));
    }
    // Removals free their space before the additions need it.
    plan.fits = plan.bytes_to_add <= plan.free_bytes + plan.bytes_to_remove;
    return plan;
}

std::string sync_plan_summary(const SyncPlan& plan, bool english) {
    if (!plan.error.empty()) return plan.error;
    const auto pick = [english](const char* german, const char* english_text) {
        return std::string(english ? english_text : german);
    };
    std::string out = std::to_string(plan.count(SyncPlanItem::Action::remove)) +
                      pick(" entfernen · ", " remove · ") +
                      std::to_string(plan.count(SyncPlanItem::Action::add)) +
                      pick(" übertragen · ", " transfer · ") +
                      std::to_string(plan.count(SyncPlanItem::Action::skip)) +
                      pick(" nicht geladen · ", " not downloaded · ") +
                      human_bytes(plan.bytes_to_add) + pick(" benötigt, ", " needed, ") +
                      human_bytes(plan.free_bytes + plan.bytes_to_remove) +
                      pick(" verfügbar", " available");
    if (!plan.fits && plan.count(SyncPlanItem::Action::add) != 0) {
        out += pick("\nDer Platz reicht nicht: die Übertragung würde abgelehnt.",
                    "\nNot enough space: the transfer would be refused.");
    }
    return out;
}

std::vector<std::string> sync_plan_lines(const SyncPlan& plan, bool english) {
    std::vector<std::string> lines;
    lines.reserve(plan.items.size());
    for (const auto& item : plan.items) {
        std::string line = item.action == SyncPlanItem::Action::remove
                               ? "- "
                               : item.action == SyncPlanItem::Action::add ? "+ " : "· ";
        if (!item.show.empty()) line += item.show + " — ";
        line += item.title;
        if (item.bytes != 0) line += " (" + human_bytes(item.bytes) + ")";
        if (item.action == SyncPlanItem::Action::skip)
            line += english ? " [not downloaded]" : " [nicht heruntergeladen]";
        lines.push_back(std::move(line));
    }
    return lines;
}

namespace {

int music_index(SyncMode mode) {
    switch (mode) {
    case SyncMode::mirror: return 1;
    case SyncMode::session: return 2;
    case SyncMode::manual:
    default: return 0;
    }
}

int podcast_index(PodcastMode mode) {
    switch (mode) {
    case PodcastMode::mirror: return 1;
    case PodcastMode::session: return 2;
    case PodcastMode::rules: return 3;
    case PodcastMode::manual:
    default: return 0;
    }
}

SyncMode music_at(int index) {
    switch (index) {
    case 1: return SyncMode::mirror;
    case 2: return SyncMode::session;
    default: return SyncMode::manual;
    }
}

PodcastMode podcast_at(int index) {
    switch (index) {
    case 1: return PodcastMode::mirror;
    case 2: return PodcastMode::session;
    case 3: return PodcastMode::rules;
    default: return PodcastMode::manual;
    }
}

} // namespace

SyncSettingsDialog::SyncSettingsDialog(const DeviceSyncPolicy& policy, const QJsonArray& folders,
                                       bool english, BrowseCallback browse, QWidget* parent)
    : QDialog(parent), english_(english), browse_(std::move(browse)) {
    setObjectName(QStringLiteral("syncSettingsDialog"));
    auto* layout = new QVBoxLayout(this);

    auto* music_row = new QHBoxLayout();
    auto* music_label = new QLabel(this);
    music_label->setObjectName(QStringLiteral("syncMusicLabel"));
    music_mode_ = new QComboBox(this);
    music_mode_->setObjectName(QStringLiteral("syncMusicMode"));
    music_row->addWidget(music_label, 0);
    music_row->addWidget(music_mode_, 1);
    layout->addLayout(music_row);

    auto* podcast_row = new QHBoxLayout();
    auto* podcast_label = new QLabel(this);
    podcast_label->setObjectName(QStringLiteral("syncPodcastLabel"));
    podcast_mode_ = new QComboBox(this);
    podcast_mode_->setObjectName(QStringLiteral("syncPodcastMode"));
    podcast_row->addWidget(podcast_label, 0);
    podcast_row->addWidget(podcast_mode_, 1);
    layout->addLayout(podcast_row);

    auto* folders_label = new QLabel(this);
    folders_label->setObjectName(QStringLiteral("syncFoldersLabel"));
    layout->addWidget(folders_label);
    folder_list_ = new QListWidget(this);
    folder_list_->setObjectName(QStringLiteral("syncFolders"));
    folder_list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    layout->addWidget(folder_list_, 1);

    auto* folder_buttons = new QHBoxLayout();
    add_button_ = new QPushButton(this);
    add_button_->setObjectName(QStringLiteral("syncFolderAdd"));
    remove_button_ = new QPushButton(this);
    remove_button_->setObjectName(QStringLiteral("syncFolderRemove"));
    folder_buttons->addWidget(add_button_);
    folder_buttons->addWidget(remove_button_);
    folder_buttons->addStretch(1);
    layout->addLayout(folder_buttons);

    folders_hint_ = new QLabel(this);
    folders_hint_->setObjectName(QStringLiteral("syncFoldersHint"));
    folders_hint_->setWordWrap(true);
    folders_hint_->setEnabled(false);
    layout->addWidget(folders_hint_);

    explanation_ = new QLabel(this);
    explanation_->setObjectName(QStringLiteral("syncExplanation"));
    explanation_->setTextFormat(Qt::PlainText);
    explanation_->setWordWrap(true);
    explanation_->setEnabled(false);
    layout->addWidget(explanation_, 1);

    playlist_note_ = new QLabel(this);
    playlist_note_->setObjectName(QStringLiteral("syncPlaylistNote"));
    playlist_note_->setWordWrap(true);
    playlist_note_->setEnabled(false);
    layout->addWidget(playlist_note_);

    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons_->setObjectName(QStringLiteral("syncSettingsButtons"));
    layout->addWidget(buttons_);

    folders_ = normalize_media_folder_entries(folders);
    music_mode_->addItems(sync_dialog_music_modes(english_));
    podcast_mode_->addItems(sync_dialog_podcast_modes(english_));
    music_mode_->setCurrentIndex(music_index(policy.music));
    podcast_mode_->setCurrentIndex(podcast_index(policy.podcasts));

    connect(add_button_, &QPushButton::clicked, this, &SyncSettingsDialog::addFolder);
    connect(remove_button_, &QPushButton::clicked, this, &SyncSettingsDialog::removeFolder);
    connect(folder_list_, &QListWidget::itemSelectionChanged, this, [this] {
        const bool picked = folder_list_ != nullptr && !folder_list_->selectedItems().isEmpty();
        if (remove_button_ != nullptr) remove_button_->setEnabled(picked);
    });
    connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);

    retranslate();
}

void SyncSettingsDialog::retranslate() {
    setWindowTitle(sync_dialog_title(english_));
    if (auto* music_label = findChild<QLabel*>(QStringLiteral("syncMusicLabel")))
        music_label->setText(sync_dialog_music_label(english_));
    if (auto* podcast_label = findChild<QLabel*>(QStringLiteral("syncPodcastLabel")))
        podcast_label->setText(sync_dialog_podcasts_label(english_));
    if (auto* folders_label = findChild<QLabel*>(QStringLiteral("syncFoldersLabel")))
        folders_label->setText(sync_dialog_folders_label(english_));
    if (music_mode_ != nullptr) {
        const QSignalBlocker blocker(music_mode_);
        const int index = music_mode_->currentIndex();
        music_mode_->clear();
        music_mode_->addItems(sync_dialog_music_modes(english_));
        music_mode_->setCurrentIndex(index);
    }
    if (podcast_mode_ != nullptr) {
        const QSignalBlocker blocker(podcast_mode_);
        const int index = podcast_mode_->currentIndex();
        podcast_mode_->clear();
        podcast_mode_->addItems(sync_dialog_podcast_modes(english_));
        podcast_mode_->setCurrentIndex(index);
    }
    if (add_button_ != nullptr) add_button_->setText(sync_dialog_add_folder(english_));
    if (remove_button_ != nullptr) {
        remove_button_->setText(sync_dialog_remove_folder(english_));
        remove_button_->setEnabled(folder_list_ != nullptr && !folder_list_->selectedItems().isEmpty());
    }
    if (explanation_ != nullptr) explanation_->setText(sync_dialog_explanation(english_));
    if (playlist_note_ != nullptr) playlist_note_->setText(sync_dialog_playlist_note(english_));
    if (buttons_ != nullptr) {
        if (auto* cancel = buttons_->button(QDialogButtonBox::Cancel))
            cancel->setText(english_ ? QStringLiteral("Cancel") : QStringLiteral("Abbrechen"));
    }
    refreshFolders();
}

void SyncSettingsDialog::refreshFolders() {
    if (folder_list_ == nullptr) return;
    folder_list_->clear();
    for (const auto& entry : folders_)
        folder_list_->addItem(sync_dialog_folder_line(entry, english_));
    if (folders_hint_ != nullptr) {
        folders_hint_->setText(sync_dialog_no_folders_hint(english_));
        folders_hint_->setVisible(folders_.empty());
    }
    if (remove_button_ != nullptr) remove_button_->setEnabled(!folder_list_->selectedItems().isEmpty());
}

void SyncSettingsDialog::addFolder() {
    QString picked;
    if (browse_)
        picked = browse_();
    else
        picked = QFileDialog::getExistingDirectory(this, sync_dialog_add_folder(english_));
    if (picked.isEmpty()) return;
    const auto key = folder_key(picked);
    for (const auto& entry : folders_)
        if (folder_key(entry.directory) == key) return;
    MediaFolderEntry entry;
    entry.directory = QDir::cleanPath(QDir(picked).absolutePath());
    entry.recurse = true;
    entry.mediaTypes = media_type_order();
    folders_.push_back(entry);
    refreshFolders();
}

void SyncSettingsDialog::removeFolder() {
    if (folder_list_ == nullptr || folders_.empty()) return;
    const auto rows = folder_list_->selectionModel() != nullptr
                          ? folder_list_->selectionModel()->selectedRows()
                          : QModelIndexList{};
    std::vector<std::size_t> picked;
    for (const auto& index : rows)
        if (index.row() >= 0 && static_cast<std::size_t>(index.row()) < folders_.size())
            picked.push_back(static_cast<std::size_t>(index.row()));
    std::sort(picked.rbegin(), picked.rend());
    for (const auto row : picked) folders_.erase(folders_.begin() + static_cast<std::ptrdiff_t>(row));
    refreshFolders();
}

DeviceSyncPolicy SyncSettingsDialog::policy() const {
    DeviceSyncPolicy policy;
    policy.music = music_mode_ != nullptr ? music_at(music_mode_->currentIndex()) : SyncMode::manual;
    policy.podcasts = podcast_mode_ != nullptr ? podcast_at(podcast_mode_->currentIndex()) : PodcastMode::manual;
    policy.folders = folders_;
    return policy;
}

QJsonArray SyncSettingsDialog::folders() const {
    return media_folder_entries_to_settings(folders_);
}

} // namespace deintunes::desktop::qt


