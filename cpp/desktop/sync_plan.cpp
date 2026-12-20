// SPDX-License-Identifier: MIT
// Read-only sync preview of the open device (reference: gui/syncReview.py and
// gui/syncSummary.py), composed from plan_podcast_slots and the episode files.
// The full sync setup lives here too: SyncSettingsDialog (QDialog) with the
// music mode, the podcast mode, the folder list and the mode explanation.
#include "sync_plan.hpp"
#include "playlist_file.hpp"
#include "design.hpp"
#include "podcast_plan.hpp"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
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
    const auto file = path_from_utf8(episode.downloaded_path);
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
    resize(560, 328);
    auto* layout = new QVBoxLayout(this);
    constexpr int inset = style::design::SECTION_GAP;
    layout->setContentsMargins(inset, inset, inset, inset);
    layout->setSpacing(style::design::CONTENT_GAP);
    if (!parent) style::apply_theme(this, style::active_theme);

    auto* modes = new QFormLayout;
    modes->setHorizontalSpacing(16);
    modes->setVerticalSpacing(12);
    modes->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* music_label = new QLabel(this);
    music_label->setObjectName(QStringLiteral("syncMusicLabel"));
    music_mode_ = new QComboBox(this);
    music_mode_->setObjectName(QStringLiteral("syncMusicMode"));
    music_label->setBuddy(music_mode_);
    modes->addRow(music_label, music_mode_);

    auto* podcast_label = new QLabel(this);
    podcast_label->setObjectName(QStringLiteral("syncPodcastLabel"));
    podcast_mode_ = new QComboBox(this);
    podcast_mode_->setObjectName(QStringLiteral("syncPodcastMode"));
    podcast_label->setBuddy(podcast_mode_);
    modes->addRow(podcast_label, podcast_mode_);
    layout->addLayout(modes);

    auto* folders_label = new QLabel(this);
    folders_label->setObjectName(QStringLiteral("syncFoldersLabel"));
    folder_list_ = new QListWidget(this);
    folder_list_->setObjectName(QStringLiteral("syncFolders"));
    folder_list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    folder_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    folder_list_->setTextElideMode(Qt::ElideMiddle);
    folder_list_->setUniformItemSizes(true);
    folder_list_->setMinimumHeight(100);

    auto* folder_header = new QHBoxLayout;
    folder_header->setSpacing(style::design::CONTROL_GAP);
    folder_header->addWidget(folders_label);
    folder_header->addStretch(1);
    add_button_ = new QPushButton(this);
    add_button_->setObjectName(QStringLiteral("syncFolderAdd"));
    remove_button_ = new QPushButton(this);
    remove_button_->setObjectName(QStringLiteral("syncFolderRemove"));
    folder_header->addWidget(add_button_);
    folder_header->addWidget(remove_button_);
    layout->addLayout(folder_header);
    layout->addWidget(folder_list_, 1);

    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons_->setObjectName(QStringLiteral("syncSettingsButtons"));
    buttons_->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("syncSettingsAccept"));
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
    if (buttons_ != nullptr) {
        if (auto* cancel = buttons_->button(QDialogButtonBox::Cancel))
            cancel->setText(english_ ? QStringLiteral("Cancel") : QStringLiteral("Abbrechen"));
    }
    refreshFolders();
}

void SyncSettingsDialog::refreshFolders() {
    if (folder_list_ == nullptr) return;
    folder_list_->clear();
    for (const auto& entry : folders_) {
        auto* item = new QListWidgetItem(sync_dialog_folder_line(entry, english_), folder_list_);
        item->setToolTip(item->text());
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


