// SPDX-License-Identifier: MIT
#include "window.hpp"
#include "sidebar_button.hpp"
#include "itunes_library.hpp"
#include "window_support.hpp"
#include "album_header.hpp"
#include "page_title_label.hpp"
#include "search_field.hpp"
#include "library_groups.hpp"
#include "user_error.hpp"
#include "deintunes/ipod/device_integrity.hpp"
#include "deintunes/ipod/device_prefs.hpp"
#include "deintunes/ipod/photo_database.hpp"
#include "deintunes/ipod/smart_evaluation.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "playlist_store.hpp"
#include "backup_store.hpp"
#include "background_operation.hpp"
#include "library_backup.hpp"
#include "chapter_timeline.hpp"
#include "playlist_rules_dialog.hpp"
#include "smart_rules.hpp"
#include "smart_selection.hpp"
#include "smart_library.hpp"
#include "track_field_help.hpp"
#include "design.hpp"
#include "device_scan.hpp"
#include "flow_layout.hpp"
#include "host_index.hpp"
#include "item_delegate.hpp"
#include "library_sync.hpp"
#include "library_sync_exec.hpp"
#include "local_player.hpp"
#include "playback_store.hpp"
#include "playlist_file.hpp"
#include "photo_image.hpp"
#include "podcast_plan.hpp"
#include "podcast_download.hpp"
#include "podcast_row_delegate.hpp"
#include "podcast_artwork.hpp"
#include "podcast_search.hpp"
#include "podcast_store.hpp"
#include "podcast_sync.hpp"
#include "storage_report.hpp"
#include "subscription_import.hpp"
#include "storage_breakdown.hpp"
#include "storage_trim.hpp"
#include "file_tags.hpp"
#include "sync_plan.hpp"
#include "sync_playlist_commit.hpp"
#include "sync_playlist_files.hpp"
#include "sync_playlist_planner.hpp"
#include <algorithm>
#include <limits>
#include <set>
#include <tuple>
#include <fstream>
#include <QActionGroup>
#include <fstream>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QCryptographicHash>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QGridLayout>
#include <QFrame>
#include <QSpinBox>
#include <QStringList>
#include <QSysInfo>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QEvent>
#include <QEventLoop>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QMimeData>
#include <QSet>
#include <QUrl>
#include <QFont>
#include "deintunes/ipod/artwork_preview.hpp"
#include "deintunes/ipod/eject.hpp"
#include "deintunes/ipod/media_removal.hpp"
#include "host_index_writer.hpp"
#include <QHeaderView>
#include <QHash>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <ctime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLibraryInfo>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QProgressBar>
#include <QTableWidget>
#include <QProgressDialog>
#include <future>
#include <mutex>
#include <QPushButton>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QSaveFile>
#include <QScopeGuard>
#include <QKeyEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QStandardPaths>
#include <QSlider>
#include <QStackedWidget>
#include <QToolButton>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QTableView>
#include <QTreeView>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QDateTime>
#include <ctime>

namespace deintunes::desktop::qt {
namespace {
class PhotoPreview final : public QLabel {
protected:
    void paintEvent(QPaintEvent* event) override {
        const auto image = pixmap();
        if (image.isNull()) {
            QLabel::paintEvent(event);
            return;
        }
        QRect target(QPoint{}, image.size().scaled(contentsRect().size(), Qt::KeepAspectRatio));
        target.moveCenter(contentsRect().center());
        QPainter painter(this);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(target, image);
    }
};

class SettingsSwitch final : public QCheckBox {
public:
    using QCheckBox::QCheckBox;
    QSize sizeHint() const override {
        return {fontMetrics().horizontalAdvance(text()) + 44, style::design::CONTROL_HEIGHT_MD};
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    bool hitButton(const QPoint& position) const override { return rect().contains(position); }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setFont(font());
        const QRect track(width() - 34, (height() - 18) / 2, 32, 18);
        const QColor fill(!isEnabled() || !isChecked() ? style::border_default() : style::accent());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(track, 9, 9);
        painter.setBrush(isEnabled() ? QColor(Qt::white) : QColor(style::text_disabled()));
        painter.drawEllipse(QRect(track.left() + (isChecked() ? 16 : 2), track.top() + 2, 14, 14));
        if (hasFocus()) {
            painter.setPen(QColor(style::accent()));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(track.adjusted(-2, -2, 1, 2), 11, 11);
        }
        painter.setPen(QColor(isEnabled() ? style::text_primary() : style::text_disabled()));
        painter.drawText(rect().adjusted(0, 0, -44, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
    }
};
// World-class control hygiene: every button leaves here focus-free (no hard
// dotted focus rectangle on click), with a readable minimum size and an
// elided tooltip so long labels never clip silently.
inline QPushButton* make_button(QWidget* parent = nullptr, const QString& text = {}) {
    auto* button = new QPushButton(text, parent);
    button->setFocusPolicy(Qt::NoFocus);
    button->setMinimumHeight(style::design::BUTTON_MIN_HEIGHT);
    // No forced min-width: long German labels ("Podcast-Abos aus Datei
    // wiederherstellen…") elide instead of clipping; short ones stay compact.
    button->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
    return button;
}
inline QPushButton* make_button(const char* name, QWidget* parent = nullptr, const QString& text = {}) {
    auto* button = make_button(parent, text);
    button->setObjectName(QString::fromLatin1(name));
    return button;
}
QString string(std::string_view value) { return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size())); }
QString optional(const std::optional<std::string>& value) { return value ? string(*value) : QString{}; }
QString path(const std::filesystem::path& value) {
#ifdef _WIN32
    return QString::fromStdWString(value.native());
#else
    return QString::fromUtf8(value.native());
#endif
}
std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().toStdString());
#endif
}
std::filesystem::path path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}
const char* categories_de[]{"Musik", "Podcasts", "Hörbücher", "Serien", "Filme", "Videos", "Playlists"};
const char* categories_en[]{"Music", "Podcasts", "Audiobooks", "TV Shows", "Movies", "Videos", "Playlists"};
std::optional<ipod::MediaKind> transfer_kind(MediaCategory category) {
    switch (category) {
    case MediaCategory::music: return ipod::MediaKind::music;
    case MediaCategory::podcasts: return ipod::MediaKind::podcast;
    case MediaCategory::audiobooks: return ipod::MediaKind::audiobook;
    case MediaCategory::movies: return ipod::MediaKind::movie;
    case MediaCategory::tv_shows: return ipod::MediaKind::tv_show;
    default: return {};
    }
}
QStringList transfer_files(const QMimeData* mime, ipod::MediaKind kind) {
    if (!mime) return {};
    QStringList files;
    for (const auto& url : mime->urls()) {
        if (!url.isLocalFile()) return {};
        const auto file = url.toLocalFile();
        const auto suffix = QFileInfo(file).suffix().toLower();
        const bool video = suffix == QLatin1String("mp4") || suffix == QLatin1String("m4v");
        if (video != ipod::is_video(kind) ||
            (!video && suffix != QLatin1String("mp3") && suffix != QLatin1String("m4a") &&
             suffix != QLatin1String("m4b"))) return {};
        files.append(file);
    }
    return files;
}

BackupOutcome run_backup(QWidget* parent, const QString& title, std::function<BackupOutcome()> operation) {
    try {
        return run_background_operation(parent, title, std::move(operation));
    } catch (const std::exception& error) {
        return {false, QString::fromUtf8(error.what()), {}};
    }
}
const std::string& podcast_episode_id(const PodcastEpisode& episode) {
    return episode.guid.empty() ? episode.audio_url : episode.guid;
}

QString podcast_page_title(PodcastPresentation mode, bool english) {
    switch (mode) {
    case PodcastPresentation::latest: return english ? QStringLiteral("Latest Podcasts") : QStringLiteral("Neueste Podcasts");
    case PodcastPresentation::loaded: return english ? QStringLiteral("Downloaded Podcasts") : QStringLiteral("Geladene Podcasts");
    case PodcastPresentation::unplayed: return english ? QStringLiteral("Unplayed Podcasts") : QStringLiteral("Ungespielte Podcasts");
    case PodcastPresentation::shows: return QStringLiteral("Podcasts");
    }
    return QStringLiteral("Podcasts");
}
// Position of "Podcasts" in those two lists; the PC's podcast row is the one row of
// "Auf diesem PC" that does not navigate a library index.
constexpr int kPodcastCategoryRow = 1;
// "Playlists" of that list: its content is the stored playlists, not a media scan.
constexpr int kPlaylistCategoryRow = 6;
// Audiobooks: the empty state files ".m4b" there instead of the video wording.
constexpr int kAudiobookCategoryRow = 2;
// The media-category rows the right sidebar's device categories map to: its "Musik"
// is the iPod's music and its "Videos" the iPod's videos (add_device_shortcuts lists
// them in the same order as the library pane).
constexpr int kMusicCategoryRow = 0;
constexpr int kVideoCategoryRow = 5;
// Episodes a PC show lists per page (localPodcastBrowser.py: the newest 50 with
// "Mehr laden"/"alle Folgen laden"). The device page lists every episode it holds.
constexpr int kPodcastPageEpisodes = 50;
}
namespace {
// The template's column sets (gui/widgets/MBListView.py:563-587), including the
// settings keys so a stored layout can carry the widths. Fields the snapshot lacks
// (track_number, rating, play_count_1, chapter_count, Description Text, size, bitrate,
// bookmark_time) stay out instead of appearing as empty columns.
using Column = TrackModel::Column;
using ColumnInfo = TrackModel::ColumnInfo;
using Content = TrackModel::Content;
const std::vector<ColumnInfo>& template_columns(Content content) {
    static const std::vector<ColumnInfo> music{
        {Column::title, "Titel", "Title", "Title", false},
        {Column::artist, "Interpret", "Artist", "Artist", false},
        {Column::album, "Album", "Album", "Album", false},
        {Column::genre, "Genre", "Genre", "Genre", false},
        {Column::year, "Jahr", "Year", "year", true},
        {Column::length, "Dauer", "Time", "length", true},
        {Column::date_added, "Hinzugefügt", "Date Added", "date_added", false},
    };
    static const std::vector<ColumnInfo> podcast{
        {Column::title, "Titel", "Title", "Title", false},
        {Column::artist, "Interpret", "Artist", "Artist", false},
        {Column::album, "Album", "Album", "Album", false},
        {Column::length, "Dauer", "Time", "length", true},
        {Column::date_released, "Veröffentlicht", "Release Date", "date_released", false},
        {Column::date_added, "Hinzugefügt", "Date Added", "date_added", false},
    };
    static const std::vector<ColumnInfo> audiobook{
        {Column::title, "Titel", "Title", "Title", false},
        {Column::artist, "Interpret", "Artist", "Artist", false},
        {Column::album, "Album", "Album", "Album", false},
        {Column::length, "Dauer", "Time", "length", true},
        {Column::date_added, "Hinzugefügt", "Date Added", "date_added", false},
    };
    static const std::vector<ColumnInfo> video{
        {Column::title, "Titel", "Title", "Title", false},
        {Column::artist, "Interpret", "Artist", "Artist", false},
        {Column::album, "Album", "Album", "Album", false},
        {Column::length, "Dauer", "Time", "length", true},
        {Column::media_type, "Medienart", "Media Type", "media_type", false},
        {Column::date_added, "Hinzugefügt", "Date Added", "date_added", false},
    };
    static const std::vector<ColumnInfo> playlist{
        {Column::position, "#", "#", "_pl_pos", true},
        {Column::title, "Titel", "Title", "Title", false},
        {Column::artist, "Interpret", "Artist", "Artist", false},
        {Column::album, "Album", "Album", "Album", false},
        {Column::genre, "Genre", "Genre", "Genre", false},
        {Column::year, "Jahr", "Year", "year", true},
        {Column::length, "Dauer", "Time", "length", true},
        {Column::date_added, "Hinzugefügt", "Date Added", "date_added", false},
    };
    switch (content) {
    case Content::podcast: return podcast;
    case Content::audiobook: return audiobook;
    case Content::video: return video;
    case Content::playlist: return playlist;
    case Content::music: break;
    }
    return music;
}

QString track_time(std::optional<std::uint64_t> duration_ms) {
    if (!duration_ms) return {};
    const auto seconds = *duration_ms / 1000;
    if (seconds >= 3600)
        return QStringLiteral("%1:%2:%3").arg(seconds / 3600)
            .arg((seconds / 60) % 60, 2, 10, QLatin1Char('0'))
            .arg(seconds % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'));
}
using detail::track_date;
int default_column_width(TrackModel::Column column) {
    // Roughly the template's width defaults; a layout stored in settings.json wins.
    switch (column) {
    case TrackModel::Column::artwork: return 44; // MBListView.py:647-649 (32 + 12)
    case TrackModel::Column::position: return 48;
    case TrackModel::Column::title: return 320;
    case TrackModel::Column::artist: return 190;
    case TrackModel::Column::album: return 200;
    case TrackModel::Column::genre: return 120;
    case TrackModel::Column::year: return 70;
    case TrackModel::Column::length: return 70;
    case TrackModel::Column::media_type: return 110;
    case TrackModel::Column::date_released: return 110;
    case TrackModel::Column::date_added: return 100;
    }
    return 120;
}

// The library page's filter (localMusicBrowser.py:212-220): the search field narrows
// the visible titles, case-insensitive, exactly like MBGridView.setSearchFilter
// (:148-151 - "items whose title contains query"). The album/artist list keeps its
// own column filter; both narrow the same proxy.
// The feed poll of the left pane doubles as the progress bar of the run it starts
// (podcastBrowser.py:2600 "Refreshing {v0} feeds…"): while "Alle Feeds aktualisieren" runs,
// the button paints the share it has finished, so the user sees how far it is and — with
// the running time in its label — how long it takes.
class FeedPollButton final : public QPushButton {
public:
    explicit FeedPollButton(QWidget* parent = nullptr) : QPushButton(parent) {
        setProperty(kProgressProperty, -1);
        // Same compact height as every other button on the page (28px via the
        // sheet's compact rule); the row centres it with stretches on both sides.
        setProperty("compact", true);
        setFocusPolicy(Qt::NoFocus);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    // -1 = no run, otherwise 0…1000 per mille of the running refresh.
    void setProgress(int per_mille) {
        const auto next = std::max(-1, std::min(1000, per_mille));
        if (next == progress_) return;
        progress_ = next;
        // Readable from the tests (the class stays private to this unit).
        setProperty(kProgressProperty, progress_);
        update();
    }
    int progress() const noexcept { return progress_; }
    static constexpr char kProgressProperty[] = "progressPerMille";

protected:
    void paintEvent(QPaintEvent* event) override {
        if (progress_ < 0) {
            QPushButton::paintEvent(event);
            return;
        }
        // A running poll: a calm muted face, the lighter wash is what is done.
        // Drawn here instead of by the sheet, so the progress stays readable while the
        // sheet's :disabled colours would grey it out. Focus never paints a hard
        // rectangle; the wash is the state.
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF shape = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const auto radius = static_cast<qreal>(style::design::CONTROL_RADIUS);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(QLatin1String(style::surface_raised())));
        painter.drawRoundedRect(shape, radius, radius);
        QPen frame(QColor(QLatin1String(style::accent())));
        frame.setWidthF(1.0);
        painter.setPen(frame);
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(shape, radius, radius);
        painter.setPen(Qt::NoPen);
        if (progress_ > 0) {
            painter.save();
            QPainterPath clip;
            clip.addRoundedRect(shape, radius, radius);
            painter.setClipPath(clip);
            painter.fillRect(QRectF(shape.left(), shape.top(),
                                    shape.width() * static_cast<qreal>(progress_) / 1000.0,
                                    shape.height()),
                             QColor(QLatin1String(style::accent())));
            painter.restore();
        }
        painter.setPen(QColor(QLatin1String(style::text_primary())));
        painter.setFont(font());
        painter.drawText(rect(), Qt::AlignCenter, text());
        if (progress_ > 0) {
            painter.save();
            QPainterPath clip; clip.addRoundedRect(shape, radius, radius);
            painter.setClipPath(clip);
            painter.setClipRect(QRectF(shape.left(), shape.top(),
                shape.width() * static_cast<qreal>(progress_) / 1000.0, shape.height()), Qt::IntersectClip);
            painter.setPen(QColor(style::primary_text()));
            painter.drawText(rect(), Qt::AlignCenter, text());
            painter.restore();
        }
    }

private:
    int progress_ = -1;
};

class LibraryProxy final : public QSortFilterProxyModel {
public:
    LibraryProxy(const LibraryGroupModel& groups, QObject* parent) : QSortFilterProxyModel(parent), groups_(groups) {}
    void setGroup(int id) {
        // A rebuild can reuse an id with different source rows.
        if (group_id_ < 0 && id < 0) return;
        beginFilterChange();
        group_id_ = id;
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
    }
    void setSearchText(const QString& text) {
        auto next = ipod::fold_unicode_text(text.trimmed().toStdU32String());
        if (search_ == next) return;
        beginFilterChange();
        search_ = std::move(next);
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
    }
    bool hasSearch() const { return !search_.empty(); }
protected:
    bool filterAcceptsRow(int row, const QModelIndex&) const override {
        if (group_id_ >= 0 && !groups_.contains(group_id_, row)) return false;
        const auto* model = static_cast<const TrackModel*>(sourceModel());
        return !hasSearch() || (model && model->matchesLibrarySearch(row, search_));
    }

private:
    const LibraryGroupModel& groups_;
    int group_id_ = -1;
    std::u32string search_;
};

// Subscription list of the library pane: cover, show title, author and the number of
// episodes per row (localPodcastBrowser.py lists the shows beside the episode list).
class LibraryPodcastDelegate final : public QStyledItemDelegate {
public:
    static constexpr int MetadataRole = Qt::UserRole + 60;
    // Upper bound of a row's width hint; the list stretches the row to its viewport width.
    static constexpr int kFitWidth = 180;
    explicit LibraryPodcastDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override {
        // A long title must not widen the row beyond the sidebar viewport.
        return QSize(kFitWidth, style::design::PODCAST_FEED_ROW_HEIGHT);
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        QStyleOptionViewItem background(option);
        initStyleOption(&background, index);
        // The cover is painted below at the row's own size; the style must not paint it as
        // well, a few pixels off (podcastShowDelegate.py:34-38, item_delegate.hpp).
        const auto icon = take_item_decoration(background);
        const bool selected = option.state & QStyle::State_Selected;
        if (selected || (option.state & QStyle::State_MouseOver))
            painter->fillRect(option.rect, QColor(selected ? style::selection() : style::surface_hover()));
        const auto area = option.rect.adjusted(10, 3, -6, -3);
        const QColor primary(style::text_primary());
        const QColor muted(style::text_secondary());
        constexpr int edge = style::design::PODCAST_FEED_ICON;
        const QRect tile(area.left(), option.rect.top() + (option.rect.height() - edge) / 2, edge, edge);
        (icon.isNull() ? PodcastRowDelegate::fallbackArtwork() : icon).paint(painter, tile);
        const int left = tile.right() + 9;
        if (selected) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor(style::accent()));
            painter->drawEllipse(QPoint(option.rect.left() + 5, area.center().y()), 3, 3);
            painter->restore();
        } else {
            painter->fillRect(left, option.rect.bottom(), area.right() - left + 1, 1, QColor(style::border_subtle()));
        }
        auto small = option.font;
        small.setPointSizeF(std::max(7.0, option.font.pointSizeF() - 1.0));
        const int text_width = std::max(0, area.right() - left + 1);
        const int kTitleHeight = area.height() / 2;

        painter->save();
        auto title_font = option.font;
        title_font.setWeight(selected ? QFont::DemiBold : QFont::Normal);
        painter->setFont(title_font);
        painter->setPen(primary);
        painter->drawText(QRect(left, area.top(), text_width, kTitleHeight),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(title_font).elidedText(
                              index.data(Qt::DisplayRole).toString(), Qt::ElideRight, text_width));
        painter->setFont(small);
        painter->setPen(muted);
        painter->drawText(QRect(left, area.top() + kTitleHeight, text_width,
                                std::max(0, area.height() - kTitleHeight)),
                          Qt::AlignLeft | Qt::AlignTop,
                          QFontMetrics(small).elidedText(index.data(MetadataRole).toString(),
                                                       Qt::ElideRight, text_width));
        painter->restore();
    }
};

// The heading reuses the sidebar's artwork. Its fallback is theme-dependent.
void refresh_series_cover(QLabel* cover, const QListWidget* shows) {
    if (!cover || cover->isHidden() || !shows) return;
    const auto* item = shows->currentItem();
    auto icon = item ? item->icon() : QIcon{};
    if (icon.isNull()) icon = PodcastRowDelegate::fallbackArtwork();
    cover->setPixmap(icon.pixmap(cover->size(), cover->devicePixelRatioF()));
}

} // namespace
TrackModel::TrackModel(QObject* parent) : QAbstractTableModel(parent), columns_(template_columns(content_)) {}
int TrackModel::rowCount(const QModelIndex& parent) const { return !parent.isValid() && rows_ ? static_cast<int>(rows_->size()) : 0; }
int TrackModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(columns_.size()); }
const LibraryTrack* TrackModel::track(int row) const {
    if (!snapshot_ || !rows_ || row < 0 || static_cast<std::size_t>(row) >= rows_->size()) return nullptr;
    const auto index = (*rows_)[static_cast<std::size_t>(row)];
    return index < snapshot_->tracks.size() ? &snapshot_->tracks[index] : nullptr;
}
std::shared_ptr<const LibraryTrack> TrackModel::retainTrack(int row) const {
    if (const auto* item = track(row)) return {snapshot_, item};
    return {};
}
bool TrackModel::matchesLibrarySearch(int row, std::u32string_view folded_query) const {
    if (!snapshot_ || !rows_ || row < 0 || static_cast<std::size_t>(row) >= rows_->size()) return false;
    const auto index = (*rows_)[static_cast<std::size_t>(row)];
    if (index >= snapshot_->search_keys.size()) return false;
    const auto& fields = snapshot_->search_keys[index].text;
    // The first three indexed fields are title, artist and album.
    return std::any_of(fields.begin(), fields.begin() + 3, [&](const auto& value) {
        return value && value->find(folded_query) != std::u32string::npos;
    });
}
void TrackModel::content(Content value) {
    if (value == content_) return;
    beginResetModel();
    content_ = value;
    rebuildColumns();
    endResetModel();
}
void TrackModel::setArtwork(bool enabled) {
    if (enabled == artwork_) return;
    beginResetModel();
    artwork_ = enabled;
    rebuildColumns();
    endResetModel();
}
void TrackModel::rebuildColumns() {
    // The thumbnail column comes first when `show_art_in_tracklist` is on
    // (MBListView.py:634-649); its header stays empty like the template's.
    columns_ = template_columns(content_);
    if (artwork_)
        columns_.insert(columns_.begin(), ColumnInfo{Column::artwork, "", "", "artwork", false});
}
int TrackModel::columnOf(Column column) const {
    for (int index = 0; index < static_cast<int>(columns_.size()); ++index)
        if (columns_[static_cast<std::size_t>(index)].column == column) return index;
    return -1;
}
QVariant TrackModel::data(const QModelIndex& index, int role) const {
    const auto row = track(index.row());
    if (!index.isValid() || !row || index.column() < 0 ||
        index.column() >= static_cast<int>(columns_.size()))
        return {};
    const auto& column = columns_[static_cast<std::size_t>(index.column())];
    if (role == Qt::DecorationRole && column.column == Column::artwork)
        return artwork_for ? QVariant::fromValue(artwork_for(*row)) : QVariant{};
    if (role == Qt::TextAlignmentRole && column.numeric)
        return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
    if (role != Qt::DisplayRole) return {};
    switch (column.column) {
    case Column::artwork: return {}; // the thumbnail arrives through DecorationRole
    case Column::position: return index.row() + 1;
    case Column::title: return optional(row->title);
    case Column::artist: return optional(row->artist);
    case Column::album: return optional(row->album);
    case Column::genre: return optional(row->genre);
    case Column::year: {
        const auto date = track_date(row->date_released_mac);
        return date.isValid() ? QVariant(date.year()) : QVariant{};
    }
    case Column::length: return track_time(row->duration_ms);
    case Column::media_type:
        // The template shows the media type as a word (format_media_type); the port's
        // category is exactly that classification.
        if (row->category >= MediaCategory::unknown) return {};
        return QString::fromUtf8(english_ ? categories_en[static_cast<int>(row->category)]
                                          : categories_de[static_cast<int>(row->category)]);
    case Column::date_released: {
        const auto date = track_date(row->date_released_mac);
        return date.isValid() ? QVariant(date.toString(english_ ? QStringLiteral("d MMM yyyy") : QStringLiteral("dd.MM.yyyy"))) : QVariant{};
    }
    case Column::date_added: {
        const auto date = track_date(row->date_added_mac);
        return date.isValid() ? QVariant(date.toString(english_ ? QStringLiteral("d MMM yyyy") : QStringLiteral("dd.MM.yyyy"))) : QVariant{};
    }
    }
    return {};
}
QVariant TrackModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || section < 0 ||
        section >= static_cast<int>(columns_.size()))
        return {};
    const auto& column = columns_[static_cast<std::size_t>(section)];
    if (role == Qt::TextAlignmentRole)
        return static_cast<int>((column.numeric ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    if (role != Qt::DisplayRole) return {};
    return QString::fromUtf8(english_ ? column.english : column.german);
}
Qt::ItemFlags TrackModel::flags(const QModelIndex& index) const {
    const auto* item = index.isValid() ? track(index.row()) : nullptr;
    if (!item) return Qt::NoItemFlags;
    auto flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (snapshot_ && snapshot_->host_index && item->local_path) flags |= Qt::ItemIsDragEnabled;
    return flags;
}
QStringList TrackModel::mimeTypes() const { return {QStringLiteral("text/uri-list")}; }
QMimeData* TrackModel::mimeData(const QModelIndexList& indexes) const {
    if (!snapshot_ || !snapshot_->host_index) return nullptr;
    QList<QUrl> urls;
    QSet<int> rows;
    for (const auto& index : indexes) {
        if (rows.contains(index.row())) continue;
        rows.insert(index.row());
        const auto* item = track(index.row());
        if (item && item->local_path) urls.append(QUrl::fromLocalFile(path(*item->local_path)));
    }
    if (urls.isEmpty()) return nullptr;
    auto* mime = new QMimeData;
    mime->setUrls(urls);
    return mime;
}
void TrackModel::sort(int column, Qt::SortOrder order) {
    if (!requestSort || column < 0 || column >= static_cast<int>(columns_.size())) return;
    // The reader sorts by these keys; every other column keeps the source order.
    auto key = TrackSort::source_order;
    switch (columns_[static_cast<std::size_t>(column)].column) {
    case Column::title: key = TrackSort::title; break;
    case Column::artist: key = TrackSort::artist; break;
    case Column::album: key = TrackSort::album; break;
    case Column::length: key = TrackSort::duration; break;
    case Column::year:
    case Column::date_released: key = TrackSort::date_released; break;
    case Column::date_added: key = TrackSort::date_added; break;
    default: break;
    }
    requestSort(key, order);
}
void TrackModel::replace(std::shared_ptr<const LibrarySnapshot> snapshot, std::shared_ptr<const std::vector<std::size_t>> rows) {
    beginResetModel();
    playlist_base_.reset();
    playlist_positions_.clear();
    playlist_payload_ = QJsonObject{};
    playlist_index_.clear();
    snapshot_ = std::move(snapshot);
    rows_ = std::move(rows);
    endResetModel();
}
void TrackModel::clearLocalPlaylist() {
    if (!playlist_base_) return;
    beginResetModel();
    rows_ = std::move(playlist_base_);
    playlist_positions_.clear();
    playlist_payload_ = QJsonObject{};
    endResetModel();
}
std::pair<qsizetype, qsizetype> TrackModel::localPlaylistPosition(int row) const {
    if (row < 0 || static_cast<std::size_t>(row) >= playlist_positions_.size()) return {-1, -1};
    return playlist_positions_[row];
}
void TrackModel::setLocalPlaylist(const QJsonObject& payload) {
    if (!snapshot_ || !snapshot_->host_playlist_projection || !rows_) return;
    if (playlist_base_ && playlist_payload_ == payload) return;
    // Index the complete PC selection once. Switching lists must not look up
    // tracks in the previously selected playlist or copy the recordings.
    if (playlist_index_.empty()) {
        const auto& base = playlist_base_ ? *playlist_base_ : *rows_;
        playlist_index_.reserve(base.size());
        for (auto index : base) {
            const auto& track = snapshot_->tracks.at(index);
            if (track.local_path) playlist_index_.emplace(PlaybackStore::key(*track.local_path), index);
            if (!track.episode_key.empty()) playlist_index_.emplace(track.episode_key, index);
        }
    }

    const auto local = payload.value("local_paths").toArray();
    const auto ordered = payload.value("itunes_members").toArray();
    auto rows = std::make_shared<std::vector<std::size_t>>();
    std::vector<std::pair<qsizetype, qsizetype>> positions;
    const auto append = [&](const std::string& key, qsizetype file, qsizetype member) {
        const auto found = playlist_index_.find(key);
        if (found == playlist_index_.end()) return;
        rows->push_back(found->second);
        positions.emplace_back(file, member);
    };
    // Mixed imports keep episode IDs and file paths in itunes_members. Pair
    // each file occurrence with its local_paths offset, in order. New local
    // additions can exist only in local_paths and follow the imported members.
    std::vector<bool> used(local.size());
    if (!ordered.isEmpty()) {
        QHash<QString, QList<qsizetype>> available;
        for (qsizetype i = 0; i < local.size(); ++i) available[local.at(i).toString()].append(i);
        for (qsizetype i = 0; i < ordered.size(); ++i) {
            const auto value = ordered.at(i).toString();
            if (value.startsWith("itunes:episode:")) {
                append(value.toStdString(), -1, i);
            } else if (auto match = available.find(value); match != available.end() && !match->isEmpty()) {
                const auto file = match->takeFirst();
                used[file] = true;
                append(PlaybackStore::key(fs_path(value)), file, i);
            }
        }
    }
    for (qsizetype i = 0; i < local.size(); ++i) {
        const auto file = local.at(i).toString();
        if (!used[i] && !file.isEmpty()) append(PlaybackStore::key(fs_path(file)), i, -1);
    }
    beginResetModel();
    if (!playlist_base_) playlist_base_ = rows_;
    rows_ = std::move(rows);
    playlist_positions_ = std::move(positions);
    playlist_payload_ = payload;
    endResetModel();
}
void TrackModel::language(bool english) {
    english_ = english;
    if (!columns_.empty())
        emit headerDataChanged(Qt::Horizontal, 0, static_cast<int>(columns_.size()) - 1);
}
SourceModel::SourceModel(QObject* parent) : QAbstractItemModel(parent) {}
QModelIndex SourceModel::index(int row, int column, const QModelIndex& parent) const {
    if (row < 0 || column < 0 || column >= 2 || (parent.isValid() && parent.column() != 0)) return {};
    if (!parent.isValid()) return snapshot_ && row == 0 ? createIndex(row, column, quintptr{1}) : QModelIndex{};
    if (parent.internalId() == 1 && row < 7) return createIndex(row, column, static_cast<quintptr>(row + 2));
    if (parent.internalId() == 8 && static_cast<std::size_t>(row) < playlists_.size()) return createIndex(row, column, static_cast<quintptr>(row + 9));
    return {};
}
QModelIndex SourceModel::parent(const QModelIndex& index) const {
    if (!index.isValid() || index.internalId() == 1) return {};
    if (index.internalId() <= 8) return createIndex(0, 0, quintptr{1});
    return createIndex(6, 0, quintptr{8});
}
int SourceModel::rowCount(const QModelIndex& parent) const {
    if (!snapshot_ || (parent.isValid() && parent.column() != 0)) return 0;
    if (!parent.isValid()) return 1;
    if (parent.internalId() == 1) return 7;
    return parent.internalId() == 8 ? static_cast<int>(playlists_.size()) : 0;
}
QVariant SourceModel::data(const QModelIndex& index, int role) const {
    if (!snapshot_ || !index.isValid()) return {};
    const auto id = index.internalId();
    if (role == Qt::FontRole && id == 1) { QFont font; font.setBold(true); return font; }
    if (role == Qt::TextAlignmentRole && index.column() == 1) return static_cast<int>(Qt::AlignRight | Qt::AlignVCenter);
    if (role != Qt::DisplayRole) return {};
    if (id == 1) return index.column() == 0 ? QVariant(snapshot_->host_index ? QString::fromUtf8(english_ ? "On This PC" : "Auf diesem PC") : QFileInfo(path(snapshot_->source_path)).fileName()) : QVariant(static_cast<qulonglong>(snapshot_->tracks.size()));
    if (id >= 2 && id <= 8) {
        if (index.column() == 0) return QString::fromUtf8(english_ ? categories_en[id - 2] : categories_de[id - 2]);
        // A media index contains no local playlist definitions. Unknown is not zero.
        if (snapshot_->host_index && id == 8) return {};
        return QVariant(static_cast<qulonglong>(counts_[id - 2]));
    }
    if (id >= 9 && id - 9 < playlists_.size()) {
        const auto& playlist = snapshot_->playlists[playlists_[id - 9]];
        return index.column() == 0 ? QVariant(optional(playlist.title)) : QVariant(static_cast<qulonglong>(playlist.track_ids.size()));
    }
    return {};
}
Qt::ItemFlags SourceModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) return Qt::NoItemFlags;
    if (snapshot_ && snapshot_->host_index && index.internalId() == 8) return Qt::NoItemFlags;
    return index.internalId() == 8 ? Qt::ItemIsEnabled : Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}
void SourceModel::replace(std::shared_ptr<const LibrarySnapshot> snapshot) {
    beginResetModel(); snapshot_ = std::move(snapshot); playlists_.clear(); counts_.fill(0);
    if (snapshot_) {
        for (const auto& row : snapshot_->tracks) if (row.category < MediaCategory::unknown) ++counts_[static_cast<std::size_t>(row.category)];
        for (std::size_t i = 0; i < snapshot_->playlists.size(); ++i) if (!snapshot_->playlists[i].master) playlists_.push_back(i);
        counts_[6] = playlists_.size();
    }
    endResetModel();
}
void SourceModel::language(bool english) { beginResetModel(); english_ = english; endResetModel(); }
LibraryFilter SourceModel::filter(const QModelIndex& index) const {
    LibraryFilter result;
    if (!snapshot_ || !index.isValid()) return result;
    const auto id = index.internalId();
    if (id >= 2 && id <= 7) result.category = static_cast<MediaCategory>(id - 2);
    else if (id >= 9 && id - 9 < playlists_.size()) result.playlist_id = snapshot_->playlists[playlists_[id - 9]].id;
    return result;
}
QModelIndex SourceModel::indexForFilter(const LibraryFilter& filter) const {
    const auto root = index(0, 0);
    if (filter.category && *filter.category < MediaCategory::unknown) return index(static_cast<int>(*filter.category), 0, root);
    if (filter.playlist_id && snapshot_) {
        for (std::size_t row = 0; row < playlists_.size(); ++row)
            if (snapshot_->playlists[playlists_[row]].id == *filter.playlist_id) return index(static_cast<int>(row), 0, index(6, 0, root));
    }
    return root;
}
Window::Window(bool english) : english_(english) {
    // settings.json must be read before anything asks the store for a value: the
    // media folders, the sync policy directory, the column widths and the badge
    // all come from it. Without this load a change made before the first load
    // (the chosen music folder) never reached the file.
    settings_store_.load();
    setObjectName("deintunesWindow");
    // settings_schema.py:271-272: the window opens with the last size, the schema's
    // 1280x720 when the file has none.
    resize(settings_store_.windowWidth(), settings_store_.windowHeight());
    setMinimumSize(720, 420);
    // ── menus (native/src/iopenpod/gui/widgets/podsyncHeader.py:36-133) ─────
    // Order, nesting and titles follow the reference; the labels themselves are
    // assigned in retranslate(). Entries whose feature is not ported stay
    // visible but disabled, so nothing pretends to succeed.
    // The menu bar is a plain widget of the header (podsyncHeader.py:31-33), not
    // the window menu bar of QMainWindow: window_layout.py:16 makes the header
    // the menu widget of the window.
    header_menus_ = new QMenuBar(this);
    header_menus_->setObjectName("headerMenus");
    header_menus_->setNativeMenuBar(false);
    auto file = header_menus_->addMenu(QString{}); file->setObjectName("fileMenu"); file_menu_ = file;
    // The bar follows iTunes (the reference's shell is an iTunes clone): Datei,
    // Bearbeiten, Podcast, Anzeige, Steuerung, then the port's device menu and Hilfe.
    // "Datei" keeps only commands this port has — burning a disc, Home sharing,
    // streaming, converting and printing have no counterpart and are not built.
    new_menu_ = file->addMenu(QString{}); new_menu_->setObjectName("newMenu");              // podsyncHeader.py:38
    new_playlist_ = new_menu_->addAction(QString{}); new_playlist_->setObjectName("newPlaylist");
    connect(new_playlist_, &QAction::triggered, this, &Window::createPlaylist);            // podsyncHeader.py:39
    new_smart_playlist_ = new_menu_->addAction(QString{}); new_smart_playlist_->setObjectName("newSmartPlaylist");
    connect(new_smart_playlist_, &QAction::triggered, this, &Window::createSmartPlaylist);   // :40
    // localPlaylists.py:365-367: the three rule templates below the two entries.
    preset_menu_ = new_menu_->addMenu(QString{}); preset_menu_->setObjectName("smartPlaylistPresets");
    for (const auto& preset : deintunes::desktop::qt::smart_playlist_preset_names()) {
        auto* action = preset_menu_->addAction(preset);
        action->setObjectName("smartPlaylistPreset");
        connect(action, &QAction::triggered, this,
                [this, preset] { createSmartPlaylistFromPreset(preset); });
    }
    file->addSeparator();
    add_files_ = file->addAction(QString{}); add_files_->setObjectName("addLibraryFiles");
    connect(add_files_, &QAction::triggered, this, [this] {                                // podsyncHeader.py:43
        QString start;
        if (host_snapshot_) start = QFileInfo(path(host_snapshot_->source_path)).absolutePath();
        else if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty()) start = portable + "/data/library";
        else start = QDir::homePath();
        const auto selected = QFileDialog::getOpenFileNames(this,
            text("Dateien zur Mediathek hinzufügen", "Add Files to the Library"), start,
            text("Medien (*.mp3 *.m4a *.m4b *.mp4 *.m4v);;Alle Dateien (*)",
                 "Media (*.mp3 *.m4a *.m4b *.mp4 *.m4v);;All files (*)"));
        if (!selected.isEmpty()) importFiles(selected);
    });
    auto* itunes_import = file->addAction(QString{});
    itunes_import->setObjectName("importItunesLibrary");
    connect(itunes_import, &QAction::triggered, this, [this] {
        const auto file = QFileDialog::getOpenFileName(this, text("iTunes-Mediathek importieren", "Import iTunes Library"),
            QStandardPaths::writableLocation(QStandardPaths::MusicLocation), QStringLiteral("iTunes (*.itl)"));
        if (!file.isEmpty()) importItunesLibrary(file);
    });
    auto* locate_music = file->addAction(QString{});
    locate_music->setObjectName("locateItunesMusic");
    connect(locate_music, &QAction::triggered, this, &Window::locateItunesMusic);
    import_ = file->addAction(QString{}); import_->setObjectName("importFolder");
    connect(import_, &QAction::triggered, this, [this] {                                   // podsyncHeader.py:44
        QString start;
        if (host_snapshot_) start = QFileInfo(path(host_snapshot_->source_path)).absolutePath();
        else if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty()) start = portable + "/data/library";
        else start = QDir::homePath();
        const auto selected = QFileDialog::getExistingDirectory(this,
            text("Ordner importieren", "Import Folder"), start,
            QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
        if (!selected.isEmpty()) {
            // A folder the user adds is also a media folder: otherwise the import is
            // visible once and the next start has nothing to reopen.
            rememberMusicFolder(selected);
            importFolder(selected);
        }
    });
    file->addSeparator();
    // iTunes' "Mediathek ▸": the maintenance commands, plus the port's two open commands
    // (the reference picks its sources up by itself, DESKTOP-PLAN.md §81).
    library_menu_ = file->addMenu(QString{}); library_menu_->setObjectName("libraryMenu");
    music_folders_ = library_menu_->addAction(QString{}); music_folders_->setObjectName("musicFolders");
    connect(music_folders_, &QAction::triggered, this, &Window::chooseMusicFolders);        // podsyncHeader.py:45
    auto* library_rescan = library_menu_->addAction(QString{});
    library_rescan->setObjectName("libraryRescanAction");
    library_rescan->setEnabled(false);
    connect(library_rescan, &QAction::triggered, this, &Window::rescanLibrary);
    library_maintenance_ = library_menu_->addAction(QString{}); library_maintenance_->setObjectName("libraryMaintenance");
    connect(library_maintenance_, &QAction::triggered, this, &Window::showLibraryMaintenance);
    library_menu_->addSeparator();
    open_ = library_menu_->addAction(QString{}); open_->setObjectName("openDatabase");
    open_->setShortcut(QKeySequence::Open);
    connect(open_, &QAction::triggered, this, &Window::chooseFile);
    open_pc_ = library_menu_->addAction(QString{}); open_pc_->setObjectName("openHostIndex");
    open_pc_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O));
    connect(open_pc_, &QAction::triggered, this, &Window::chooseHostIndex);
    // iTunes' "Geräte ▸": the two device commands that are library-wide rather than
    // category-level. They are created further down with the other device operations
    // (their enabled state is the device state).
    devices_menu_ = file->addMenu(QString{}); devices_menu_->setObjectName("devicesMenu");
    file->addSeparator();
    // iTunes keeps "Podcast abonnieren…" in the file menu (Strg+U); the episode-level
    // commands live in the top-level "Podcast" menu.
    podcast_subscribe_ = file->addAction(QString{}); podcast_subscribe_->setObjectName("podcastSubscribeAction");
    podcast_subscribe_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_U));
    connect(podcast_subscribe_, &QAction::triggered, this, &Window::subscribePodcast);
    file->addSeparator();
    exit_ = file->addAction(QString{}); exit_->setObjectName("quit"); exit_->setShortcut(QKeySequence::Quit); connect(exit_, &QAction::triggered, this, &QWidget::close);  // podsyncHeader.py:48
    auto edit = header_menus_->addMenu(QString{}); edit->setObjectName("editMenu"); edit_menu_ = edit;
    copy_ = edit->addAction(QString{}); copy_->setObjectName("copySelection"); copy_->setShortcut(QKeySequence::Copy); connect(copy_, &QAction::triggered, this, &Window::copySelection);
    auto* find = edit->addAction(QString{}); find->setObjectName("findInView"); find->setShortcut(QKeySequence::Find);
    connect(find, &QAction::triggered, this, [this] {
        QLineEdit* field = currentPage() == kPagePodcasts ? podcast_filter_ :
            currentPage() == kPageLibrary ? findChild<QLineEdit*>("libraryFilter") : search_;
        if (currentPage() == kPageLibrary && album_filter_->isVisible()) field = album_filter_;
        if (field && field->isVisible() && field->isEnabled()) { field->setFocus(Qt::ShortcutFocusReason); field->selectAll(); }
    });
    delete_selection_ = edit->addAction(QString{}); delete_selection_->setObjectName("deleteSelection");
    delete_selection_->setEnabled(false);
    connect(delete_selection_, &QAction::triggered, this, &Window::deleteSelection);
    playlist_menu_ = edit->addMenu(QString{}); playlist_menu_->setObjectName("playlistMenu");  // podsyncHeader.py:51
    playlist_rules_ = playlist_menu_->addAction(QString{}); playlist_rules_->setObjectName("playlistRules");
    connect(playlist_rules_, &QAction::triggered, this, &Window::editPlaylistRules);        // :52
    for (const bool edit_device : {false, true}) {
        auto* action = playlist_menu_->addAction(QString{});
        action->setObjectName(edit_device ? "devicePlaylistEdit" : "devicePlaylistInspect"); action->setEnabled(false);
        connect(action, &QAction::triggered, this, [this, edit_device] { inspectDevicePlaylist(edit_device); });
    }
    playlist_delete_ = playlist_menu_->addAction(QString{}); playlist_delete_->setObjectName("playlistDelete");
    playlist_delete_->setEnabled(false);                                                   // :53
    connect(playlist_delete_, &QAction::triggered, this, &Window::deletePlaylist);
    podcast_row_settings_ = edit->addAction(QString{}); podcast_row_settings_->setObjectName("podcastRowSettings");
    podcast_row_settings_->setCheckable(true);                                             // :54-55
    connect(podcast_row_settings_, &QAction::toggled, this, [this](bool shown) {
        // podsyncHeader.py:198-199: the entry toggles the settings strip of the selected
        // show. In the reference the browser is always on screen; here the strip lives on
        // the podcast page, so the entry brings that page to the front as well.
        if (!page_feed_settings_) return;
        if (shown) setPage(kPagePodcasts);
        page_feed_settings_->setVisible(shown);
        if (shown) page_feed_settings_->reload();
    });
    marked_menu_ = edit->addMenu(QString{}); marked_menu_->setObjectName("markedMenu");     // :56
    marked_check_ = marked_menu_->addAction(QString{}); marked_check_->setObjectName("markedCheck");
    // Disabled until a local index with a selection is open (podsyncHeader.py:244);
    // updatePlaylistActions() takes over from here.
    marked_check_->setEnabled(false);
    connect(marked_check_, &QAction::triggered, this, [this] { setLocalChecked(true); });   // :57
    marked_uncheck_ = marked_menu_->addAction(QString{}); marked_uncheck_->setObjectName("markedUncheck");
    marked_uncheck_->setEnabled(false);
    connect(marked_uncheck_, &QAction::triggered, this, [this] { setLocalChecked(false); }); // :58
    edit->addSeparator();
    playlist_add_ = edit->addAction(QString{}); playlist_add_->setObjectName("playlistAdd");
    playlist_add_->setEnabled(false);
    connect(playlist_add_, &QAction::triggered, this, &Window::addToPlaylist);
    playlist_remove_ = edit->addAction(QString{}); playlist_remove_->setObjectName("playlistRemove");
    playlist_remove_->setEnabled(false);
    connect(playlist_remove_, &QAction::triggered, this, &Window::removeFromPlaylist);
    index_remove_ = edit->addAction(QString{}); index_remove_->setObjectName("indexRemove");
    index_remove_->setEnabled(false);
    connect(index_remove_, &QAction::triggered, this, &Window::removeFromIndex);
    edit->addSeparator();
    settings_ = edit->addAction(QString{}); settings_->setObjectName("openSettings");      // :61
    connect(settings_, &QAction::triggered, this, [this] { setPage(kPageSettings); });
    // ── "Podcast": iTunes has its own menu bar entry for the podcast commands, and the
    // port groups subscription and episode commands under Podcast.
    auto podcast = header_menus_->addMenu(QString{}); podcast->setObjectName("podcastMenu"); podcast_menu_ = podcast;
    podcast->addAction(podcast_subscribe_);
    // podsyncHeader.py:188-189 reads an OPML/iTunes XML; the entry now lives with the
    // podcast commands instead of the top of the file menu.
    podcast_import_ = podcast->addAction(QString{}); podcast_import_->setObjectName("podcastImport");
    connect(podcast_import_, &QAction::triggered, this, &Window::importPodcastSubscriptions);
    podcast_refresh_ = podcast->addAction(QString{}); podcast_refresh_->setObjectName("podcastRefreshAction");
    podcast_refresh_->setShortcut(QKeySequence(Qt::Key_F5));   // podsyncHeader.py:178
    connect(podcast_refresh_, &QAction::triggered, this, &Window::refreshAllPodcasts);
    podcast->addSeparator();
    podcast_download_ = podcast->addAction(QString{}); podcast_download_->setObjectName("podcastDownloadAction");
    connect(podcast_download_, &QAction::triggered, this, &Window::downloadPodcast);
    // podsyncHeader.py:196-197: the downloads list and its folder follow "Ausgewählte
    // Folgen laden".
    podcast_downloads_ = podcast->addAction(QString{}); podcast_downloads_->setObjectName("podcastDownloadsAction");
    connect(podcast_downloads_, &QAction::triggered, this, &Window::showPodcastDownloads);
    podcast_folder_ = podcast->addAction(QString{}); podcast_folder_->setObjectName("podcastFolderAction");
    connect(podcast_folder_, &QAction::triggered, this, &Window::openPodcastDownloadFolder);
    podcast->addSeparator();
    podcast_send_ = podcast->addAction(QString{}); podcast_send_->setObjectName("podcastSendAction");
    connect(podcast_send_, &QAction::triggered, this, &Window::sendPodcastToDevice);
    podcast_remove_ = podcast->addAction(QString{}); podcast_remove_->setObjectName("podcastRemoveAction");
    connect(podcast_remove_, &QAction::triggered, this, &Window::removePodcast);
    // The device path's counterpart: podcastTree.py:216-218 offers "Vom iPod entfernen…"
    // only in the tree's own context menu, so this action is parented to the window
    // instead of the Podcast menu — the reference's menu has no such entry.
    podcast_device_remove_ = new QAction(this);
    podcast_device_remove_->setObjectName(QStringLiteral("podcastDeviceRemoveAction"));
    connect(podcast_device_remove_, &QAction::triggered, this,
            &Window::removeSelectedPodcastEpisodes);
    // The reference has no storage entry in its podcast menu: its only entry is
    // "Podcast-Reiheneinstellungen" in the edit menu (podsyncHeader.py:54, :198-200),
    // which toggles the strip on the browser. The dock's button does the same there.
    podcast_apply_ = podcast->addAction(QString{}); podcast_apply_->setObjectName("podcastApplyAction");
    connect(podcast_apply_, &QAction::triggered, this, &Window::applyPodcastSlots);
    podcast->addSeparator();
    // "Podcastdarstellung ▸" (podsyncHeader.py:74) sits with the podcast commands; its
    // entries are added below, where they share the state with the page's buttons.
    podcast_view_menu_ = podcast->addMenu(QString{}); podcast_view_menu_->setObjectName("podcastViewMenu");
    auto view = header_menus_->addMenu(QString{}); view->setObjectName("viewMenu"); view_menu_ = view;
    overview_ = view->addAction(QString{}); overview_->setObjectName("viewOverview");        // podsyncHeader.py:63
    connect(overview_, &QAction::triggered, this, [this] {
        // podsyncHeader.py:63 navigate("Tracks"): the overview shows the tracks of the
        // library in front. The port's PC overview is its library page; with no source
        // at all the library page explains that no index is open.
        if (deviceRootOf(snapshot_)) showCategory(kSidebarMusicCategory);
        else if (snapshot_ && snapshot_->host_index) openLibraryCategory(kMusicCategoryRow);
        else setPage(kPageLibrary);
    });
    view_local_menu_ = view->addMenu(QString{}); view_local_menu_->setObjectName("viewLocalMenu");     // :66
    view_device_menu_ = view->addMenu(QString{}); view_device_menu_->setObjectName("viewDeviceMenu");  // :67
    for (int index = 0; index < kMediaCategoryCount; ++index) {
        auto local = view_local_menu_->addAction(QString{});                                 // :70
        local->setObjectName(QStringLiteral("viewLocal%1").arg(index));
        local->setEnabled(false);                                                            // needs an open PC index
        connect(local, &QAction::triggered, this, [this, index] { openLibraryCategory(index); });
        view_local_actions_[index] = local;
        auto device = view_device_menu_->addAction(QString{});                                // :71
        device->setObjectName(QStringLiteral("viewDevice%1").arg(index));
        device->setEnabled(false);                                                            // needs an open device
        connect(device, &QAction::triggered, this, [this, index] { openDeviceCategory(index); });
        view_device_actions_[index] = device;
    }
    show_duplicates_ = view->addAction(QString{});
    show_duplicates_->setObjectName(QStringLiteral("showDuplicateTracks"));
    connect(show_duplicates_, &QAction::triggered, this, &Window::showDuplicateTracks);
    // "Podcastdarstellung ▸" lives in the "Podcast" menu (created above); its entries are
    // filled here because they share the presentation state with the page's buttons.
    // One presentation at a time: the reference swaps its episode view
    // (podsyncHeader.py:201-202), so the two entries are exclusive and
    // "Podcastreihen" is the default.
    podcast_presentation_group_ = new QActionGroup(this);
    podcast_series_ = podcast_view_menu_->addAction(QString{}); podcast_series_->setObjectName("podcastSeries");
    podcast_series_->setCheckable(true);
    podcast_series_->setChecked(true);
    podcast_series_->setEnabled(false);
    podcast_presentation_group_->addAction(podcast_series_);
    podcast_latest_ = podcast_view_menu_->addAction(QString{}); podcast_latest_->setObjectName("podcastLatest");
    podcast_latest_->setCheckable(true);
    podcast_latest_->setEnabled(false);
    podcast_presentation_group_->addAction(podcast_latest_);
    // "Geladene Podcasts": the flat list of the episodes whose file is available - the
    // ones already loaded onto this PC or onto the device.
    podcast_loaded_ = podcast_view_menu_->addAction(QString{}); podcast_loaded_->setObjectName("podcastLoaded");
    podcast_loaded_->setCheckable(true);
    podcast_loaded_->setEnabled(false);
    podcast_presentation_group_->addAction(podcast_loaded_);
    // "Podcastreihen" keeps the feed's own order, "Neueste Podcasts" sorts the
    // episode list by date; the page's tree follows the same switch
    // (podsyncHeader.py:201-202, podcastTree.py:91). Choosing a presentation also
    // leaves the flat "Ungespielt" view, because they are three views of the same
    // catalogue rather than a filter on top of one of them. The page's two buttons and
    // the menu entries share these entry points.
    connect(podcast_series_, &QAction::triggered, this, &Window::showPodcastSeries);
    connect(podcast_latest_, &QAction::triggered, this, &Window::showPodcastLatest);
    connect(podcast_loaded_, &QAction::triggered, this, &Window::showPodcastLoaded);
    podcast_view_menu_->addSeparator();
    podcast_unplayed_ = podcast_view_menu_->addAction(QString{}); podcast_unplayed_->setObjectName("podcastUnplayed");
    podcast_unplayed_->setCheckable(true); podcast_unplayed_->setEnabled(false);
    // "Nur ungespielte Folgen" (localPodcastBrowser.py:53-55): the two episode
    // tables show only episodes the reference does not consider listened. The page
    // tree switches to the flat "Ungespielt" list, so its rows read like the
    // unplayed view (show name, episode, date, notes, length).
    connect(podcast_unplayed_, &QAction::toggled, this, [this](bool only) {
        if (podcast_episode_filter_) podcast_episode_filter_->unplayedOnly(only);
        if (podcast_tree_) podcast_tree_->unplayedOnly(only);
        setPodcastPresentation(
            only ? PodcastPresentation::unplayed
                 : (podcast_latest_ && podcast_latest_->isChecked()
                        ? PodcastPresentation::latest
                        : PodcastPresentation::shows));
        refreshPodcastViews();
    });
    // "Zähler bei Podcastreihen" (podsyncHeader.py:208-214): "Ungehört" or
    // "Noch nicht auf diesem iPod"; the choice is stored like the reference's
    // podsync_podcast_badge.
    podcast_badge_menu_ = podcast_view_menu_->addMenu(QString{});
    podcast_badge_menu_->setObjectName("podcastBadgeMenu");
    podcast_badge_unplayed_ = podcast_badge_menu_->addAction(QString{});
    podcast_badge_unplayed_->setObjectName("podcastBadgeUnplayed");
    podcast_badge_unplayed_->setCheckable(true);
    podcast_badge_not_transferred_ = podcast_badge_menu_->addAction(QString{});
    podcast_badge_not_transferred_->setObjectName("podcastBadgeNotTransferred");
    podcast_badge_not_transferred_->setCheckable(true);
    auto* badge_group = new QActionGroup(this);
    badge_group->setExclusive(true);
    badge_group->addAction(podcast_badge_unplayed_);
    badge_group->addAction(podcast_badge_not_transferred_);
    connect(podcast_badge_unplayed_, &QAction::triggered, this, [this] {
        applyPodcastBadge(QStringLiteral("unplayed"));
        settings_store_.setPodcastBadge(QStringLiteral("unplayed"));
        commitSettings();
    });
    connect(podcast_badge_not_transferred_, &QAction::triggered, this, [this] {
        applyPodcastBadge(QStringLiteral("not_transferred"));
        settings_store_.setPodcastBadge(QStringLiteral("not_transferred"));
        commitSettings();
    });
    view->addSeparator();
    // "Schnell-Buttons in Zeilen" (podsyncHeader.py:78-82): the compact episode card
    // shows its play/download button only while this is on; the row keeps "mehr"/
    // "weniger" either way (podcastBrowser.py:676-678). The choice lives in
    // settings.json (`podsync_quick_actions`).
    view_quick_actions_ = view->addAction(QString{});
    view_quick_actions_->setObjectName(QStringLiteral("viewQuickActions"));
    view_quick_actions_->setCheckable(true);
    view_quick_actions_->setChecked(settings_store_.quickActions());
    connect(view_quick_actions_, &QAction::toggled, this, [this](bool on) {
        settings_store_.setQuickActions(on);
        commitSettings();
        if (settings_quick_actions_) {
            QSignalBlocker block(settings_quick_actions_);
            settings_quick_actions_->setChecked(on);
        }
        applyQuickActionsSetting();
    });
    // "Erscheinungsbild": the reference offers Light and Dark. The port adds
    // "System" because Qt reports the OS colour scheme. Unlike the earlier port
    // state - which only flipped Qt's colour scheme while the sheet stayed dark -
    // the switch repaints the whole window from the chosen palette.
    auto scheme = view->addMenu(QString{}); scheme->setObjectName("themeMenu"); theme_menu_ = scheme; auto themeGroup = new QActionGroup(this); // :84
    for (int i = 0; i < 3; ++i) {
        auto action = scheme->addAction(QString{}); action->setObjectName(QStringLiteral("theme%1").arg(i)); action->setCheckable(true); themeGroup->addAction(action); action->setChecked(i == 0);
        theme_actions_[i] = action;
        connect(action, &QAction::triggered, this, [this, i] { applyTheme(i); });
    }
    auto language = view->addMenu(QString{}); language->setObjectName("languageMenu"); language_menu_ = language; auto languageGroup = new QActionGroup(this); // :85
    for (int i = 0; i < 2; ++i) {
        auto action = language->addAction(i ? "English" : "Deutsch"); action->setObjectName(QStringLiteral("language%1").arg(i)); action->setCheckable(true); languageGroup->addAction(action); action->setChecked(english == (i != 0));
        connect(action, &QAction::triggered, this, [this, i] { settings_language_->setCurrentIndex(i); });
    }
    auto playback = header_menus_->addMenu(QString{}); playback->setObjectName("playbackMenu"); playback_menu_ = playback;
    playback_play_ = playback->addAction(QString{}); playback_play_->setObjectName("playbackPlay");   // :92
    playback_play_->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Space));
    playback_play_->setEnabled(false);
    connect(playback_play_, &QAction::triggered, this, &Window::toggleOrStartPlayback);
    previous_track_ = playback->addAction(QString{}); previous_track_->setObjectName("playbackPrevious"); // :93
    previous_track_->setEnabled(false);
    connect(previous_track_, &QAction::triggered, this, &Window::playPrevious);
    next_track_ = playback->addAction(QString{}); next_track_->setObjectName("playbackNext");            // :94
    next_track_->setEnabled(false);
    connect(next_track_, &QAction::triggered, this, &Window::playNext);
    playback_pause_ = playback->addAction(QString{}); playback_pause_->setObjectName("playbackPause");
    playback_pause_->setEnabled(false);
    connect(playback_pause_, &QAction::triggered, this, &Window::togglePlaybackPause);
    playback_stop_ = playback->addAction(QString{}); playback_stop_->setObjectName("playbackStop");
    playback_stop_->setEnabled(false);
    connect(playback_stop_, &QAction::triggered, this, &Window::stopPlayback);
    playback->addSeparator();
    show_queue_ = playback->addAction(QString{});
    show_queue_->setObjectName("playbackQueue");
    show_queue_->setCheckable(true);
    enqueue_next_ = playback->addAction(QString{});
    enqueue_next_->setObjectName("playbackEnqueueNext");
    connect(enqueue_next_, &QAction::triggered, this, [this] { enqueueSelected(true); });
    enqueue_last_ = playback->addAction(QString{});
    enqueue_last_->setObjectName("playbackEnqueueLast");
    connect(enqueue_last_, &QAction::triggered, this, [this] { enqueueSelected(false); });

    auto device = header_menus_->addMenu(QString{}); device->setObjectName("deviceMenu"); device_menu_ = device;
    select_device_ = device->addAction(QString{}); select_device_->setObjectName("selectDevice");        // :96
    // The port looks for a mounted iPod itself (device_scan.hpp) instead of a
    // device service, so the entry stays available.
    connect(select_device_, &QAction::triggered, this, &Window::chooseDevice);
    rescan_device_ = device->addAction(QString{}); rescan_device_->setObjectName("rescanDevice");        // :98
    rescan_device_->setEnabled(false);
    connect(rescan_device_, &QAction::triggered, this, &Window::rescanDevice);
    device->addSeparator();
    manual_transfer_ = device->addAction(QString{}); manual_transfer_->setObjectName("manualTransfer");  // :100
    manual_transfer_->setEnabled(false);
    connect(manual_transfer_, &QAction::triggered, this, &Window::chooseManualTransfer);
    playlist_transfer_ = device->addAction(QString{}); playlist_transfer_->setObjectName("playlistTransfer"); // :102
    // The port's playlist-to-device path is the playlist sync review, the same
    // dialog the sidebar button opens.
    connect(playlist_transfer_, &QAction::triggered, this, &Window::showPlaylistSyncReview);
    playlist_transfer_->setEnabled(false);
    // Datei ▸ Geräte ▸ (iTunes): the sync preview and the device backups are the two
    // device commands that are about the library as a whole.
    sync_plan_ = devices_menu_->addAction(QString{}); sync_plan_->setObjectName("syncPlan");                // :103
    sync_plan_->setEnabled(false);
    connect(sync_plan_, &QAction::triggered, this, [this] {
        QString error;
        if (!showSyncSettingsDialog(&error) && !error.isEmpty()) statusBar()->showMessage(error);
    });
    backups_ = devices_menu_->addAction(QString{}); backups_->setObjectName("deviceBackups");               // :105
    // Plain file snapshots of the database files (backup_store.hpp); the
    // reference's content-addressable repository is not ported.
    backups_->setEnabled(false);
    connect(backups_, &QAction::triggered, this, &Window::showDeviceBackups);
    device->addSeparator();
    device_tools_menu_ = device->addMenu(QString{}); device_tools_menu_->setObjectName("deviceToolsMenu"); // :106
    storage_manage_ = device_tools_menu_->addAction(QString{}); storage_manage_->setObjectName("storageManagement"); // :107
    // Read-only report of the device's database files (databaseStorageBrowser.py).
    storage_manage_->setEnabled(false);
    connect(storage_manage_, &QAction::triggered, this, &Window::showStorageManagement);
    tag_normalize_ = device_tools_menu_->addAction(QString{}); tag_normalize_->setObjectName("normalizeTags");       // :108
    tag_normalize_->setEnabled(false);
    connect(tag_normalize_, &QAction::triggered, this, &Window::showTagNormalization);
    photos_ = device_tools_menu_->addAction(QString{}); photos_->setObjectName("openPhotos");             // :109
    photos_->setEnabled(false);
    connect(photos_, &QAction::triggered, this, [this] { setPage(kPagePhotos); });
    device_tools_menu_->addSeparator();
    // Port maintenance commands of the open device; the reference keeps the
    // same operations behind its storage and tag dialogs.
    device_info_ = device_tools_menu_->addAction(QString{}); device_info_->setObjectName("deviceInfo");
    device_info_->setEnabled(false);
    connect(device_info_, &QAction::triggered, this, &Window::showDeviceInfo);
    integrity_ = device_tools_menu_->addAction(QString{}); integrity_->setObjectName("deviceIntegrity");
    integrity_->setEnabled(false);
    connect(integrity_, &QAction::triggered, this, &Window::checkDeviceIntegrity);
    protect_itunes_ = device_tools_menu_->addAction(QString{}); protect_itunes_->setObjectName("protectITunes");
    protect_itunes_->setEnabled(false);
    connect(protect_itunes_, &QAction::triggered, this, &Window::protectITunes);
    commit_counts_ = device_tools_menu_->addAction(QString{}); commit_counts_->setObjectName("commitPlayCounts");
    commit_counts_->setEnabled(false);
    connect(commit_counts_, &QAction::triggered, this, &Window::commitPlayCounts);
    remove_track_ = device_tools_menu_->addAction(QString{}); remove_track_->setObjectName("removeTrack");
    remove_track_->setEnabled(false);
    connect(remove_track_, &QAction::triggered, this, &Window::removeSelectedTracks);
    track_edit_ = device_tools_menu_->addAction(QString{}); track_edit_->setObjectName("editTrackInfo");
    track_edit_->setEnabled(false);
    connect(track_edit_, &QAction::triggered, this, &Window::editSelectedTrack);
    device->addSeparator();
    eject_ = device->addAction(QString{}); eject_->setObjectName("ejectDevice");                          // :111
    eject_->setEnabled(false);
    connect(eject_, &QAction::triggered, this, &Window::ejectDevice);



    auto help = header_menus_->addMenu(QString{}); help->setObjectName("helpMenu"); help_menu_ = help;
    open_logs_ = help->addAction(QString{}); open_logs_->setObjectName("openLogFolder");                 // :115
    connect(open_logs_, &QAction::triggered, this, &Window::openLogFolder);
    help->addSeparator();
    about_ = help->addAction(QString{});
    about_->setObjectName("aboutDeinTunes");
    connect(about_, &QAction::triggered, this, [this] {
        QMessageBox dialog(QMessageBox::NoIcon, text("Über DeinTunes", "About DeinTunes"),
                           text("DeinTunes von Michael Förtsch", "DeinTunes by Michael Förtsch"),
                           QMessageBox::Ok, this);
        dialog.setInformativeText(text(
            "DeinTunes ist eine eigenständige Musik- und Podcast-Mediathek für Windows. "
            "Du kannst deine iTunes-Mediathek importieren, Musik abspielen und deinen iPod synchronisieren.\n\n"
            "Für die iPod-Unterstützung übernimmt DeinTunes Datenbankdefinitionen, Gerätemodelle und Coverformate "
            "aus iOpenPod 1.68.1 von John Gibbons (MIT).",
            "DeinTunes is an independent music and podcast library for Windows. "
            "You can import your iTunes library, play music and sync your iPod.\n\n"
            "For iPod support, DeinTunes uses database definitions, device model tables and artwork formats "
            "from iOpenPod 1.68.1 by John Gibbons (MIT)."));
        dialog.setDetailedText(text(
            "Die heutige Oberfläche und der Player sind in C++ und Qt 6 implementiert. "
            "Der iTunes-Import übernimmt auch Titel, Playlists und archivierte Podcastfolgen.\n\n"
            "Aus der iOpenPod-Referenz stammen außerdem Vorgaben für neue Datenbankeinträge und Konstanten für "
            "die iPod-Prüfsummen HASH58 und HASH72. Die C++-Implementierung von intelligenten Playlists und "
            "Podcast-Feeds folgt dem Verhalten der im Projekt gepflegten Python-Referenz.\n\n"
            "DeinTunes und iOpenPod stehen unter der MIT-Lizenz. Für Qt 6 gelten die LGPL v3 / GPL v3. "
            "Die Lizenztexte liegen im Windows-Paket neben DeinTunes.exe und im Ordner licenses.",
            "The current interface and player are implemented in C++ with Qt 6. "
            "The iTunes importer also brings in tracks, playlists and archived podcast episodes.\n\n"
            "The iOpenPod reference also supplies defaults for new database records and constants for "
            "the HASH58 and HASH72 iPod checksums. The C++ implementations of smart playlists and podcast feeds "
            "follow the behavior of the Python reference maintained in this project.\n\n"
            "DeinTunes and iOpenPod are MIT-licensed. Qt 6 is licensed under LGPL v3 / GPL v3. "
            "The Windows package includes the license texts alongside DeinTunes.exe and in the licenses folder."));
        dialog.exec();
    });
    // Every menu re-derives its states when it opens (podsyncHeader.py:125-126
    // aboutToShow -> refresh_menu_actions).
    for (QMenu* menu : {file, new_menu_, library_menu_, devices_menu_, edit, playlist_menu_,
                        marked_menu_, podcast, podcast_view_menu_, view, view_local_menu_,
                        view_device_menu_, playback, device, device_tools_menu_, help})
        connect(menu, &QMenu::aboutToShow, this, &Window::refreshMenuActions);
    // ── shell (window_layout.py:20-84, podsyncHeader.py:18-30) ─────────────
    // Reference order: a 48 px header with brand and menus, then the library
    // pane, the content pane with its location bar and the device pane (the
    // sidebar) on the right.
    // ── style layer (design.hpp carries the tokens of gui/styles.py and
    // themes/podsync-dark.json; nothing paints itself in this port) ───────
    // Install the final palette before building the pages. Otherwise the first
    // translation also restyles every control, even on a dark-mode launch.
    applyTheme(themeIndex());
    auto* header = new QWidget(this);
    header->setObjectName(QStringLiteral("podsyncHeader"));
    header->setFixedHeight(style::design::HEADER_HEIGHT);   // podsyncHeader.py:19
    auto* header_layout = new QHBoxLayout(header);
    header_layout->setContentsMargins(style::design::HEADER_MARGIN_H, style::design::HEADER_MARGIN_V,
                                      style::design::HEADER_MARGIN_H, style::design::HEADER_MARGIN_V); // podsyncHeader.py:22
    header_layout->setSpacing(style::design::HEADER_SPACING);  // podsyncHeader.py:23
    auto* brand = new QPushButton(QStringLiteral("DeinTunes"), header);
    brand->setObjectName(QStringLiteral("headerBrand"));
    brand->setCursor(Qt::PointingHandCursor);
    brand->setIconSize(QSize(24, 24));
    connect(brand, &QPushButton::clicked, this, [this] {
        findChild<QLineEdit*>("libraryFilter")->clear();
        openLibraryCategory(0);
        library_groups_->setCurrentIndex({});
        updateDeviceActions();
    });
    header_layout->addWidget(brand);
    // The menu bar sits in the header itself (podsyncHeader.py:31-33 adds it to
    // the header layout, window_layout.py:16 makes the header the menu widget).
    header_menus_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    header_layout->addWidget(header_menus_);
    // The player belongs below the content and only exists while a file is active.
    playback_bar_ = new QWidget(header);
    playback_bar_->setObjectName(QStringLiteral("playbackBar"));
    auto* playback_layout = new QHBoxLayout(playback_bar_);
    playback_layout->setContentsMargins(12, 4, 12, 4);
    playback_bar_->setFixedHeight(46);
    playback_layout->setSpacing(8);
    const auto make_transport = [&](const char* name, style::Symbol symbol) {
        auto* button = new QToolButton(playback_bar_);
        button->setObjectName(QString::fromLatin1(name));
        button->setIcon(style::symbol_icon(symbol));
        button->setIconSize(QSize(16, 16));
        button->setAccessibleName(QString::fromLatin1(name));
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        return button;
    };
    playback_previous_ = make_transport("playbackPrevious", style::Symbol::previous);
    playback_toggle_ = make_transport("playbackToggle", style::Symbol::play);
    playback_next_ = make_transport("playbackNext", style::Symbol::next);
    playback_layout->addWidget(playback_previous_);
    playback_layout->addWidget(playback_toggle_);
    playback_layout->addWidget(playback_next_);
    playback_artwork_ = new QLabel(playback_bar_);
    playback_artwork_->setObjectName(QStringLiteral("playbackArtwork"));
    playback_artwork_->setFixedSize(36, 36);
    playback_artwork_->setAlignment(Qt::AlignCenter);
    playback_layout->addWidget(playback_artwork_);
    auto* playback_meta = new QWidget(playback_bar_);
    auto* playback_meta_layout = new QVBoxLayout(playback_meta);
    playback_meta_layout->setContentsMargins(0, 0, 0, 0);
    playback_meta_layout->setSpacing(1);
    playback_meta->setMinimumWidth(160);
    playback_meta->setMaximumWidth(280);
    playback_meta->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    playback_title_ = new QLabel(playback_meta);
    playback_title_->setObjectName(QStringLiteral("playbackTitle"));
    playback_title_->setTextFormat(Qt::PlainText);
    playback_artist_ = new QLabel(playback_meta);
    playback_artist_->setObjectName(QStringLiteral("playbackArtist"));
    playback_artist_->setTextFormat(Qt::PlainText);
    playback_meta_layout->addWidget(playback_title_);
    playback_meta_layout->addWidget(playback_artist_);
    playback_title_->setMinimumWidth(0);
    playback_title_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    playback_artist_->setMinimumWidth(0);
    playback_artist_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    playback_layout->addWidget(playback_meta, 1);
    playback_position_ = new QLabel(playback_bar_);
    playback_position_->setObjectName(QStringLiteral("playbackPosition"));
    playback_position_->setTextFormat(Qt::PlainText);
    playback_position_->setText(QStringLiteral("–:––"));
    playback_layout->addWidget(playback_position_);
    playback_timeline_ = new QSlider(Qt::Horizontal, playback_bar_);
    playback_timeline_->setObjectName(QStringLiteral("playbackTimeline"));
    playback_timeline_->setRange(0, 1000);
    playback_timeline_->setValue(0);
    playback_timeline_->setMinimumWidth(80);
    playback_timeline_->setMaximumWidth(560);
    playback_timeline_->setFocusPolicy(Qt::NoFocus);
    playback_layout->addWidget(playback_timeline_, 1);
    playback_duration_ = new QLabel(playback_bar_);
    playback_duration_->setObjectName(QStringLiteral("playbackDuration"));
    playback_duration_->setTextFormat(Qt::PlainText);
    playback_duration_->setText(QStringLiteral("–:––"));
    playback_layout->addWidget(playback_duration_);
    playback_volume_ = new QSlider(Qt::Horizontal, playback_bar_);
    playback_volume_->setObjectName(QStringLiteral("playbackVolume"));
    playback_volume_->setRange(0, 100);
    playback_volume_->setValue(70);
    playback_volume_->setEnabled(false);
    playback_volume_->setAccessibleName(text("Lautstärke", "Volume"));
    playback_volume_->setFixedWidth(60);
    playback_volume_->setFocusPolicy(Qt::StrongFocus);
    playback_layout->addWidget(playback_volume_);
    connect(playback_volume_, &QSlider::valueChanged, this, [this](int value) {
        if (!player_ || !player_->active()) return;
        if (!player_->set_volume(value * 10)) {
            refreshPlaybackBar();
            statusBar()->showMessage(text("Die Lautstärke konnte nicht geändert werden.",
                                          "The volume could not be changed."), 5000);
            return;
        }
        settings_store_.setPlaybackVolume(value);
        // Dragging changes the real device immediately; save only the final
        // slider position instead of writing JSON on every mouse movement.
        if (!playback_volume_->isSliderDown()) commitSettings();
    });
    connect(playback_volume_, &QSlider::sliderReleased, this, [this] { commitSettings(); });
    auto* queue_button = make_transport("playbackQueueButton", style::Symbol::playlist);
    queue_button->setDefaultAction(show_queue_);
    queue_button->setFocusPolicy(Qt::StrongFocus);
    playback_layout->addWidget(queue_button);
    connect(playback_toggle_, &QToolButton::clicked, this, &Window::toggleOrStartPlayback);
    connect(playback_previous_, &QToolButton::clicked, this, &Window::playPrevious);
    connect(playback_next_, &QToolButton::clicked, this, &Window::playNext);
    connect(playback_timeline_, &QSlider::sliderReleased, this, [this] {
        if (playback_timeline_) seekPlayback(playback_timeline_->value());
    });
    playback_bar_->hide();
    header_layout->addStretch(1);
    // Connection indicator, right aligned (podsyncHeader.py:127-132).
    header_connection_ = new QLabel(header);
    header_connection_->setObjectName(QStringLiteral("headerConnection"));
    header_connection_->setAlignment(Qt::AlignCenter);
    header_layout->addWidget(header_connection_);

    auto body = new QWidget(this);
    auto shell = new QVBoxLayout(body);
    shell->setContentsMargins(0, 0, 0, 0); shell->setSpacing(0);
    shell->addWidget(header);
    auto* row = new QWidget;
    auto layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0); layout->setSpacing(0);
    shell->addWidget(row, 1);
    // ── library pane (window_layout.py:66, podsyncShell.py:10-48) ──────────
    auto* library_pane = new QWidget; library_pane->setObjectName(QStringLiteral("podsyncLibrary"));
    library_pane->setFixedWidth(style::design::LIBRARY_PANE_WIDTH);          // podsyncShell.py:15
    auto* library_layout = new QVBoxLayout(library_pane);
    library_layout->setContentsMargins(style::design::SIDEBAR_OUTER_MARGIN, style::design::SIDEBAR_OUTER_MARGIN,
                                       style::design::SIDEBAR_OUTER_MARGIN, style::design::SIDEBAR_OUTER_MARGIN); // podsyncShell.py:17
    library_layout->setSpacing(style::design::CONTROL_GAP);                  // podsyncShell.py:19
    // The pane has two faces: the seven PC categories and, after a click on "Podcasts",
    // the list of the subscribed shows with "↩ Bibliotheksübersicht" on top
    // (localPodcastBrowser.py keeps the show list beside the episode list).
    library_pane_stack_ = new QStackedWidget(library_pane);
    library_pane_stack_->setObjectName(QStringLiteral("libraryPaneStack"));
    connect(library_pane_stack_, &QStackedWidget::currentChanged, library_pane, [library_pane](int page) {
        library_pane->setFixedWidth(page == 1 ? style::design::PODCAST_PANE_WIDTH : style::design::LIBRARY_PANE_WIDTH);
    });
    auto* categories = new QWidget;
    auto* categories_layout = new QVBoxLayout(categories);
    categories_layout->setContentsMargins(0, 0, 0, 0);
    categories_layout->setSpacing(1);
    auto* local_header = new QLabel; local_header->setObjectName(QStringLiteral("librarySectionLocal"));
    local_header->setTextFormat(Qt::PlainText); categories_layout->addWidget(local_header);
    // "On this PC" lists the seven media categories of the local library
    // (podsyncHeader.py:70, sidebar.py:1062); clicking one navigates the open PC index.
    // The device categories live in the right sidebar only
    // (podsyncShell.add_device_shortcuts), so this pane has no second section.
    for (int index = 0; index < kMediaCategoryCount; ++index) {
        auto* row = new SidebarButton;
        row->setObjectName(QStringLiteral("libraryLocal%1").arg(index));
        row->setFlat(true); row->setCheckable(true); row->setFixedHeight(style::design::SIDEBAR_ROW_HEIGHT);
        row->setIcon(style::category_icon(index));
        row->setIconSize(QSize(style::design::SIDEBAR_ICON_SIZE, style::design::SIDEBAR_ICON_SIZE));
        row->setCursor(Qt::PointingHandCursor); row->setEnabled(false);
        connect(row, &QPushButton::clicked, this, [this, index] { openLibraryCategory(index); updateDeviceActions(); });
        categories_layout->addWidget(row);
    }
    categories_layout->addStretch(1);
    library_pane_stack_->addWidget(categories);                               // 0: categories
    auto* shows = new QWidget;
    auto* shows_layout = new QVBoxLayout(shows);
    shows_layout->setContentsMargins(0, 0, 0, 0);
    shows_layout->setSpacing(style::design::CONTROL_GAP);
    library_podcast_back_ = new SidebarButton(shows);
    library_podcast_back_->setObjectName(QStringLiteral("libraryPodcastBack"));
    library_podcast_back_->setFlat(true);
    library_podcast_back_->setCursor(Qt::PointingHandCursor);
    connect(library_podcast_back_, &QPushButton::clicked, this, [this] {
        showLibraryCategoriesPane();
        openLibraryCategory(kMusicCategoryRow);
    });
    shows_layout->addWidget(library_podcast_back_);
    auto* shows_header = new QLabel(shows);
    shows_header->setObjectName(QStringLiteral("libraryPodcastSection"));
    shows_header->setTextFormat(Qt::PlainText);
    shows_layout->addWidget(shows_header);
    auto* subscribe_from_sidebar = make_button("podcastPageSubscribe", shows);
    subscribe_from_sidebar->setProperty("compact", true);
    connect(subscribe_from_sidebar, &QPushButton::clicked, this, &Window::subscribePodcast);
    shows_layout->addWidget(subscribe_from_sidebar);
    library_podcast_shows_ = new QListWidget(shows);
    library_podcast_shows_->setObjectName(QStringLiteral("libraryPodcastShows"));
    library_podcast_shows_->setIconSize(QSize(style::design::PODCAST_FEED_ICON, style::design::PODCAST_FEED_ICON));
    library_podcast_shows_->setItemDelegate(new LibraryPodcastDelegate(library_podcast_shows_));
    library_podcast_shows_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    // All shows have the same row height, so the list
    // can lay them out once instead of asking the delegate per item.
    library_podcast_shows_->setUniformItemSizes(true);
    // The rows follow the viewport width and never scroll
    // sideways, because the delegate elides title, author and the episode count.
    library_podcast_shows_->setResizeMode(QListView::Adjust);
    library_podcast_shows_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    library_podcast_shows_->setTextElideMode(Qt::ElideRight);
    // The row under the cursor is drawn as well, so the list reacts before a click
    // (the delegate paints State_MouseOver as a light accent tint).
    library_podcast_shows_->setMouseTracking(true);
    library_podcast_shows_->setWordWrap(false);
    library_podcast_shows_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(library_podcast_shows_, &QWidget::customContextMenuRequested, this, [this](const QPoint& point) {
        const auto index = library_podcast_shows_->indexAt(point);
        if (!index.isValid() || !podcast_local_) return;
        if (!library_podcast_shows_->selectionModel()->isSelected(index))
            library_podcast_shows_->setCurrentRow(index.row());
        const auto shows = library_podcast_shows_->selectionModel()->selectedRows();
        QMenu menu(this);
        if (shows.size() > 1) {
            std::vector<PodcastRow> rows;
            for (const auto& show : shows) {
                const auto episodes = podcastRowsOfFeed(show.row());
                rows.insert(rows.end(), episodes.begin(), episodes.end());
            }
            auto* send = menu.addAction(text("Geladene Folgen aus %L1 Podcasts auf den iPod…",
                                              "Send downloads from %L1 shows to the iPod…").arg(shows.size()));
            send->setEnabled(!rows.empty() && deviceRootOf(device_snapshot_).has_value() &&
                             !busy_ && !transfer_->progress().active() && podcasts_ && !podcasts_->progress().active());
            addPodcastMembershipAction(&menu, index.row());
            if (menu.exec(library_podcast_shows_->viewport()->mapToGlobal(point)) == send)
                transferPodcastRows(std::move(rows), true);
            return;
        }
        addPodcastEpisodeActions(&menu, podcastRowsOfFeed(index.row()), index.row(), true);
        menu.exec(library_podcast_shows_->viewport()->mapToGlobal(point));
    });
    connect(library_podcast_shows_, &QListWidget::currentRowChanged, this,
            [this](int row) { selectPodcastShow(row); });
    shows_layout->addWidget(library_podcast_shows_, 1);
    // The feed poll of the PC catalogue goes below this list; placeFeedPoll() decides
    // where it sits (the device page carries it under its own list).
    podcast_pane_layout_ = shows_layout;
    library_pane_stack_->addWidget(shows);                                    // 1: subscriptions
    library_layout->addWidget(library_pane_stack_, 1);
    layout->addWidget(library_pane);
    // ── content pane (window_layout.py:56-62): location bar + page stack ────
    auto* content_pane = new QWidget; content_pane->setObjectName(QStringLiteral("contentPane"));
    auto* content_layout = new QVBoxLayout(content_pane);
    content_layout->setContentsMargins(0, 0, 0, 0); content_layout->setSpacing(0);
    // The thin breadcrumb bar above the pages ("Auf diesem PC › Podcasts") is gone: it
    // only repeated what the sidebar selection and the page title already name.
    // A running transfer gets a visible strip above the pages (transferStatus.py:10-45:
    // heading, message, bar, "Abbrechen"). The 12 px bar in the status bar was easy to
    // overlook - this one sits where the user starts the transfer and keeps its size
    // until the run is over.
    transfer_panel_ = new QFrame;
    transfer_panel_->setObjectName(QStringLiteral("transferPanel"));
    {
        auto* panel = new QVBoxLayout(transfer_panel_);
        panel->setContentsMargins(style::design::PAGE_MARGIN, 6, style::design::PAGE_MARGIN, 6);
        panel->setSpacing(style::design::CONTROL_GAP);
        auto* head = new QHBoxLayout;
        head->setContentsMargins(0, 0, 0, 0);
        head->setSpacing(8);
        transfer_heading_ = new QLabel;
        transfer_heading_->setObjectName(QStringLiteral("transferHeading"));
        transfer_heading_->setTextFormat(Qt::PlainText);
        head->addWidget(transfer_heading_);
        head->addStretch(1);
        transfer_cancel_ = new QPushButton;
        transfer_cancel_->setObjectName(QStringLiteral("transferCancel"));
        connect(transfer_cancel_, &QPushButton::clicked, this, [this] {
            if (transfer_ && transfer_->progress().active()) transfer_->cancel();
        });
        head->addWidget(transfer_cancel_);
        panel->addLayout(head);
        transfer_detail_ = new QLabel;
        transfer_detail_->setObjectName(QStringLiteral("transferDetail"));
        transfer_detail_->setTextFormat(Qt::PlainText);
        transfer_detail_->setWordWrap(true);
        panel->addWidget(transfer_detail_);
        transfer_bar_ = new QProgressBar;
        transfer_bar_->setObjectName(QStringLiteral("transferBar"));
        transfer_bar_->setTextVisible(true);
        transfer_bar_->setFormat(QStringLiteral("%p%"));
        transfer_bar_->setMinimumHeight(18);
        panel->addWidget(transfer_bar_);
    }
    transfer_panel_->hide();
    content_layout->addWidget(transfer_panel_);
    // Reference: self.sidebar (window_layout.py:43/84) sits right of the content
    // inside the scrollable device pane.
    sidebar_ = new Sidebar(english_);
    // The command group of the card drives the same slots as the Device menu
    // (sidebar.py:988-1020: deviceButton, eject_button, syncButton, :1009 rescan).
    sidebar_->select_device_activated = [this] { chooseDevice(); };
    sidebar_->rescan_device_activated = [this] { rescanDevice(); };
    sidebar_->sync_settings_activated = [this] {
        QString error;
        if (!showSyncSettingsDialog(&error) && !error.isEmpty()) statusBar()->showMessage(error);
    };
    sidebar_->eject_activated = [this] { ejectDevice(); };
    sidebar_->storage_manage_activated = [this] { showStorageManagement(); };
    auto* device_pane = new QScrollArea;                                   // window_layout.py:72
    device_pane->setObjectName(QStringLiteral("podsyncDevicePane"));
    device_pane->setWidgetResizable(true);
    device_pane->setFrameShape(QFrame::NoFrame);
    device_pane->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    device_pane->setFixedWidth(style::metrics::SIDEBAR_WIDTH + style::metrics::SCROLLBAR_W + 2);
    device_pane->setWidget(sidebar_);
    device_pane_ = device_pane;
    central_ = new QStackedWidget; central_->setObjectName(QStringLiteral("centralStack"));
    content_layout->addWidget(central_, 1);
    layout->addWidget(content_pane, 1);
    layout->addWidget(device_pane_);
    buildQueuePanel(shell);
    shell->addWidget(playback_bar_);

    // ── page 0: the device view (tree, table, filter, cover) ───────────────
    auto device_page = new QWidget; device_page->setObjectName(QStringLiteral("pageDevice"));
    device_page->setProperty("available", true);
    auto device_layout = new QVBoxLayout(device_page);
    device_layout->setContentsMargins(style::design::PAGE_MARGIN, style::design::SECTION_GAP,
                                     style::design::PAGE_MARGIN, style::design::CONTENT_GAP);
    device_layout->setSpacing(style::design::CONTROL_GAP);
    auto toolbar = new QWidget; auto top = new QHBoxLayout(toolbar);
    top->setContentsMargins(0, 0, 0, 0); top->setSpacing(style::design::CONTROL_GAP);
    heading_ = new PageTitleLabel; heading_->setObjectName("viewTitle"); heading_->setTextFormat(Qt::PlainText); heading_->setMinimumWidth(0); heading_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred); top->addWidget(heading_, 1);
    search_ = new SearchField;
    search_->setObjectName("librarySearch");
    search_->setMinimumWidth(160); search_->setMaximumWidth(240);
    top->addWidget(search_); device_layout->addWidget(toolbar);
    table_ = new QTableView; table_->setObjectName("trackTable"); tracks_ = new TrackModel(this); table_->setModel(tracks_); table_->setItemDelegate(new TrackRowDelegate(table_));
    table_->setSelectionBehavior(QAbstractItemView::SelectRows); table_->setSelectionMode(QAbstractItemView::ExtendedSelection); table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setFocusPolicy(Qt::NoFocus);
    table_->setAlternatingRowColors(false); table_->setShowGrid(false); table_->setWordWrap(false); table_->verticalHeader()->hide(); table_->verticalHeader()->setDefaultSectionSize(style::design::TEXT_ROW_HEIGHT);
    // The thumbnail size of the artwork column (MBListView.py:634-636: 32 px in a 44 px
    // column; the reference has no cover pane beside the list).
    table_->setIconSize(QSize(style::design::ART_THUMB_SIZE, style::design::ART_THUMB_SIZE));
    // Qt clamps every section to the header's minimum; the artwork column is 44 px
    // (MBListView.py:647-649), so the floor is 44 instead of the template's 48.
    table_->horizontalHeader()->setMinimumSectionSize(44); table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive); table_->horizontalHeader()->setStretchLastSection(false);
    // The column widths come from the settings file per content type (applyColumnLayout).
    table_->setContextMenuPolicy(Qt::CustomContextMenu); connect(table_, &QWidget::customContextMenuRequested, this, [this](const QPoint& point) {
        const auto index = table_->indexAt(point);
        if (!index.isValid()) return;
        // The row under the cursor becomes the selection, unless it is part of it
        // already (trackContextMenu.py selects the row and keeps a multi-selection).
        if (!table_->selectionModel()->isSelected(index)) {
            table_->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect |
                                                        QItemSelectionModel::Rows);
            table_->setCurrentIndex(index);
        }
        QMenu menu(this); menu.addAction(copy_);
        // The device's own content can leave the device from here: the reference ends
        // its track menu with "Remove N Track(s) from iPod" (trackContextMenu.py:261-272).
        if (snapshot_ && snapshot_->database && !snapshot_->host_index) {
            menu.addSeparator();
            menu.addAction(remove_track_);
        }
        menu.exec(table_->viewport()->mapToGlobal(point));
    });

    // The category trees are the port's navigation state, not a column of the device
    // view: the reference's browser shows the track list and its artwork, while the
    // categories come from the sidebar and the View menu. They are created with the
    // page as parent and stay hidden - a QSplitter would bring them back, because
    // setSizes() unhides every child that receives a non-zero size.
    tree_ = new QTreeView(device_page); tree_->setObjectName("sourceTree"); sources_ = new SourceModel(this); tree_->setModel(sources_); tree_->setHeaderHidden(true);
    tree_->hide();
    pc_tree_ = new QTreeView(device_page); pc_tree_->setObjectName("pcSourceTree"); pc_sources_ = new SourceModel(this); pc_tree_->setModel(pc_sources_); pc_tree_->setHeaderHidden(true);
    pc_tree_->hide();
    // The reference's browser is one list: the artwork belongs to the rows
    // (`show_art_in_tracklist`, MBListView.py:634-649), so the port has no cover pane
    // beside the table - that box in a box was the port's own invention.
    //
    // Playlist navigation belongs to its device. Track selection stays in the central table.
    device_playlists_ = sidebar_->playlistList();
    device_playlists_->setIconSize(QSize(18, 18));
    device_playlists_->setUniformItemSizes(true);
    // A side-pane list fits its rows: a horizontal scrollbar would hide the right-hand
    // part of a long playlist title (the layout gate's SCROLL-HORIZONTAL finding).
    device_playlists_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    device_playlists_->setTextElideMode(Qt::ElideRight);
    device_playlists_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(device_playlists_, &QWidget::customContextMenuRequested, this, [this](const QPoint& point) {
        auto* item = device_playlists_->itemAt(point);
        if (!item || !item->data(Qt::UserRole).isValid()) return;
        device_playlists_->setCurrentItem(item);
        QMenu menu(this);
        menu.addAction(text("Informationen…", "Get Info…"), this, [this] { inspectDevicePlaylist(false); });
        menu.addAction(text("Playlist bearbeiten…", "Edit Playlist…"), this, [this] { inspectDevicePlaylist(true); });
        menu.exec(device_playlists_->viewport()->mapToGlobal(point));
    });
    connect(device_playlists_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (item && item->data(Qt::UserRole).isValid()) inspectDevicePlaylist(false);
    });
    connect(device_playlists_, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item, QListWidgetItem*) {
        if (!item) return;
        const auto id = item->data(Qt::UserRole);
        if (!id.isValid()) return; // a section header, not a playlist
        openDevicePlaylist(id.toULongLong());
    });
    device_layout->addWidget(table_, 1);
    central_->addWidget(device_page); // kPageDevice

    // ── page 1: library list (reference mainContentStack index 0) ──────────
    // The port keeps one TrackModel for the open collection, so the page shows
    // that model instead of loading a second copy of the library.
    auto library_page = new QWidget; library_page->setObjectName(QStringLiteral("pageLibrary"));
    library_page->setProperty("available", true);
    auto page_layout = new QVBoxLayout(library_page);
    page_layout->setContentsMargins(style::design::PAGE_MARGIN, style::design::SECTION_GAP,
                                    style::design::PAGE_MARGIN, style::design::CONTENT_GAP);
    page_layout->setSpacing(style::design::CONTROL_GAP);
    auto* page_heading = new QWidget; page_heading->setObjectName(QStringLiteral("libraryHeading"));
    auto* heading_layout = new QHBoxLayout(page_heading);
    heading_layout->setContentsMargins(0, 0, 0, 0); heading_layout->setSpacing(12);
    album_back_ = new QPushButton(page_heading);
    album_back_->setObjectName(QStringLiteral("albumBack"));
    album_back_->hide();
    heading_layout->addWidget(album_back_, 1, Qt::AlignLeft);
    auto* library_title = new PageTitleLabel; library_title->setObjectName(QStringLiteral("libraryPageTitle"));
    library_title->setTextFormat(Qt::PlainText); library_title->setMinimumWidth(40);
    heading_layout->addWidget(library_title, 1); page_layout->addWidget(page_heading);
    auto* library_table = new QTableView; library_table->setObjectName(QStringLiteral("libraryTable"));
    // The table sits behind a proxy so the album/artist list can filter it
    // without touching the library query (the source model stays the one virtual
    // TrackModel of the open collection). The search field narrows it by title.
    library_group_model_ = new LibraryGroupModel(this);
    library_group_model_->cover = [this](const std::filesystem::path& file) { return localArtworkIcon(file); };
    library_proxy_ = new LibraryProxy(*library_group_model_, this);
    library_proxy_->setSourceModel(tracks_);
    library_table->setModel(library_proxy_);
    library_table->setDragDropMode(QAbstractItemView::DragOnly);
    library_table->setItemDelegate(new TrackRowDelegate(library_table));
    library_table->setSelectionBehavior(QAbstractItemView::SelectRows); library_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    library_table->setEditTriggers(QAbstractItemView::NoEditTriggers); library_table->setAlternatingRowColors(false);
    library_table->setShowGrid(false); library_table->setWordWrap(false); library_table->verticalHeader()->hide();
    library_table->verticalHeader()->setDefaultSectionSize(style::design::TEXT_ROW_HEIGHT);
    // One model serves both lists, so the PC list carries the same artwork column - and
    // the same thumbnail size; the default would be the icon's own pixmap, taller than
    // the row (window.cpp §99 for the device list).
    library_table->setIconSize(
        QSize(style::design::ART_THUMB_SIZE, style::design::ART_THUMB_SIZE));
    // The artwork column is 44 px (MBListView.py:647-649); Qt clamps every section to the
    // header's minimum, so the floor is 44 instead of the template's 48.
    library_table->horizontalHeader()->setMinimumSectionSize(44);
    library_table->setSortingEnabled(false); // the device page owns sorting
    library_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    // Context menu of the library list (gui/widgets/trackContextMenu.py): the
    // same actions the device page offers, so both lists behave alike.
    library_table->setContextMenuPolicy(Qt::CustomContextMenu);
    // localMusicBrowser.py:369-390: the reference selects the row under the cursor and
    // offers the playlist submenu, "Tags bearbeiten…" and "Vom PC entfernen…". The
    // transfer entry is the port's access point for the reference's gesture (drag onto
    // the iPod, Device menu -> manual transfer); it runs the same startTransfer().
    library_edit_tags_ = new QAction(this); library_edit_tags_->setObjectName("libraryEditTagsAction");
    library_edit_tags_->setEnabled(false); // needs a selected local row (updateDeviceActions)
    connect(library_edit_tags_, &QAction::triggered, this, &Window::editLocalFileTags);
    edit_menu_->addAction(library_edit_tags_);
    library_remove_ = new QAction(this); library_remove_->setObjectName("libraryRemoveAction");
    library_remove_->setEnabled(false); // needs a selected local row (updateDeviceActions)
    connect(library_remove_, &QAction::triggered, this, &Window::removeFromIndex);
    transfer_to_ipod_ = new QAction(this); transfer_to_ipod_->setObjectName("transferToIpodAction");
    transfer_to_ipod_->setEnabled(false); // needs a device and a local selection
    connect(transfer_to_ipod_, &QAction::triggered, this, &Window::transferSelectedToDevice);
    connect(library_table, &QWidget::customContextMenuRequested, this, [this, library_table](const QPoint& point) {
        const QPersistentModelIndex index = library_table->indexAt(point);
        if (!index.isValid()) return;
        if (!library_table->selectionModel()->isSelected(index))
            library_table->setCurrentIndex(index);
        QMenu menu(this);
        const auto source = library_proxy_->mapToSource(index);
        auto* play_now = menu.addAction(text("Jetzt spielen", "Play now"), this,
            [this, library_table, index] {
                if (!index.isValid() || busy_) return;
                library_table->setCurrentIndex(index);
                playSelected();
            });
        const auto* track = tracks_->track(source.row());
        play_now->setEnabled(!busy_ && track && track->local_path && LocalPlayer::supported());
        menu.addAction(enqueue_next_);
        menu.addAction(enqueue_last_);
        menu.addSeparator();
        menu.addAction(copy_);
        menu.addSeparator();
        menu.addAction(playlist_add_);
        menu.addAction(playlist_remove_);
        menu.addSeparator();
        menu.addAction(library_edit_tags_);
        menu.addAction(library_remove_);
        menu.addSeparator();
        menu.addAction(transfer_to_ipod_);
        menu.exec(library_table->viewport()->mapToGlobal(point));
    });
    // The PC library toolbar groups its view selector, playlist action and title search.
    library_group_ = new QComboBox; library_group_->setObjectName(QStringLiteral("libraryView"));
    for (int index = 0; index < 4; ++index) library_group_->addItem(QString{});
    heading_layout->addWidget(library_group_);
    auto* playlist_new = make_button("libraryPlaylistsNew", page_heading);
    playlist_new->setEnabled(false); playlist_new->hide();
    connect(playlist_new, &QPushButton::clicked, this, &Window::createPlaylist);
    library_playlists_new_ = playlist_new;
    heading_layout->addWidget(playlist_new);
    auto* library_filter = new SearchField; library_filter->setObjectName(QStringLiteral("libraryFilter"));
    library_filter->setMinimumWidth(160);
    library_filter->setMaximumWidth(240);
    heading_layout->addWidget(library_filter);
    album_filter_ = new SearchField(page_heading);
    album_filter_->setObjectName(QStringLiteral("albumFilter"));
    album_filter_->setMinimumWidth(160);
    album_filter_->setMaximumWidth(240);
    album_filter_->hide();
    heading_layout->addWidget(album_filter_);
    // Keep the table header and the current album or playlist available when a search misses.
    auto* viewport_layout = new QVBoxLayout(library_table->viewport());
    library_search_empty_ = new QWidget(library_table->viewport());
    auto* no_matches = new QVBoxLayout(library_search_empty_);
    no_matches->setSpacing(style::design::CONTROL_GAP);
    auto* no_matches_title = new QLabel;
    no_matches_title->setObjectName(QStringLiteral("libraryNoMatches"));
    no_matches->addWidget(no_matches_title, 0, Qt::AlignHCenter);
    auto* all_music = new QPushButton;
    all_music->setObjectName(QStringLiteral("librarySearchAllMusic"));
    all_music->setProperty("primary", true);
    no_matches->addWidget(all_music, 0, Qt::AlignHCenter);
    auto* clear_search = new QPushButton;
    clear_search->setObjectName(QStringLiteral("libraryClearSearch"));
    no_matches->addWidget(clear_search, 0, Qt::AlignHCenter);
    viewport_layout->addWidget(library_search_empty_, 0, Qt::AlignCenter);
    library_search_empty_->hide();
    connect(all_music, &QPushButton::clicked, this, [this, library_filter] {
        library_group_->setCurrentIndex(LibraryGroupModel::titles);
        library_filter->setFocus(Qt::ShortcutFocusReason);
    });
    connect(clear_search, &QPushButton::clicked, this, [library_filter] {
        library_filter->clear();
        library_filter->setFocus(Qt::ShortcutFocusReason);
    });
    connect(library_filter, &QLineEdit::textChanged, this, [this](const QString& value) {
        // The reference filters its grid by title (localMusicBrowser.py:212-220 with
        // MBGridView.setSearchFilter at :148-151). The device page's search field is a
        // different control and keeps its own text - the port used to mirror both into
        // each other, so typing here ran a device query and filled that field.
        if (auto* filter = static_cast<LibraryProxy*>(library_proxy_)) {
            filter->setSearchText(value);
            updateLibraryStatus();
        }
    });
    // ── track list and its album/artist list (localMusicBrowser.py:160-209) ──
    // The reference shows the album/artist cards beside the track list and a status
    // line below it; it has no third column with the values of the selected track.
    // The port had one (title, artist, album, genre, year, duration, file) that only
    // repeated what the table already shows, so it is gone.
    library_groups_ = new QListView; library_groups_->setObjectName(QStringLiteral("libraryGroups"));
    library_groups_->setModel(library_group_model_);
    library_groups_->setItemDelegate(new LibraryGroupDelegate(library_groups_));
    library_groups_->setUniformItemSizes(true);
    library_groups_->setMouseTracking(true);
    library_groups_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    categories_layout->insertWidget(categories_layout->indexOf(categories->findChild<QPushButton*>("libraryLocal0")) + 1,
                                    library_groups_);
    library_groups_->hide();
    // localPlaylists.py:183-191: the reference's list carries its own "new" button in the
    // heading; the port keeps the Datei > Neu entries and adds the same shortcut here.
    library_playlists_ = new QListWidget; library_playlists_->setObjectName(QStringLiteral("libraryPlaylists"));
    library_playlists_->setIconSize(QSize(18, 18));
    library_playlists_->setUniformItemSizes(true);
    categories_layout->insertWidget(categories_layout->indexOf(categories->findChild<QPushButton*>("libraryLocal6")) + 1,
                                    library_playlists_);
    library_playlists_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    library_playlists_->setTextElideMode(Qt::ElideRight);
    library_playlists_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(library_playlists_, &QWidget::customContextMenuRequested, this, [this](const QPoint& point) {
        auto* item = library_playlists_->itemAt(point);
        if (!item) return;
        library_playlists_->setCurrentItem(item);
        QMenu menu(this);
        menu.addAction(text("Umbenennen", "Rename"), this, &Window::renameLocalPlaylist);
        if (item->data(Qt::UserRole + 2).toBool())
            menu.addAction(text("Regeln bearbeiten", "Edit Rules"), this, &Window::editPlaylistRules);
        else
            menu.addAction(text("Dateien hinzufügen…", "Add Files…"), this, &Window::addFilesToLocalPlaylist);
        if (item->data(Qt::UserRole + 2).toBool() && deviceRootOf(device_snapshot_)) {
            auto* copy = menu.addAction(text("Intelligente Playlist auf den iPod…", "Copy Smart Playlist to iPod…"),
                this, &Window::copyLocalSmartPlaylistToDevice);
            copy->setEnabled(!busy_ && !transfer_->progress().active());
        }
        menu.exec(library_playlists_->viewport()->mapToGlobal(point));
    });
    connect(library_playlists_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (item && item->data(Qt::UserRole + 2).toBool()) editPlaylistRules();
    });

    library_playlists_->hide();
    auto* detail = new QWidget;
    detail->setObjectName(QStringLiteral("libraryTrackList"));
    auto* detail_layout = new QVBoxLayout(detail);
    detail_layout->setContentsMargins(0, 0, 0, 0);
    detail_layout->setSpacing(0);
    album_header_ = new AlbumHeader(detail);
    album_header_->hide();
    connect(album_header_->playButton(), &QPushButton::clicked, this, &Window::playSelectedAlbum);
    detail_layout->addWidget(album_header_);
    detail_layout->addWidget(library_table, 1);
    library_list_ = new QStackedWidget(library_page);
    library_list_->addWidget(detail);
    album_gallery_ = new QListView;
    album_gallery_->setObjectName(QStringLiteral("albumGallery"));
    auto* album_names = new QSortFilterProxyModel(album_gallery_);
    album_names->setSourceModel(library_group_model_);
    album_names->setFilterCaseSensitivity(Qt::CaseInsensitive);
    album_gallery_->setModel(album_names);
    album_gallery_->setViewMode(QListView::IconMode);
    album_gallery_->setMovement(QListView::Static);
    album_gallery_->setResizeMode(QListView::Adjust);
    album_gallery_->setUniformItemSizes(true);
    album_gallery_->setMouseTracking(true);
    album_gallery_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    album_gallery_->setSelectionMode(QAbstractItemView::SingleSelection);
    album_gallery_->setItemDelegate(new LibraryGroupDelegate(album_gallery_, true));
    library_list_->addWidget(album_gallery_);
    page_layout->addWidget(library_list_, 1);
    auto* gallery_layout = new QVBoxLayout(album_gallery_->viewport());
    album_no_matches_ = new QLabel;
    album_no_matches_->setObjectName(QStringLiteral("albumNoMatches"));
    album_no_matches_->hide();
    gallery_layout->addWidget(album_no_matches_, 0, Qt::AlignCenter);
    connect(album_filter_, &QLineEdit::textChanged, this, [this, album_names](const QString& query) {
        album_names->setFilterFixedString(query.trimmed());
        album_no_matches_->setVisible(album_names->rowCount() == 0);
    });
    const auto open_album = [this, album_names, library_table](const QModelIndex& tile) {
        if (!tile.isValid() || !album_gallery_->isVisible()) return;
        library_groups_->setCurrentIndex(album_names->mapToSource(tile));
        if (library_table->isVisible()) library_table->setFocus(Qt::OtherFocusReason);
    };
    connect(album_gallery_, &QListView::clicked, this, open_album);
    connect(album_gallery_, &QListView::activated, this, open_album);
    connect(album_back_, &QPushButton::clicked, this, [this, album_names] {
        const auto tile = album_names->mapFromSource(library_groups_->currentIndex());
        library_groups_->setCurrentIndex({});
        if (tile.isValid()) album_gallery_->setCurrentIndex(tile);
        album_gallery_->setFocus(Qt::OtherFocusReason);
    });
    // A category without titles must not read as a broken list: the empty state names
    // the missing content and offers the action that fills it. It replaces the list
    // while it is shown, so a dead category never stays a blank box.
    library_empty_ = createLibraryEmptyState(library_page);
    page_layout->addWidget(library_empty_, 1);
    library_empty_->hide();
    // Status line under the list (localMusicBrowser.py:164, :341, :361): the count of
    // the visible titles, with the picked album or artist in front of it.
    auto* library_status = new QLabel; library_status->setObjectName(QStringLiteral("libraryStatus"));
    library_status->setTextFormat(Qt::PlainText); library_status->setWordWrap(true);
    page_layout->addWidget(library_status);
    connect(library_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex&, const QModelIndex&) { updateLibraryStatus(); });
    // The album/artist list filters the table and follows a new library.
    connect(library_group_, &QComboBox::currentIndexChanged, this, [this](int) {
        refreshLibraryGroups();
        applyLibraryGroup();
    });
    connect(library_groups_->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this] { applyLibraryGroup(); });
    // The playlist list is the second navigation of the same page (localPlaylists.py:165);
    // one pick filters the list to that playlist's members.
    connect(library_playlists_, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem*, QListWidgetItem*) { applyLocalPlaylist(); });
    connect(tracks_, &QAbstractItemModel::modelReset, this, [this] {
        refreshLibraryGroups(true);
        applyLibraryGroup();
    });
    central_->addWidget(library_page); // kPageLibrary

    // ── page 2: podcasts ───────────────────────────────────────────────────
    // The reference keeps podcast browsing inside its library pane
    // (window_layout.py:66); the port's pane is the dock of the device view, so
    // this page names it until the pane moves here.
    auto podcast_page = new QWidget; podcast_page->setObjectName(QStringLiteral("pagePodcasts"));
    podcast_page->setProperty("available", true);
    auto podcast_layout = new QVBoxLayout(podcast_page);
    podcast_layout->setContentsMargins(style::design::PAGE_MARGIN, style::design::SECTION_GAP,
                                      style::design::PAGE_MARGIN, style::design::CONTENT_GAP);
    podcast_layout->setSpacing(style::design::CONTROL_GAP);
    auto* podcast_heading = new QWidget;
    auto* podcast_heading_layout = new QHBoxLayout(podcast_heading);
    podcast_heading_layout->setContentsMargins(0, 0, 0, 0); podcast_heading_layout->setSpacing(8);
    podcast_library_back_ = new QPushButton(podcast_heading);
    podcast_library_back_->setObjectName("podcastLibraryBack");
    podcast_library_back_->setCursor(Qt::PointingHandCursor);
    podcast_library_back_->hide();
    connect(podcast_library_back_, &QPushButton::clicked, this, [this] {
        showPodcastSeries();
        if (podcast_local_) library_podcast_shows_->setFocus(Qt::OtherFocusReason);
        else podcast_tree_view_->setFocus(Qt::OtherFocusReason);
    });
    podcast_heading_layout->addWidget(podcast_library_back_);
    auto* series_cover = new QLabel;
    series_cover->setObjectName("podcastSeriesCover");
    series_cover->setFixedSize(42, 42);
    series_cover->hide();
    podcast_heading_layout->addWidget(series_cover);
    auto* series_labels = new QVBoxLayout;
    series_labels->setSpacing(0);
    auto* podcast_title = new PageTitleLabel; podcast_title->setObjectName(QStringLiteral("podcastPageTitle"));
    podcast_title->setTextFormat(Qt::PlainText); podcast_title->setMinimumWidth(40);
    series_labels->addWidget(podcast_title);
    auto* byline = new PageTitleLabel;
    byline->setObjectName("podcastSeriesByline");
    byline->setTextFormat(Qt::PlainText);
    byline->hide();
    series_labels->addWidget(byline);
    podcast_heading_layout->addLayout(series_labels, 1);
    podcast_layout->addWidget(podcast_heading);
    auto* podcast_hint = new QLabel(podcast_page); podcast_hint->setObjectName(QStringLiteral("podcastPageHint"));
    podcast_hint->setTextFormat(Qt::PlainText);
    podcast_hint->setWordWrap(true);
    podcast_hint->setTextInteractionFlags(Qt::TextSelectableByMouse);
    podcast_hint->hide(); // The selected sidebar already identifies the source.
    // Manual feed poll (podcastBrowser toolbar): the automatic timer must not be
    // the only way to query an RSS feed. Same slot as the dock button, so both
    // entries behave identically. It sits directly under the subscription list of the
    // left pane, where the feeds it refreshes are (the toolbar row above the page was
    // far away from them).
    podcast_pane_refresh_ = new FeedPollButton; podcast_pane_refresh_->setObjectName(QStringLiteral("podcastPageRefresh"));
    connect(podcast_pane_refresh_, &QPushButton::clicked, this, &Window::refreshAllPodcasts);
    // placeFeedPoll() puts it under the list of the catalogue that is open (the pane's
    // subscription list on the PC side, the show list of the device page otherwise).
    // The series toolbar only switches presentation. The subscribe action lives
    // above the list of subscriptions, outside the selected show's content.
    auto* podcast_toolbar = new QWidget;
    podcast_toolbar->setObjectName(QStringLiteral("podcastModeRow"));
    auto* podcast_toolbar_layout = new QHBoxLayout(podcast_toolbar);
    podcast_toolbar_layout->setContentsMargins(0, 0, 0, 0); podcast_toolbar_layout->setSpacing(4);
    podcast_toolbar_layout->addStretch(1);
    // "Podcastreihen" / "Neueste Podcasts" / "Geladene Podcasts" of the browser
    // toolbar. A plain row: the page is wide enough, and a FlowLayout with a
    // nullptr parent reports a 640x480 hint that covers the list behind it.
    auto* podcast_modes = new QHBoxLayout();
    podcast_modes->setContentsMargins(0, 0, 0, 0);
    podcast_modes->setSpacing(4);
    podcast_mode_shows_ = new QPushButton;
    podcast_mode_shows_->setObjectName(QStringLiteral("podcastModeShows"));
    podcast_mode_shows_->setProperty("compact", true);
    podcast_mode_shows_->setFocusPolicy(Qt::NoFocus);
    podcast_mode_shows_->setCheckable(true);
    podcast_mode_shows_->setChecked(true);
    connect(podcast_mode_shows_, &QPushButton::clicked, this, &Window::showPodcastSeries);
    podcast_modes->addWidget(podcast_mode_shows_);
    podcast_mode_latest_ = new QPushButton;
    podcast_mode_latest_->setObjectName(QStringLiteral("podcastModeLatest"));
    podcast_mode_latest_->setProperty("compact", true);
    podcast_mode_latest_->setFocusPolicy(Qt::NoFocus);
    podcast_mode_latest_->setCheckable(true);
    connect(podcast_mode_latest_, &QPushButton::clicked, this, &Window::showPodcastLatest);
    podcast_modes->addWidget(podcast_mode_latest_);
    // "Geladene Podcasts": what is already here - downloaded on this PC or on the device.
    podcast_mode_loaded_ = new QPushButton;
    podcast_mode_loaded_->setObjectName(QStringLiteral("podcastModeLoaded"));
    podcast_mode_loaded_->setProperty("compact", true);
    podcast_mode_loaded_->setFocusPolicy(Qt::NoFocus);
    podcast_mode_loaded_->setCheckable(true);
    connect(podcast_mode_loaded_, &QPushButton::clicked, this, &Window::showPodcastLoaded);
    podcast_modes->addWidget(podcast_mode_loaded_);
    podcast_latest_range_ = new QComboBox;
    podcast_latest_range_->setObjectName(QStringLiteral("podcastLatestRange"));
    // The values are days; 0 = every episode, -1 = ask for a number.
    podcast_latest_range_->addItem(QString{}, 7);
    podcast_latest_range_->addItem(QString{}, 14);
    podcast_latest_range_->addItem(QString{}, 90);
    podcast_latest_range_->addItem(QString{}, 365);
    podcast_latest_range_->addItem(QString{}, 0);
    podcast_latest_range_->addItem(QString{}, -1);
    podcast_latest_range_->hide();
    connect(podcast_latest_range_, &QComboBox::currentIndexChanged, this,
            [this](int) { applyPodcastLatestRange(); });
    podcast_heading_layout->addWidget(podcast_latest_range_);
    podcast_filter_ = new SearchField(podcast_heading);
    podcast_filter_->setObjectName("podcastFilter");
    podcast_filter_->setMinimumWidth(160); podcast_filter_->setMaximumWidth(240);
    podcast_heading_layout->addWidget(podcast_filter_);
    auto* podcast_search_timer = new QTimer(podcast_filter_);
    podcast_search_timer->setSingleShot(true); podcast_search_timer->setInterval(180);
    connect(podcast_filter_, &QLineEdit::textChanged, this, [this, podcast_search_timer](const QString& value) {
        podcast_searches_[podcast_local_ ? 0 : 1] = value; podcast_search_timer->start();
    });
    connect(podcast_search_timer, &QTimer::timeout, this, [this] {
        if (!podcast_tree_ || !podcast_filter_) return;
        podcast_tree_->search(podcast_filter_->text());
        syncPodcastPageMode();
        if (!podcast_tree_view_->rootIndex().isValid() &&
            podcast_tree_->presentation() == PodcastPresentation::shows && !podcast_filter_->text().isEmpty())
            for (int row = 0; row < podcast_tree_->rowCount(); ++row) podcast_tree_view_->expand(podcast_tree_->index(row, 0));
        updatePodcastActions();
    });
    podcast_toolbar_layout->addLayout(podcast_modes);
    podcast_layout->addWidget(podcast_toolbar);
    // -- "Podcast-Reiheneinstellungen": the settings strip of the selected show
    // podcastBrowser.py:1984-2021 keeps it in the feed header, hidden by default, and
    // saves on every change (:2012-2017); the reference has no dialog for these values.
    // Page and dock each own one strip, because only one of them is on screen at a time.
    page_feed_settings_ = new PodcastFeedSettings(
        podcasts_.get(),
        [this] { return podcastSelectedFeedRow(); },
        QStringLiteral("podcastFeedSettings"),
        [this](const char* german, const char* english) { return text(german, english); });
    page_feed_settings_->status = [this](const QString& message) { setPodcastStatus(message); };
    podcast_layout->addWidget(page_feed_settings_);                                    // :2021
    page_feed_settings_->hide(); // the strip appears through "Ablage-Einstellungen"
                                 // (like the reference's :99 hide); a stray empty strip
                                 // would steal ~150 px from the list.
    // The subscriptions themselves (podcastBrowser.py lists feeds above their
    // episodes). Both views share the models of the device dock, so one
    // selection and one refresh state drive both places.
    // Models of the podcast lists; the device dock below shows the same data.
    podcast_feeds_ = new PodcastFeedModel(this);
    podcast_episodes_ = new PodcastEpisodeModel(this);
    // Both episode tables share one filter: "Nur ungespielte Folgen".
    podcast_episode_filter_ = new PodcastEpisodeFilter(this);
    podcast_episode_filter_->setSourceModel(podcast_episodes_);
    // The page browses the catalogue as a tree: shows with their episodes below
    // (podcastTree.py). The dock keeps the two tables the row actions read.
    podcast_tree_ = new PodcastTreeModel(this);
    podcast_tree_->latestDays(podcast_latest_range_->currentData().toInt());
    // Both lists show the show's artwork in their first column (podcastTree.py:176,
    // :188-194); one cache serves page and dock.
    podcast_feeds_->artwork_for = [this](const PodcastFeed& feed) { return podcastIcon(feed); };
    podcast_tree_->artwork_for = [this](const PodcastFeed& feed) { return podcastIcon(feed); };
    podcast_tree_view_ = new QTreeView;
    podcast_tree_view_->setObjectName(QStringLiteral("podcastPageTree"));
    podcast_tree_view_->setModel(podcast_tree_);
    podcast_tree_view_->setIndentation(16);
    podcast_tree_view_->setDragDropMode(QAbstractItemView::DragOnly);
    podcast_tree_view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    podcast_tree_view_->setSelectionMode(QAbstractItemView::SingleSelection);
    podcast_tree_view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    podcast_tree_view_->setAlternatingRowColors(false);
    podcast_tree_view_->setWordWrap(false);
    // podcastTree.py:81: the tree's artwork is 32 px. Left at its default the style drew
    // the icon's own 64 px, and the 40 px show row cut it at its top and bottom edge.
    podcast_tree_view_->setIconSize(QSize(style::design::PODCAST_TREE_ICON, style::design::PODCAST_TREE_ICON));
    // The episode row is two lines: title and a muted description
    // (podcastShowDelegate.py:52-59); each row brings its own height, so uniform row
    // heights are off (podcastTree.py:179).
    auto* podcast_delegate = new PodcastRowDelegate(podcast_tree_view_);
    podcast_tree_view_->setItemDelegate(podcast_delegate);
    podcast_tree_view_->setMouseTracking(true);
    podcast_delegate->menu_requested = [this](const QPoint& point) {
        emit podcast_tree_view_->customContextMenuRequested(point);
    };
    // The card owns two small controls: the play/download glyph and the
    // "mehr"/"weniger" link. Both report to the window, which runs the existing
    // play/download path or relays the row's new height.
    podcast_delegate->play_requested = [this](const QModelIndex& index) {
        if (!podcast_tree_ || !podcast_feeds_) return;
        const auto place = podcast_tree_->location(index);
        if (place.feed < 0 || place.episode < 0) return;
        const auto* feed = podcast_feeds_->feed(place.feed);
        if (!feed || place.episode >= static_cast<int>(feed->episodes.size())) return;
        const auto& episode = feed->episodes[static_cast<std::size_t>(place.episode)];
        const PodcastRow row{place.feed, place.episode};
        if (!episode.downloaded_path.empty())
            playPodcastEpisode(row);
        else if (feed->subscribed && podcast_episode_can_download(episode))
            downloadPodcastRows(std::vector<PodcastRow>{row});
    };
    podcast_delegate->toggle_notes = [this, podcast_delegate](const QModelIndex& index) {
        if (!podcast_tree_ || !podcast_tree_view_) return;
        podcast_tree_->toggleCardExpanded(index);
        emit podcast_delegate->sizeHintChanged(index);
    };
    podcast_tree_view_->setUniformRowHeights(false);
    // podcastTree.py:206-219: the PC catalogue's rows offer the episode commands, the
    // device rows the removal. The menu acts on the row under the cursor - an episode row
    // for itself, a show row for all its episodes (selected_rows, :240-250) - and enables
    // its entries the way the template does: "Folgen laden" needs a downloadable row
    // (:210 _can_download), "Auf den iPod" only an open iPod (:211).
    podcast_tree_view_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(podcast_tree_view_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& point) {
                const auto index = podcast_tree_view_->indexAt(point);
                if (!index.isValid() || !podcast_tree_) return;
                const auto place = podcast_tree_->location(index);
                if (place.feed < 0) return;
                if (!podcast_tree_view_->selectionModel()->isSelected(index))
                    podcast_tree_view_->setCurrentIndex(index);
                auto rows = place.episode >= 0 ? selectedPodcastEpisodes() : podcastRowsOfFeed(place.feed);
                if (rows.empty() && place.episode >= 0) rows.push_back({place.feed, place.episode});
                QMenu menu(this);
                if (podcasts_ && podcast_local_) {
                    addPodcastEpisodeActions(&menu, rows, place.feed, place.episode < 0);
                } else if (podcasts_ && podcasts_->opened()) {
                    // The device's own rows: "Vom iPod entfernen…" (podcastTree.py:216-218)
                    // removes an episode, or every episode of a chosen show, from the iPod.
                    if (podcast_device_remove_) {
                        podcast_device_remove_->setText(
                            place.episode >= 0
                                ? text("Vom iPod entfernen…", "Remove from iPod…")
                                : text("Sendung vom iPod entfernen…", "Remove show from iPod…"));
                        menu.addAction(podcast_device_remove_);
                        menu.addSeparator();
                    }
                    menu.addAction(podcast_remove_);
                }
                menu.exec(podcast_tree_view_->viewport()->mapToGlobal(point));
            });

    podcast_tree_view_->header()->setStretchLastSection(false);
    podcast_tree_view_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    podcast_tree_view_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    podcast_tree_view_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    podcast_tree_view_->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    podcast_layout->addWidget(podcast_tree_view_, 1);
    // "mehr"/"alle Folgen" under the list: the reference's show list starts with the
    // newest 50 episodes and offers both steps (localPodcastBrowser.py).
    auto* episode_actions = new QHBoxLayout;
    episode_actions->setContentsMargins(0, 0, 0, 0);
    episode_actions->setSpacing(8);
    auto* episode_actions_row = new QWidget;
    episode_actions_row->setObjectName(QStringLiteral("podcastEpisodeActions"));
    episode_actions_row->setLayout(episode_actions);
    podcast_more_ = make_button(episode_actions_row);
    podcast_more_->setObjectName(QStringLiteral("podcastMoreEpisodes"));
    podcast_more_->setProperty("compact", true);
    podcast_more_->setFocusPolicy(Qt::NoFocus);
    podcast_more_->setProperty("compact", true);
    podcast_more_->setFocusPolicy(Qt::NoFocus);
    connect(podcast_more_, &QPushButton::clicked, this, [this] {
        if (!podcast_tree_) return;
        podcast_tree_->fetchEpisodePage(podcast_show_row_);
        updatePodcastEpisodeButtons();
    });
    episode_actions->addWidget(podcast_more_);
    podcast_all_ = make_button(episode_actions_row);
    podcast_all_->setObjectName(QStringLiteral("podcastAllEpisodes"));
    podcast_all_->setProperty("compact", true);
    podcast_all_->setFocusPolicy(Qt::NoFocus);
    podcast_all_->setProperty("compact", true);
    podcast_all_->setFocusPolicy(Qt::NoFocus);
    connect(podcast_all_, &QPushButton::clicked, this, [this] {
        if (!podcast_tree_ || podcast_show_row_ < 0) return;
        podcast_tree_->fetchAll(podcast_show_row_);
        updatePodcastEpisodeButtons();
    });
    episode_actions->addWidget(podcast_all_);
    episode_actions->addStretch(1);
    podcast_layout->addWidget(episode_actions_row);
    podcast_episode_actions_ = episode_actions;
    podcast_episode_row_ = episode_actions_row;
    podcast_more_->hide();
    podcast_all_->hide();
    episode_actions_row->hide();
    // No stored subscription: the page offers to add one instead of showing an empty
    // tree, including the file import (OPML or the XML export of an iTunes library).
    podcast_empty_ = createPodcastEmptyState(podcast_page);
    podcast_layout->addWidget(podcast_empty_, 1);
    podcast_empty_->hide();
    // Status line of the podcast browser (podcastBrowser._set_status): the dock
    // carries the same text, but it is hidden unless the user opens it, so the page
    // needs its own copy - otherwise a refresh would run silently.
    auto* podcast_page_status = new QLabel; podcast_page_status->setObjectName(QStringLiteral("podcastPageStatus"));
    podcast_page_status->setTextFormat(Qt::PlainText);
    podcast_page_status->setWordWrap(true);
    podcast_page_status->hide(); // only takes space when it has something to say
    podcast_layout->addWidget(podcast_page_status);
    retry_downloads_ = new QPushButton;
    retry_downloads_->setObjectName("podcastRetryFailed");
    retry_downloads_->hide();
    podcast_layout->addWidget(retry_downloads_, 0, Qt::AlignLeft);
    connect(retry_downloads_, &QPushButton::clicked, this, [this] {
        downloadPodcastRows(resolvePodcastDownloads({failed_downloads_.begin(), failed_downloads_.end()}));
    });
    // One selection for both places: a tree row selects the same feed and episode
    // the dock and the actions read.
    connect(podcast_tree_view_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex& current, const QModelIndex&) {
                selectPodcastTreeRow(current);
            });
    // An expanded episode shows its description as one spanned line
    // (podcastTree.py:161-166).
    connect(podcast_tree_view_, &QTreeView::expanded, this, [this](const QModelIndex& index) {
        if (!podcast_tree_ || !podcast_tree_view_) return;
        const auto place = podcast_tree_->location(index);
        if (place.isShow() || place.episode < 0) return;
        if (podcast_tree_->rowCount(index) > 0)
            podcast_tree_view_->setFirstColumnSpanned(0, index, true);
    });
    // No trailing stretch: the tree carries the page's stretch, so it takes the whole
    // remaining height. A second stretch handed half of it to empty space and the list
    // ended in the middle of the page (measured 702x239 in a 726x622 page). Without a
    // catalogue the empty state carries that stretch instead.
    // A switch of the source needs an initial placement; updatePodcastMode() keeps it in
    // step afterwards.
    placeFeedPoll();
    central_->addWidget(podcast_page); // kPagePodcasts

    // ── page 3: the read-only sync preview ─────────────────────────────────
    // The reference shows its review before a sync (gui/syncReview.py); the port
    // previews what the podcast storage rules would change and touches nothing.
    auto sync_page = new QWidget; sync_page->setObjectName(QStringLiteral("pageSync"));
    sync_page->setProperty("available", true);
    auto sync_layout = new QVBoxLayout(sync_page);
    sync_layout->setContentsMargins(style::design::PAGE_MARGIN, style::design::SECTION_GAP,
                                   style::design::PAGE_MARGIN, style::design::CONTENT_GAP);
    sync_layout->setSpacing(style::design::CONTROL_GAP);
    auto* sync_title = new QLabel; sync_title->setObjectName(QStringLiteral("syncPageTitle"));
    sync_title->setTextFormat(Qt::PlainText); sync_layout->addWidget(sync_title);
    auto* sync_text = new QLabel; sync_text->setObjectName(QStringLiteral("syncPlanText"));
    sync_text->setTextFormat(Qt::PlainText); sync_text->setWordWrap(true);
    sync_text->setAlignment(Qt::AlignTop); sync_text->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sync_layout->addWidget(sync_text);
    sync_layout->addSpacing(style::design::SECTION_GAP);
    // ── library sync (sync_policy.py modes + the read-only review) ─────────
    auto* sync_options = new QGridLayout;
    sync_options->setContentsMargins(0, 0, 0, 0);
    sync_options->setSpacing(style::design::CONTROL_GAP);
    sync_options->setColumnStretch(2, 1);
    sync_options->setRowMinimumHeight(3, style::design::CONTROL_GAP);
    sync_layout->addLayout(sync_options);
    auto* library_mode_label = new QLabel; library_mode_label->setObjectName(QStringLiteral("librarySyncModeLabel"));
    library_mode_label->setTextFormat(Qt::PlainText);
    library_mode_label->setProperty("sectionHeading", true);
    sync_options->addWidget(library_mode_label, 0, 0, 1, 3);
    library_sync_mode_ = new QComboBox; library_sync_mode_->setObjectName(QStringLiteral("librarySyncMode"));
    for (int index = 0; index < 3; ++index) library_sync_mode_->addItem(QString{});
    library_sync_mode_->setEnabled(false);
    library_mode_label->setBuddy(library_sync_mode_);
    sync_options->addWidget(library_sync_mode_, 1, 0);
    // "Sync-Vorschau" of the reference: compare the folders with the device and
    // show what would change. Applying it belongs to the next slice.
    library_sync_button_ = make_button("librarySyncReview", sync_page);
    library_sync_button_->setEnabled(false);
    sync_options->addWidget(library_sync_button_, 1, 1);
    auto* library_hint = new QLabel; library_hint->setObjectName(QStringLiteral("librarySyncHint"));
    library_hint->setTextFormat(Qt::PlainText); library_hint->setWordWrap(true);
    sync_options->addWidget(library_hint, 2, 0, 1, 3);
    // ── playlist sync (the playlist files of the configured folders) ────────
    // sync_playlist_files.py + sync_playlist_planner.py: the managed playlists
    // are compared with the device and the plan is committed as one database
    // draft. The row mirrors the library sync row above.
    auto* playlist_scope_label = new QLabel; playlist_scope_label->setObjectName(QStringLiteral("playlistSyncScopeLabel"));
    playlist_scope_label->setTextFormat(Qt::PlainText);
    playlist_scope_label->setProperty("sectionHeading", true);
    sync_options->addWidget(playlist_scope_label, 4, 0, 1, 3);
    playlist_sync_scope_ = new QComboBox; playlist_sync_scope_->setObjectName(QStringLiteral("playlistSyncScope"));
    for (int index = 0; index < 2; ++index) playlist_sync_scope_->addItem(QString{});
    playlist_sync_scope_->setEnabled(false);
    playlist_sync_scope_->setToolTip(QStringLiteral("all | selected"));
    playlist_scope_label->setBuddy(playlist_sync_scope_);
    sync_options->addWidget(playlist_sync_scope_, 5, 0);
    playlist_sync_button_ = make_button("playlistSyncReview", sync_page);
    playlist_sync_button_->setEnabled(false);
    sync_options->addWidget(playlist_sync_button_, 5, 1);
    auto* playlist_hint = new QLabel; playlist_hint->setObjectName(QStringLiteral("playlistSyncHint"));
    playlist_hint->setTextFormat(Qt::PlainText); playlist_hint->setWordWrap(true);
    sync_options->addWidget(playlist_hint, 6, 0, 1, 3);
    connect(playlist_sync_button_, &QPushButton::clicked, this, &Window::showPlaylistSyncReview);
    // Leaving "Nur Auswahl" drops the remembered checklist, so a later switch
    // back starts from "everything" again instead of a stale narrow set.
    connect(playlist_sync_scope_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index != 1) {
            playlist_sync_restrict_ = false;
            playlist_sync_selection_.clear();
        }
        refreshPlaylistSyncControls();
    });
    // The mode is stored per device (sync_policy.py:42-75); the preview itself
    // never writes to the iPod.
    connect(library_sync_mode_, &QComboBox::currentIndexChanged, this, [this](int index) {
        const auto root = deviceRoot();
        if (!root) return;
        QString error;
        const auto key = device_policy_key(*root, error);
        if (key.isEmpty()) return;
        SyncPolicyStore store(sync_policy_database_path(settings_store_.directory()));
        if (!store.open(error)) return;
        auto policy = store.get(key);
        policy.music = index == 1 ? SyncMode::mirror
                                  : (index == 2 ? SyncMode::session : SyncMode::manual);
        if (policy.folders.empty())
            policy.folders = normalize_media_folder_entries(settings_store_.mediaFolders());
        (void)store.save(key, policy, error);
        refreshLibrarySyncControls();
    });
    connect(library_sync_button_, &QPushButton::clicked, this, &Window::showLibrarySyncReview);
    sync_layout->addStretch(1);
    central_->addWidget(sync_page); // kPageSync

    // ── page 4: photos (structure of gui/widgets/photoBrowser.py) ──────────
    // The grid and the selected picture share one content area.
    auto photo_page = new QWidget; photo_page->setObjectName(QStringLiteral("pagePhotos"));
    photo_page->setProperty("available", true);
    auto photo_layout = new QVBoxLayout(photo_page);
    photo_layout->setContentsMargins(style::design::PAGE_MARGIN, style::design::SECTION_GAP,
                                    style::design::PAGE_MARGIN, style::design::CONTENT_GAP);
    photo_layout->setSpacing(style::design::CONTENT_GAP);
    auto photo_header = new QWidget; auto photo_top = new QHBoxLayout(photo_header);
    photo_top->setContentsMargins(0, 0, 0, 0); photo_top->setSpacing(8);
    auto* photo_title = new QLabel; photo_title->setObjectName(QStringLiteral("photoPageTitle"));
    photo_title->setTextFormat(Qt::PlainText); photo_top->addWidget(photo_title, 1);
    auto* album_list = new QComboBox;
    album_list->setObjectName(QStringLiteral("photoAlbums"));
    album_list->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    album_list->setMinimumContentsLength(8);
    album_list->setMaximumWidth(180);
    photo_top->addWidget(album_list);
    auto* photo_new_album = make_button("photoNewAlbum", photo_header);
    photo_new_album->setEnabled(false); photo_top->addWidget(photo_new_album);
    // "Fotos hinzufügen" (translations.json): the port imports single pictures
    // into the device instead of a full PC photo sync.
    auto* photo_add = make_button("photoAdd", photo_header);
    photo_add->setEnabled(false); photo_top->addWidget(photo_add);
    auto* photo_pages = new QStackedWidget;
    photo_pages->setObjectName(QStringLiteral("photoPages"));
    photo_layout->addWidget(photo_pages);
    auto* gallery_page = new QWidget;
    auto* photo_gallery_layout = new QVBoxLayout(gallery_page);
    photo_gallery_layout->setContentsMargins(0, 0, 0, 0);
    photo_gallery_layout->setSpacing(style::design::CONTENT_GAP);
    photo_gallery_layout->addWidget(photo_header);
    auto* grid = new QListWidget; grid->setObjectName(QStringLiteral("photoGrid"));
    grid->setViewMode(QListView::IconMode); grid->setResizeMode(QListView::Adjust);
    grid->setMovement(QListView::Static); grid->setUniformItemSizes(true);
    grid->setIconSize(QSize(96, 96)); grid->setGridSize(QSize(112, 128)); grid->setWordWrap(true);
    grid->setSelectionMode(QAbstractItemView::SingleSelection);
    photo_gallery_layout->addWidget(grid, 1);
    auto* empty_layout = new QVBoxLayout(grid->viewport());
    auto* photo_empty = new QLabel;
    photo_empty->setObjectName(QStringLiteral("photoEmpty"));
    empty_layout->addWidget(photo_empty, 0, Qt::AlignCenter);
    photo_pages->addWidget(gallery_page);
    auto* viewer_pane = new QWidget;
    auto viewer_layout = new QVBoxLayout(viewer_pane);
    viewer_layout->setContentsMargins(0, 0, 0, 0); viewer_layout->setSpacing(style::design::CONTROL_GAP);
    auto* photo_back = new QPushButton;
    photo_back->setObjectName(QStringLiteral("photoBack"));
    viewer_layout->addWidget(photo_back, 0, Qt::AlignLeft);
    auto* viewer_title = new QLabel; viewer_title->setObjectName(QStringLiteral("photoViewerTitle"));
    viewer_title->setTextFormat(Qt::PlainText); viewer_title->setWordWrap(true);
    viewer_layout->addWidget(viewer_title);
    auto* viewer_preview = new PhotoPreview; viewer_preview->setObjectName(QStringLiteral("photoViewerPreview"));
    viewer_preview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    viewer_preview->setAlignment(Qt::AlignCenter);
    // photoViewer.py:150/318: the pane keeps the preview area and names its placeholder
    // instead of showing an empty box until a photo is selected.
    viewer_preview->setText(text("Foto auswählen", "Select a photo"));
    viewer_layout->addWidget(viewer_preview, 1);
    auto* viewer_summary = new QLabel; viewer_summary->setObjectName(QStringLiteral("photoViewerSummary"));
    viewer_summary->setTextFormat(Qt::PlainText); viewer_summary->setWordWrap(true);
    viewer_layout->addWidget(viewer_summary);
    auto* photo_actions = new QWidget(viewer_pane);
    auto* photo_action_layout = new FlowLayout(photo_actions, style::design::CONTROL_GAP);
    const auto viewer_button = [&](const char* name) {
        auto* button = make_button(name, viewer_pane);
        button->setEnabled(false); photo_action_layout->addWidget(button); return button;
    };
    viewer_button("photoExport"); viewer_button("photoAddToAlbum");
    viewer_button("photoRemoveFromAlbum"); viewer_button("photoDelete");
    viewer_layout->addWidget(photo_actions);
    photo_pages->addWidget(viewer_pane);
    // Footer note of the page: it names what the port really offers
    // (single-photo import) and what is still missing.
    auto* photo_note = new QLabel(photo_page); photo_note->setObjectName(QStringLiteral("photoPageNote"));
    photo_note->setTextFormat(Qt::PlainText); photo_note->setWordWrap(true); photo_note->setEnabled(false);
    photo_note->hide();
    central_->addWidget(photo_page); // kPagePhotos
    const auto open_photo = [this, grid, photo_pages, photo_back](QListWidgetItem* item) {
        if (!item || item->isHidden() || !grid->isVisible()) return;
        grid->setCurrentItem(item);
        photo_pages->setCurrentIndex(1);
        updatePhotoSelection();
        photo_back->setFocus(Qt::OtherFocusReason);
    };
    connect(grid, &QListWidget::itemClicked, this, open_photo);
    connect(grid, &QListWidget::itemActivated, this, open_photo);
    connect(photo_back, &QPushButton::clicked, this, [grid, photo_pages] {
        photo_pages->setCurrentIndex(0);
        grid->setFocus(Qt::OtherFocusReason);
    });
    connect(findChild<QPushButton*>(QStringLiteral("photoExport")), &QPushButton::clicked, this,
            &Window::exportPhoto);
    connect(findChild<QPushButton*>(QStringLiteral("photoNewAlbum")), &QPushButton::clicked, this,
            &Window::createPhotoAlbum);
    connect(findChild<QPushButton*>(QStringLiteral("photoAddToAlbum")), &QPushButton::clicked, this,
            &Window::addPhotoToAlbum);
    connect(findChild<QPushButton*>(QStringLiteral("photoRemoveFromAlbum")), &QPushButton::clicked, this,
            &Window::removePhotoFromAlbum);
    connect(findChild<QPushButton*>(QStringLiteral("photoDelete")), &QPushButton::clicked, this,
            &Window::deletePhoto);
    connect(findChild<QPushButton*>(QStringLiteral("photoAdd")), &QPushButton::clicked, this,
            &Window::addPhotos);
    connect(album_list, &QComboBox::currentIndexChanged, this, &Window::filterPhotoGrid);

    // ── page 5: the settings file of the port (settings_store.hpp) ─────────
    // Reference: the settings page writes settings.json through its settings
    // service. The port interprets ui_language, theme_mode and log_dir and keeps
    // every other key of the file (settings_persistence.py:80-145).
    auto settings_page = new QWidget; settings_page->setObjectName(QStringLiteral("pageSettings"));
    settings_page->setProperty("available", true);
    auto settings_layout = new QVBoxLayout(settings_page);
    settings_layout->setContentsMargins(style::design::PAGE_MARGIN, style::design::SECTION_GAP,
                                       style::design::PAGE_MARGIN, style::design::CONTENT_GAP);
    auto* settings_title = new QLabel; settings_title->setObjectName(QStringLiteral("settingsPageTitle"));
    settings_title->setTextFormat(Qt::PlainText); settings_layout->addWidget(settings_title);
    settings_layout->setSpacing(style::design::SECTION_GAP);
    auto* settings_body = new QWidget(settings_page);
    settings_body->setMaximumWidth(680);
    auto* settings_form = new QFormLayout(settings_body);
    settings_form->setContentsMargins(0, 0, 0, 0);
    settings_form->setSpacing(style::design::CONTROL_GAP);
    settings_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* settings_scroll = new QScrollArea(settings_page);
    settings_scroll->setObjectName(QStringLiteral("settingsScroll"));
    settings_scroll->setWidgetResizable(true);
    settings_scroll->setFrameShape(QFrame::NoFrame);
    auto* settings_content = new QWidget;
    settings_content->setObjectName(QStringLiteral("settingsContent"));
    auto* settings_content_layout = new QVBoxLayout(settings_content);
    settings_content_layout->setContentsMargins(0, 0, 0, 0);
    auto* form_column = new QHBoxLayout;
    form_column->addWidget(settings_body, 1);
    form_column->addStretch();
    settings_content_layout->addLayout(form_column);
    settings_content_layout->addStretch(1);
    settings_scroll->setWidget(settings_content);
    settings_layout->addWidget(settings_scroll, 1);
    const auto settings_section = [settings_form](const char* name) {
        auto* heading = new QLabel;
        heading->setObjectName(QString::fromLatin1(name));
        heading->setProperty("sectionHeading", true);
        if (settings_form->rowCount() > 0) heading->setContentsMargins(0, style::design::CONTENT_GAP, 0, 0);
        settings_form->addRow(heading);
    };
    const auto form_label = [](const char* name, QWidget* field) {
        auto* label = new QLabel; label->setObjectName(QString::fromLatin1(name));
        label->setTextFormat(Qt::PlainText);
        label->setBuddy(field);
        return label;
    };
    settings_section("settingsDisplaySection");
    settings_language_ = new QComboBox; settings_language_->setObjectName(QStringLiteral("settingsLanguage"));
    settings_language_->addItems({QStringLiteral("Deutsch"), QStringLiteral("English")});
    settings_language_->setMaximumWidth(220);
    settings_form->addRow(form_label("settingsLanguageLabel", settings_language_), settings_language_);
    settings_theme_ = new QComboBox; settings_theme_->setObjectName(QStringLiteral("settingsTheme"));
    for (int index = 0; index < 3; ++index) settings_theme_->addItem(QString{});
    settings_theme_->setMaximumWidth(220);
    settings_form->addRow(form_label("settingsThemeLabel", settings_theme_), settings_theme_);
    settings_show_art_ = new SettingsSwitch;
    settings_show_art_->setObjectName(QStringLiteral("settingsShowArt"));
    settings_form->addRow(settings_show_art_);
    settings_quick_actions_ = new SettingsSwitch;
    settings_quick_actions_->setObjectName(QStringLiteral("settingsQuickActions"));
    settings_form->addRow(settings_quick_actions_);
    settings_section("settingsStorageSection");
    settings_backup_dir_ = new QLineEdit;
    settings_backup_dir_->setObjectName(QStringLiteral("settingsBackupDir"));
    settings_backup_dir_->setClearButtonEnabled(true);
    auto* backup_row = new QWidget; auto* backup_layout = new QHBoxLayout(backup_row);
    backup_layout->setContentsMargins(0, 0, 0, 0); backup_layout->setSpacing(8);
    backup_layout->addWidget(settings_backup_dir_, 1);
    auto* backup_browse = new QPushButton;
    backup_browse->setObjectName(QStringLiteral("settingsBackupBrowse"));
    backup_layout->addWidget(backup_browse);
    settings_form->addRow(form_label("settingsBackupLabel", settings_backup_dir_), backup_row);
    settings_max_backups_ = new QSpinBox;
    settings_max_backups_->setObjectName(QStringLiteral("settingsMaxBackups"));
    settings_max_backups_->setRange(1, 10);
    settings_max_backups_->setValue(5);
    settings_max_backups_->setFixedWidth(72);
    settings_form->addRow(form_label("settingsMaxBackupsLabel", settings_max_backups_), settings_max_backups_);
    settings_backup_reminder_ = new SettingsSwitch;
    settings_backup_reminder_->setObjectName(QStringLiteral("settingsBackupReminder"));
    settings_form->addRow(settings_backup_reminder_);
    settings_log_ = new QLineEdit; settings_log_->setObjectName(QStringLiteral("settingsLogDir"));
    settings_log_->setClearButtonEnabled(true);
    auto* log_row = new QWidget; auto* log_layout = new QHBoxLayout(log_row);
    log_layout->setContentsMargins(0, 0, 0, 0); log_layout->setSpacing(8);
    log_layout->addWidget(settings_log_, 1);
    auto* log_browse = new QPushButton; log_browse->setObjectName(QStringLiteral("settingsLogBrowse"));
    log_layout->addWidget(log_browse);
    settings_form->addRow(form_label("settingsLogLabel", settings_log_), log_row);
    auto* settings_path_label = new PageTitleLabel;
    settings_path_label->setObjectName(QStringLiteral("settingsPath"));
    settings_path_label->setTextFormat(Qt::PlainText);
    settings_form->addRow(form_label("settingsPathLabel", nullptr), settings_path_label);
    central_->addWidget(settings_page); // kPageSettings
    // Use the settings already read at the start of construction.
    { QSignalBlocker volume(playback_volume_); playback_volume_->setValue(settings_store_.playbackVolume()); }
    settings_path_label->setText(settings_store_.path());
    settings_path_label->setToolTip(settings_store_.path());
    {
        QSignalBlocker block(settings_theme_);
        settings_theme_->setCurrentIndex(themeIndex());
    }
    settings_log_->setText(settings_store_.logDirectory());
    settings_backup_dir_->setText(settings_store_.backupDirectory());
    settings_backup_reminder_->setChecked(settings_store_.backupReminder());
    {
        QSignalBlocker art(settings_show_art_), quick(settings_quick_actions_),
            backups(settings_max_backups_);
        settings_show_art_->setChecked(settings_store_.showArtworkInTracklist());
        settings_quick_actions_->setChecked(settings_store_.quickActions());
        settings_max_backups_->setValue(settings_store_.maxBackups());
    }
    // Every change is stored immediately, like the reference's settings service.
    connect(settings_language_, &QComboBox::currentIndexChanged, this, [this](int index) {
        settings_store_.setLanguage(index == 1 ? QStringLiteral("en") : QStringLiteral("de"));
        commitSettings();
        setEnglish(index == 1);
    });
    connect(settings_theme_, &QComboBox::currentIndexChanged, this, &Window::applyTheme);
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (settings_store_.themeMode() == QLatin1String("auto")) applyTheme(0);
    });
    connect(settings_log_, &QLineEdit::editingFinished, this, [this] {
        settings_store_.setLogDirectory(settings_log_->text().trimmed());
        commitSettings();
    });
    connect(log_browse, &QPushButton::clicked, this, [this] {
        const auto folder = QFileDialog::getExistingDirectory(
            this, text("Protokollordner", "Log folder"), settings_log_->text());
        if (folder.isEmpty()) return;
        settings_log_->setText(folder);
        settings_store_.setLogDirectory(folder);
        commitSettings();
    });
    connect(settings_show_art_, &QCheckBox::toggled, this, [this](bool on) {
        settings_store_.setShowArtworkInTracklist(on);
        commitSettings();
        applyShowArtworkSetting();
    });
    connect(settings_quick_actions_, &QCheckBox::toggled, this, [this](bool on) {
        settings_store_.setQuickActions(on);
        commitSettings();
        if (view_quick_actions_) {
            QSignalBlocker block(view_quick_actions_);
            view_quick_actions_->setChecked(on);
        }
        applyQuickActionsSetting();
    });
    connect(settings_backup_dir_, &QLineEdit::editingFinished, this, [this] {
        settings_store_.setBackupDirectory(settings_backup_dir_->text().trimmed());
        commitSettings();
    });
    connect(backup_browse, &QPushButton::clicked, this, [this] {
        const auto folder = QFileDialog::getExistingDirectory(
            this, text("Backup-Ordner", "Backup folder"), settings_backup_dir_->text());
        if (folder.isEmpty()) return;
        settings_backup_dir_->setText(folder);
        settings_store_.setBackupDirectory(folder);
        commitSettings();
    });
    connect(settings_max_backups_, &QSpinBox::valueChanged, this, [this](int value) {
        settings_store_.setMaxBackups(value);
        commitSettings();
    });
    connect(settings_backup_reminder_, &QCheckBox::toggled, this, [this](bool enabled) {
        settings_store_.setBackupReminder(enabled);
        commitSettings();
        if (enabled) checkBackupReminder(device_snapshot_);
    });
    setCentralWidget(body);

    progress_ = new QProgressBar; progress_->setRange(0, 0); progress_->setMaximumWidth(110); progress_->setMaximumHeight(12); progress_->setTextVisible(false); statusBar()->addPermanentWidget(progress_); progress_->hide();
    transfer_ = std::make_unique<TransferController>(true);
    // ── podcast pane: subscriptions of the device, their episodes, transfers ──
    // The podcast page presents both catalogues. Keep their command and selection
    // widgets private so Qt cannot offer a second browser in the dock menu.
    auto pane = new QWidget(this);
    pane->setObjectName(QStringLiteral("podcastDataHost"));
    pane->hide();
    auto pane_layout = new QVBoxLayout(pane); pane_layout->setContentsMargins(8, 8, 8, 8); pane_layout->setSpacing(6);
    auto buttons = new QHBoxLayout; buttons->setSpacing(8);
    const auto addButton = [&](const char* name) {
        auto* button = new QPushButton; button->setObjectName(name); buttons->addWidget(button); return button;
    };
    podcast_subscribe_button_ = addButton("podcastSubscribe");
    podcast_refresh_button_ = addButton("podcastRefresh");
    podcast_download_button_ = addButton("podcastDownload");
    podcast_send_button_ = addButton("podcastSend");
    podcast_remove_button_ = addButton("podcastRemove");
    podcast_settings_button_ = addButton("podcastSettings");
    podcast_apply_button_ = addButton("podcastApply");
    buttons->addStretch(1); pane_layout->addLayout(buttons);
    // The models live with the podcast page above; the dock only shows them.
    podcast_feed_table_ = new QTableView; podcast_feed_table_->setObjectName("podcastFeeds"); podcast_feed_table_->setModel(podcast_feeds_);
    podcast_episode_table_ = new QTableView; podcast_episode_table_->setObjectName("podcastEpisodes"); podcast_episode_table_->setModel(podcast_episode_filter_);
    // localPodcastBrowser.py:304-320: the dock's episode list offers the same commands
    // under the same conditions ("Folgen laden" needs a downloadable row, "Auf den iPod"
    // an open iPod, :314-315) and acts on the row under the cursor. The old menu reused
    // the global actions, whose enable state came from the dock's selection - which the
    // right-click may not have moved yet.
    podcast_episode_table_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(podcast_episode_table_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& point) {
                const auto index = podcast_episode_table_->indexAt(point);
                if (!index.isValid()) return;
                if (!podcast_episode_table_->selectionModel()->isSelected(index))
                    podcast_episode_table_->setCurrentIndex(index);
                // The table is filtered, so its row maps back to the show's episode list.
                const int feed_row = podcast_feed_table_->currentIndex().row() >= 0
                                         ? podcast_feed_table_->currentIndex().row()
                                         : podcastSelectedFeedRow();
                const int episode_row =
                    podcast_episode_filter_ ? podcast_episode_filter_->mapToSource(index).row() : -1;
                if (feed_row < 0 || episode_row < 0) return;
                const auto rows = std::vector<PodcastRow>{{feed_row, episode_row}};
                QMenu menu(this);
                if (podcasts_ && podcast_local_) {
                    addPodcastEpisodeActions(&menu, rows, feed_row);
                    menu.addSeparator();
                }
                if (podcasts_ && podcasts_->opened()) menu.addAction(podcast_remove_);
                menu.exec(podcast_episode_table_->viewport()->mapToGlobal(point));
            });
    // The subscription list of the dock is the other "Podcast-Abo" area: the show
    // commands (info, favorite, feed URL) and the episode commands for the show's rows,
    // followed by ending the subscription.
    podcast_feed_table_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(podcast_feed_table_, &QWidget::customContextMenuRequested, this,
            [this](const QPoint& point) {
                const auto index = podcast_feed_table_->indexAt(point);
                if (!index.isValid()) return;
                if (!podcast_feed_table_->selectionModel()->isSelected(index))
                    podcast_feed_table_->setCurrentIndex(index);
                const int feed_row = index.row();
                const auto rows = podcastRowsOfFeed(feed_row);
                QMenu menu(this);
                if (podcasts_ && podcast_local_) {
                    addPodcastEpisodeActions(&menu, rows, feed_row, true);
                } else if (podcasts_ && podcasts_->opened()) {
                    menu.addAction(podcast_remove_);
                }
                menu.exec(podcast_feed_table_->viewport()->mapToGlobal(point));
            });

    for (auto* view : {podcast_feed_table_, podcast_episode_table_}) {
        view->setSelectionBehavior(QAbstractItemView::SelectRows); view->setSelectionMode(QAbstractItemView::SingleSelection);
        view->setEditTriggers(QAbstractItemView::NoEditTriggers); view->setAlternatingRowColors(false); view->setShowGrid(false);
        view->setWordWrap(false); view->verticalHeader()->hide(); view->verticalHeader()->setDefaultSectionSize(style::design::LIST_ROW_HEIGHT);
        view->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    }
    pane_layout->addWidget(podcast_feed_table_, 1);
    // The device browser's own settings strip (podcastBrowser.py:1984-2021). The dock's
    // "Ablage-Einstellungen" button toggles it; the values belong to the selected show.
    dock_feed_settings_ = new PodcastFeedSettings(
        podcasts_.get(),
        [this] { return podcastSelectedFeedRow(); },
        QStringLiteral("podcastDockFeedSettings"),
        [this](const char* german, const char* english) { return text(german, english); });
    dock_feed_settings_->status = [this](const QString& message) {
        setPodcastStatus(message);
        statusBar()->showMessage(message, 5000);
    };
    pane_layout->addWidget(dock_feed_settings_);
    pane_layout->addWidget(podcast_episode_table_, 2);
    podcast_progress_ = new QProgressBar; podcast_progress_->setObjectName("podcastProgress"); podcast_progress_->setRange(0, 0);
    podcast_progress_->setTextVisible(false); podcast_progress_->setMaximumHeight(12); podcast_progress_->hide(); pane_layout->addWidget(podcast_progress_);
    podcast_status_ = new QLabel; podcast_status_->setObjectName("podcastStatus"); podcast_status_->setWordWrap(true);
    podcast_status_->setTextFormat(Qt::PlainText); pane_layout->addWidget(podcast_status_);
    // The dock is the port's data host for the feed/episode models and their commands;
    // the reference shows podcasts as a page (musicBrowser.stack index 2) and the port
    // has that page. Nothing raises this pane, so it never appears below the list.
    connect(podcast_feed_table_->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex& current) {
                if (current.isValid()) podcast_selected_row_ = current.row();
                // Selecting a show only re-reads that show's episodes: the template calls
                // _show_episodes(updated) for the selected feed (podcastBrowser.py:2654-2660)
                // and does not rebuild the catalogue or the tree. Rebuilding them here made
                // every click in the list copy tens of megabytes.
                applyPodcastFeedSelection(current.isValid() ? current.row() : podcast_selected_row_);
                updatePodcastActions();
                updatePodcastFeedSettings();
            });
    connect(podcast_subscribe_button_, &QPushButton::clicked, this, &Window::subscribePodcast);
    connect(podcast_refresh_button_, &QPushButton::clicked, this, &Window::refreshPodcast);
    connect(podcast_download_button_, &QPushButton::clicked, this, &Window::downloadPodcast);
    connect(podcast_send_button_, &QPushButton::clicked, this, &Window::sendPodcastToDevice);
    connect(podcast_remove_button_, &QPushButton::clicked, this, &Window::removePodcast);
    connect(podcast_settings_button_, &QPushButton::clicked, this, &Window::editPodcastSettings);
    connect(podcast_apply_button_, &QPushButton::clicked, this, &Window::applyPodcastSlots);
    podcast_poll_.setInterval(120); connect(&podcast_poll_, &QTimer::timeout, this, &Window::pollPodcasts);
    auto* smart_clock = new QTimer(this);
    smart_clock->setInterval(60000);
    connect(smart_clock, &QTimer::timeout, this, [this] {
        if (!busy_ && currentPage() == kPageLibrary && library_category_ == kPlaylistCategoryRow &&
            library_playlists_ && library_playlists_->currentItem() &&
            library_playlists_->currentItem()->data(Qt::UserRole + 2).toBool()) applyLocalPlaylist();
    });
    smart_clock->start();
    playback_poll_.setInterval(500); connect(&playback_poll_, &QTimer::timeout, this, &Window::pollPlayback);
    cancel_ = new QAction(this); cancel_->setShortcut(QKeySequence(Qt::Key_Escape)); addAction(cancel_); connect(cancel_, &QAction::triggered, this, [this] {
        if (transfer_->progress().active()) { transfer_->cancel(); return; }
        if (podcasts_ && podcasts_->progress().active()) {
            if (podcast_refresh_run_ != PodcastRefresh::none) {
                podcast_refresh_run_ = PodcastRefresh::none;
                clearPodcastQueue();
                podcast_tree_view_->viewport()->update();
            }
            if (podcast_download_running_) download_cancelling_ = true;
            podcasts_->cancel();
            updatePodcastActions();
            return;
        }
        if (import_running_) { if (import_stop_) import_stop_->request_stop(); return; }
        debounce_.stop(); reader_.cancel();
    });
    // Media files can be dropped onto "Music", "Podcasts" or "Audiobooks" of the
    // open device. The drop only starts a confirmed, cancelled-safe transfer.
    // Dropping files onto the device list adds them (podsyncHeader.py:45/docstring):
    // the track table is the visible surface, so it is the drop target.
    table_->viewport()->setAcceptDrops(true);
    podcast_tree_view_->installEventFilter(this);
    table_->viewport()->installEventFilter(this);
    // The sidebar is the drop target of the reference (window_layout.py:72-81,
    // podcastDrag.py:11-18): the pane accepts the drop, the row under the cursor
    // decides the category. Installed after the whole construction, so no half-built
    // window sees an event.
    sidebar_->installEventFilter(this);
    // The library page's table refits its columns when its own viewport changes size
    // too (MBListView refits its list on resize); without this a resized page keeps the
    // old widths and the last column ends under the pane's right edge. Only the resize
    // event is handled there - the drop target stays the device's table.
    if (auto* library_table = findChild<QTableView*>(QStringLiteral("libraryTable")))
        library_table->viewport()->installEventFilter(this);
    transfer_poll_.setInterval(120); connect(&transfer_poll_, &QTimer::timeout, this, &Window::pollTransfer);
    import_poll_.setInterval(120); connect(&import_poll_, &QTimer::timeout, this, &Window::pollImport);
    integrity_poll_.setInterval(120); connect(&integrity_poll_, &QTimer::timeout, this, &Window::pollIntegrity);
    artwork_poll_.setInterval(60); connect(&artwork_poll_, &QTimer::timeout, this, &Window::pollArtworkPrefetch);
    debounce_.setSingleShot(true); debounce_.setInterval(180); connect(&debounce_, &QTimer::timeout, this, [this] {
        if (!snapshot_ || opening_) return;
        auto filter = requested_; filter.search = search_->text().toUtf8().toStdString(); submit(std::move(filter));
    });
    connect(search_, &QLineEdit::textChanged, this, [this] { if (snapshot_ && !opening_) debounce_.start(); });
    tracks_->requestSort = [this](TrackSort key, Qt::SortOrder order) {
        if (!snapshot_ || opening_) return;
        auto filter = requested_; filter.sort = key; filter.ascending = order == Qt::AscendingOrder; submit(std::move(filter));
    };
    table_->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    table_->setSortingEnabled(true);
    // Every selection-driven action follows the view in front (podsyncHeader.py:216-278
    // re-derives the menu actions; the port does it on the selection change as well, so
    // the library page and the device page drive the same enablement).
    const auto refresh_from_selection = [this] {
        updateDeviceActions();
        updatePlaylistActions();
        updatePlaybackActions();
    };
    connect(table_->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            refresh_from_selection);
    connect(library_list_, &QStackedWidget::currentChanged, this, refresh_from_selection);
    connect(central_, &QStackedWidget::currentChanged, this, [this](int page) {
        updatePodcastLayout();
        updateLibraryNavigation();
        device_playlists_->setVisible(page == kPageDevice && device_playlist_mode_ &&
                                      snapshot_ && !snapshot_->host_index && device_playlists_->count() > 0);
    });
    if (auto* library_table = findChild<QTableView*>(QStringLiteral("libraryTable")))
        connect(library_table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
                refresh_from_selection);
    for (auto* view : {table_, findChild<QTableView*>(QStringLiteral("libraryTable"))})
        if (view) connect(view, &QTableView::doubleClicked, this, [this](const QModelIndex&) {
            if (QApplication::mouseButtons().testFlag(Qt::LeftButton)) playSelected();
        });
    connect(tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        activateSource(false, current);
    });
    connect(pc_tree_->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) { activateSource(true, current); });
    poll_.setInterval(20); connect(&poll_, &QTimer::timeout, this, &Window::poll);
    search_->setEnabled(false);
    // Nothing is open yet: the podcast actions start disabled instead of
    // offering a subscription that has nowhere to be stored.
    refreshPodcastViews();
    // Sidebar categories select the pages (app.py:1126-1134). The reference
    // starts on "Tracks" (sidebar.py:1083); the port opens its index-0 page.
    sidebar_->category_changed = [this](int category) { showCategory(category); };
    // The tag-fix row opens the normalizer, like the sidebar row of the reference
    // (sidebar.py:1032) and the iPod menu entry.
    sidebar_->tag_fixes_activated = [this] { showTagNormalization(); };
    // The "Backups" row of the VERWALTUNG section (sidebar.py:1029) opens the same
    // dialog as the iPod menu.
    sidebar_->backups_activated = [this] { showDeviceBackups(); };
    sidebar_->clearCategory();
    restore_category_ = kSidebarDeviceCategory;
    refreshThemeIcons();
    setEnglish(english_);
    // The stored column layout of the template applies to the empty list as well, so the
    // first opened library does not jump from default widths to the stored ones.
    tracks_->artwork_for = [this](const LibraryTrack& track) { return artworkIcon(track); };
    tracks_->content(TrackModel::Content::music);
    // Column set, widths and the taller row of the artwork column all follow the stored
    // settings, so the empty list already looks like the loaded one. The content is set
    // first: it rebuilds the columns, which the layout then measures once.
    applyShowArtworkSetting();
    // "Schnell-Buttons in Zeilen" (settings.json) is a property of the card delegate.
    applyQuickActionsSetting();
    // The stored counter mode of the podcast rows (settings.json).
    applyPodcastBadge(settings_store_.podcastBadge());
    restoreQueue();
    // infrastructure/local_index.py:69-74 restores the last snapshot of the
    // configured folders at start-up. The port wrote the index at import and then
    // started empty, so a chosen music folder looked "not saved": the library only
    // returned after another manual import.
    if (!settings_store_.mediaFolders().isEmpty() || settings_store_.hostCollection().startsWith("itunes:")) {
        const auto index = localLibraryDirectory() / "media-index.sqlite3";
        std::error_code error;
        if (std::filesystem::is_regular_file(index, error) && !error) {
            // Open the collection the last start used. Otherwise an index with two
            // scans asks "choose collection" on every start, and cancelling leaves the
            // remembered music folder invisible. A stored key that no longer exists is
            // dropped and the read is repeated without one (poll()).
            auto configuration = settings_store_.hostCollection().toStdString();
            if (configuration.empty()) {
                const auto entries = settings_store_.mediaFolders();
                const auto entry = entries.isEmpty() ? QJsonObject{} : entries.first().toObject();
                const auto directory = entry.value(QStringLiteral("directory")).toString();
                std::vector<std::string> types;
                for (const auto& type : entry.value(QStringLiteral("media_types")).toArray())
                    types.push_back(type.toString().toStdString());
                if (types.empty()) types = {"music", "video", "photo", "playlists"};
                if (!directory.isEmpty())
                    configuration = configuration_key(
                        fs_path(directory),
                        entry.value(QStringLiteral("recurse")).toBool(true), types);
            }
            openHostIndex(path(index), std::move(configuration));
        }
    }
}
QString Window::text(const char* german, const char* english) const { return QString::fromUtf8(english_ ? english : german); }
int Window::themeIndex() const {
    const auto mode = settings_store_.themeMode();
    return mode == QLatin1String("light") ? 1 : mode == QLatin1String("dark") ? 2 : 0;
}
void Window::applyTheme(int index) {
    index = std::clamp(index, 0, 2);
    const auto mode = index == 1 ? QStringLiteral("light") : index == 2 ? QStringLiteral("dark") : QStringLiteral("auto");
    if (settings_store_.themeMode() != mode) {
        settings_store_.setThemeMode(mode);
        commitSettings();
    }
    if (settings_theme_) {
        QSignalBlocker block(settings_theme_); settings_theme_->setCurrentIndex(index);
    }
    theme_actions_[index]->setChecked(true);
    // Reset an explicit override before looking up the system preference.
    if (theme_mode_ != index) {
        theme_mode_ = index;
        QGuiApplication::styleHints()->setColorScheme(index == 0 ? Qt::ColorScheme::Unknown :
            index == 1 ? Qt::ColorScheme::Light : Qt::ColorScheme::Dark);
    }
    const bool light = index == 1 || (index == 0 && QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light);
    const auto theme = light ? style::Theme::light : style::Theme::dark;
    if (!style::apply_theme(this, theme) || !header_connection_) return;
    refreshThemeIcons();
    updateConnectionLabel();
    refreshPlaybackBar();
}
void Window::refreshThemeIcons() {
    if (auto* brand = findChild<QPushButton*>("headerBrand")) brand->setIcon(style::symbol_icon(style::Symbol::brand));
    for (int category = 0; category < kMediaCategoryCount; ++category) {
        const auto icon = style::category_icon(category);
        if (auto* button = findChild<QPushButton*>(QStringLiteral("libraryLocal%1").arg(category)))
            button->setIcon(icon);
        if (auto* button = sidebar_->categoryButton(category)) button->setIcon(icon);
    }
    // Existing rows retain their identity and selection during a theme change.
    const auto playlist = style::symbol_icon(style::Symbol::playlist);
    for (auto* list : {library_playlists_, device_playlists_}) {
        if (!list) continue;
        for (int row = 0; row < list->count(); ++row)
            if (auto* item = list->item(row); !item->icon().isNull()) item->setIcon(playlist);
    }
    show_queue_->setIcon(playlist);
    if (playback_previous_) playback_previous_->setIcon(style::symbol_icon(style::Symbol::previous));
    if (album_back_) album_back_->setIcon(style::symbol_icon(style::Symbol::back));
    if (auto* back = findChild<QPushButton*>("photoBack")) back->setIcon(style::symbol_icon(style::Symbol::back));
    if (podcast_library_back_) podcast_library_back_->setIcon(style::symbol_icon(style::Symbol::back));
    if (library_podcast_back_) library_podcast_back_->setIcon(style::symbol_icon(style::Symbol::back));
    refresh_series_cover(findChild<QLabel*>("podcastSeriesCover"), library_podcast_shows_);
    if (playback_next_) playback_next_->setIcon(style::symbol_icon(style::Symbol::next));
    // Painted menu fallbacks use the foreground colour of the current theme.
    const auto icon = [](QAction* action, const char* theme, QChar glyph) {
        if (action) action->setIcon(style::theme_icon(theme, glyph));
    };
    icon(new_playlist_, "document-new", QChar(0x2B));
    icon(new_smart_playlist_, "document-new", QChar(0x2B));
    icon(add_files_, "document-open", QChar(0x2B));
    icon(import_, "folder-open", QChar(0x2B));
    icon(music_folders_, "folder-music", QChar(0x266B));
    icon(open_, "document-open", QChar(0x2B));
    icon(open_pc_, "computer", QChar(0x1F4BB));
    icon(podcast_subscribe_, "list-add", QChar(0x2B));
    icon(copy_, "edit-copy", QChar(0x2398));
    icon(delete_selection_, "edit-delete", QChar(0x2013));
    icon(playlist_rules_, "document-properties", QChar(0x2699));
    icon(playlist_delete_, "edit-delete", QChar(0x2013));
    icon(settings_, "preferences-system", QChar(0x2699));
    icon(select_device_, "drive-removable-media", QChar(0x1F4BD));
    icon(rescan_device_, "view-refresh", QChar(0x27F3));
    icon(manual_transfer_, "go-next", QChar(0x25B6));
    icon(sync_plan_, "system-run", QChar(0x21C4));
    icon(backups_, "document-save", QChar(0x1F4BE));
    icon(eject_, "media-eject", QChar(0x23CF));
    icon(about_, "help-about", QChar(0x003F));
}
void Window::setEnglish(bool english) {
    QCoreApplication::removeTranslator(&translation_);
    if (!english && (translation_.load("qtbase_de", QCoreApplication::applicationDirPath() + "/translations") || translation_.load("qtbase_de", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))) QCoreApplication::installTranslator(&translation_);
    english_ = english;
    {
        // A command-line language override applies to this session only.
        QSignalBlocker block(settings_language_);
        settings_language_->setCurrentIndex(english_ ? 1 : 0);
    }
    retranslate();
    QSignalBlocker block(tree_->selectionModel()), pc_block(pc_tree_->selectionModel());
    sources_->language(english); pc_sources_->language(english); tree_->expand(sources_->index(0, 0)); pc_tree_->expand(pc_sources_->index(0, 0));
    if (snapshot_) {
        auto active_tree = snapshot_->host_index ? pc_tree_ : tree_; auto model = snapshot_->host_index ? pc_sources_ : sources_;
        const auto selected = model->indexForFilter(committed_); active_tree->setCurrentIndex(selected); active_tree->expand(selected.parent());
    }
}
void Window::retranslate() {
    findChild<QAction*>("importItunesLibrary")->setText(text("iTunes-Mediathek importieren…", "Import iTunes Library…"));
    findChild<QAction*>("locateItunesMusic")->setText(text("Fehlende iTunes-Musikdateien suchen…", "Locate missing iTunes music files…"));
    if (auto* brand = findChild<QPushButton*>("headerBrand")) {
        brand->setToolTip(text("Zur Musik auf diesem PC", "Go to music on this PC"));
        brand->setAccessibleName(QStringLiteral("DeinTunes – ") + brand->toolTip());
    }
    // ── menu titles and entries (podsyncHeader.py:36-133; the labels are the
    // German sources of assets/translations.json with their English entries) ──
    file_menu_->setTitle(text("&Datei", "&File"));
    edit_menu_->setTitle(text("&Bearbeiten", "&Edit"));
    view_menu_->setTitle(text("&Anzeige", "&View"));
    show_duplicates_->setText(text("Doppelte Titel anzeigen…", "Show duplicate tracks…"));
    playback_menu_->setTitle(text("&Steuerung", "&Playback"));
    device_menu_->setTitle(text("&iPod", "&iPod"));
    help_menu_->setTitle(text("&Hilfe", "&Help"));
    new_menu_->setTitle(text("Neu", "New"));
    // podsyncHeader.py:188
    podcast_import_->setText(text("Podcast-Abos importieren…", "Import podcast subscriptions…"));
    new_playlist_->setText(text("Playlist…", "Playlist…"));
    new_smart_playlist_->setText(text("Intelligente Playlist…", "Smart playlist…"));
    if (preset_menu_ != nullptr)
        preset_menu_->setTitle(text("Intelligente Playlist aus Vorlage",
                                    "Smart playlist from template"));
    add_files_->setText(text("Dateien zur Mediathek hinzufügen…", "Add files to library…"));
    import_->setText(text("Ordner zur Mediathek hinzufügen…", "Add folder to library…"));
    music_folders_->setText(text("Musikordner festlegen…", "Choose music folders…"));
    library_maintenance_->setText(text("Lokale Mediathek sichern / übernehmen…", "Back up / import local library…"));
    delete_selection_->setText(text("Auswahl löschen…", "Delete selection…"));
    playlist_menu_->setTitle(text("Playlist", "Playlist"));
    playlist_rules_->setText(text("Regeln bearbeiten…", "Edit rules…"));
    playlist_delete_->setText(text("Playlist löschen…", "Delete playlist…"));
    podcast_row_settings_->setText(text("Podcast-Einstellungen", "Podcast settings"));
    marked_menu_->setTitle(text("Lokale Titel für intelligente Playlists", "Local tracks for smart playlists"));
    marked_check_->setText(text("Auswahl markieren", "Check selection"));
    marked_uncheck_->setText(text("Markierung der Auswahl aufheben", "Uncheck selection"));
    settings_->setText(text("Einstellungen…", "Settings…"));
    overview_->setText(text("Bibliotheksübersicht", "Library overview"));
    view_local_menu_->setTitle(text("Auf diesem PC", "On this PC"));
    view_device_menu_->setTitle(text("Auf diesem iPod", "On this iPod"));
    for (int index = 0; index < kMediaCategoryCount; ++index) {
        const QString name = text(categories_de[index], categories_en[index]);
        if (view_local_actions_[index]) view_local_actions_[index]->setText(name);
        if (view_device_actions_[index]) view_device_actions_[index]->setText(name);
    }
    podcast_view_menu_->setTitle(text("Podcastdarstellung", "Podcast view"));
    podcast_series_->setText(text("Podcasts", "Podcasts"));
    podcast_latest_->setText(text("Neueste Podcasts", "Latest podcasts"));
    podcast_loaded_->setText(text("Geladene Podcasts", "Downloaded podcasts"));
    podcast_unplayed_->setText(text("Nur ungespielte Folgen", "Only unplayed episodes"));
    if (podcast_badge_menu_) podcast_badge_menu_->setTitle(text("Zähler bei Podcasts", "Podcast badges"));
    if (podcast_badge_unplayed_) podcast_badge_unplayed_->setText(text("Ungehört", "Unplayed"));
    if (podcast_badge_not_transferred_)
        podcast_badge_not_transferred_->setText(text("Noch nicht auf diesem iPod", "Not on this iPod"));
    theme_menu_->setTitle(text("Erscheinungsbild", "Appearance"));
    const char* de[]{"System", "Hell", "Dunkel"}, *en[]{"System", "Light", "Dark"};
    for (int i = 0; i < 3; ++i) theme_actions_[i]->setText(QString::fromUtf8(english_ ? en[i] : de[i]));
    language_menu_->setTitle(text("Sprache / Language", "Sprache / Language"));
    findChild<QAction*>(QStringLiteral("language%1").arg(english_ ? 1 : 0))->setChecked(true);
    podcast_menu_->setTitle(text("&Podcast", "&Podcast"));
    devices_menu_->setTitle(text("Geräte", "Devices"));
    podcast_subscribe_->setText(text("Neuen Podcast abonnieren…", "Subscribe to a new podcast…"));
    podcast_refresh_->setText(text("Alle Feeds aktualisieren", "Refresh All Feeds"));
    podcast_download_->setText(text("Ausgewählte Folgen laden", "Download selected episodes"));
    retry_downloads_->setText(text("Fehlgeschlagene erneut versuchen", "Retry failed downloads"));
    podcast_send_->setText(text("Folge auf den iPod übertragen…", "Send episode to the iPod…"));
    podcast_remove_->setText(text("Podcast-Abo beenden…", "Unsubscribe from podcast…"));
    if (podcast_device_remove_)
        podcast_device_remove_->setText(text("Vom iPod entfernen…", "Remove from iPod…"));

    podcast_apply_->setText(text("Ablage anwenden…", "Apply storage rules…"));
    podcast_subscribe_button_->setText(text("Abo hinzufügen…", "Add…"));
    podcast_refresh_button_->setText(text("Aktualisieren", "Refresh"));
    podcast_download_button_->setText(text("Herunterladen…", "Download…"));
    podcast_downloads_->setText(text("Downloads…", "Downloads…"));       // podsyncHeader.py:196
    podcast_folder_->setText(text("Download-Ordner", "Download folder")); // :197
    podcast_send_button_->setText(text("Auf den iPod…", "To the iPod…"));
    podcast_remove_button_->setText(text("Entfernen", "Remove"));
    podcast_settings_button_->setText(text("Einstellungen…", "Settings…"));
    podcast_apply_button_->setText(text("Ablage anwenden…", "Apply…"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("podcastPageSubscribe"))) {
        button->setText(text("Neues Podcast-Abo…", "Subscribe to podcast…"));
        button->setToolTip(podcast_subscribe_->text());
    }
    if (podcast_pane_refresh_) {
        // The button sits in a narrow column, so it carries the short label and the full
        // wording as its tooltip.
        podcast_pane_refresh_->setText(text("Aktualisieren", "Refresh"));
        podcast_pane_refresh_->setToolTip(text("Alle Feeds aktualisieren", "Refresh all feeds"));
    }
    // The page's tree shows Status in the active language as well.
    if (podcast_tree_) podcast_tree_->language(english_);

    podcast_feeds_->language(english_); podcast_episodes_->language(english_);
    open_->setText(text("Datenbank öffnen…", "Open Database…"));
    open_pc_->setText(text("PC-Mediathekindex öffnen…", "Open PC Library Index…"));
    library_menu_->setTitle(text("Mediathek", "Library"));
    exit_->setText(text("Beenden", "Quit"));
    playback_play_->setText(text("Wiedergabe / Pause", "Play / Pause"));
    show_queue_->setText(text("Warteschlange", "Play queue"));
    queue_view_->setAccessibleName(show_queue_->text());
    queue_panel_->findChild<QPushButton*>("queueUp")->setText(text("Nach oben", "Move up"));
    queue_panel_->findChild<QPushButton*>("queueDown")->setText(text("Nach unten", "Move down"));
    queue_panel_->findChild<QPushButton*>("queueRemove")->setText(text("Entfernen", "Remove"));
    queue_panel_->findChild<QPushButton*>("queueClear")->setText(text("Liste leeren", "Clear queue"));
    enqueue_next_->setText(text("Als Nächstes spielen", "Play next"));
    enqueue_last_->setText(text("Später spielen", "Play later"));
    previous_track_->setText(text("Voriger Titel", "Previous track"));
    next_track_->setText(text("Nächster Titel", "Next track"));
    playback_pause_->setText(playback_paused_ ? text("Fortsetzen", "Resume") : text("Pause", "Pause"));
    playback_stop_->setText(text("Stoppen", "Stop"));
    select_device_->setText(text("iPod auswählen…", "Select iPod…"));
    rescan_device_->setText(text("Neu einlesen", "Rescan"));
    manual_transfer_->setText(text("Medien manuell auswählen und übertragen…", "Select and transfer media manually…"));
    playlist_transfer_->setText(text("Ausgewählte Playlist übertragen…", "Transfer selected playlist…"));
    sync_plan_->setText(text("Sync-Einstellungen…", "Sync settings…"));
    backups_->setText(text("Geräte-Backups…", "Device backups…"));
    device_tools_menu_->setTitle(text("Verwaltung", "Management"));
    storage_manage_->setText(text("Speicherverwaltung…", "Storage management…"));
    tag_normalize_->setText(text("Tags normalisieren…", "Normalize tags…"));
    photos_->setText(text("Fotos…", "Photos…"));
    device_info_->setText(text("Geräteinformationen…", "Device Information…"));
    integrity_->setText(text("Geräteprüfung…", "Check Device…"));
    protect_itunes_->setText(text("iTunes-Schutz anwenden…", "Apply iTunes Protection…"));
    commit_counts_->setText(text("Play Counts übernehmen…", "Commit play counts…"));
    remove_track_->setText(text("Titel vom iPod entfernen…", "Remove track from iPod…"));
    track_edit_->setText(text("Titel bearbeiten…", "Edit track…"));
    eject_->setText(text("Sicher auswerfen", "Safely eject"));
    open_logs_->setText(text("Protokollordner öffnen", "Open log folder"));
    playlist_add_->setText(text("Zu Playlist hinzufügen…", "Add to playlist…"));
    playlist_remove_->setText(text("Aus Playlist entfernen…", "Remove from playlist…"));
    index_remove_->setText(text("Aus dem PC-Index entfernen…", "Remove from PC index…"));
    copy_->setText(text("Kopieren", "Copy")); cancel_->setText(text("Abbrechen", "Cancel"));
    if (transfer_cancel_) transfer_cancel_->setText(text("Abbrechen", "Cancel"));
    about_->setText(text("Über DeinTunes…", "About DeinTunes…"));
    refreshPlaybackBar();
    // Header connection indicator (podsyncHeader.py:129, :313-317).
    updateConnectionLabel();
    search_->setPlaceholderText(text("Suchen", "Search")); search_->setAccessibleName(text("Auf dem iPod suchen", "Search this iPod")); tracks_->language(english_);
    if (auto* action = findChild<QAction*>("devicePlaylistInspect")) action->setText(text("iPod-Playlist: Informationen…", "iPod Playlist: Get Info…"));
    if (auto* action = findChild<QAction*>("devicePlaylistEdit")) action->setText(text("iPod-Playlist bearbeiten…", "Edit iPod Playlist…"));
    if (auto* find = findChild<QAction*>("findInView")) find->setText(text("Suchen…", "Find…"));
    if (podcast_filter_) { podcast_filter_->setPlaceholderText(text("Suchen", "Search")); podcast_filter_->setAccessibleName(text("Podcasts durchsuchen", "Search Podcasts")); }
    // ── sidebar and pages (DESKTOP-PLAN.md §2a) ───────────────────────────
    sidebar_->retranslate(english_);
    const auto page_label = [this](const char* name, const char* german, const char* english) {
        if (auto* label = findChild<QLabel*>(QString::fromLatin1(name))) label->setText(text(german, english));
    };
    page_label("libraryPageTitle", "Bibliothek", "Library");
    // The empty state of the page names the actions that fill a category; the title
    // and hint follow the category and are written by updateLibraryEmptyState().
    if (library_empty_music_folder_)
        library_empty_music_folder_->setText(text("Musikordner hinzufügen…", "Add music folder…"));
    if (library_empty_files_)
        library_empty_files_->setText(text("Dateien hinzufügen…", "Add files…"));
    if (library_empty_folder_)
        library_empty_folder_->setText(text("Ordner hinzufügen…", "Add folder…"));
    if (library_empty_subscribe_)
        library_empty_subscribe_->setText(text("Podcast abonnieren…", "Subscribe to podcast…"));
    if (library_empty_restore_) {
        library_empty_restore_->setText(
            text("Podcast-Abos aus Datei wiederherstellen…", "Restore podcast subscriptions…"));
        library_empty_restore_->setToolTip(
            text("Liest OPML oder die XML-Version einer iTunes-Mediathek.",
                 "Reads OPML or the XML export of an iTunes library."));
    }
    if (library_empty_new_playlist_)
        library_empty_new_playlist_->setText(text("Playlist erstellen…", "Create playlist…"));
    if (library_empty_new_smart_)
        library_empty_new_smart_->setText(text("Intelligente Playlist erstellen…",
                                               "Create smart playlist…"));
    if (library_empty_reset_)
        library_empty_reset_->setText(text("Alle Titel anzeigen", "Show all titles"));
    // Shell labels of the reference (podsyncShell.py:20/69) and the category rows
    // of "Auf diesem PC" beside the location bar.
    page_label("librarySectionLocal", "AUF DIESEM PC", "ON THIS PC");
    // The pane carries the local media categories, exactly like the View menu
    // (podsyncHeader.py:66-71). The device side is the right sidebar.
    for (int index = 0; index < kMediaCategoryCount; ++index) {
        const QString name = text(categories_de[index], categories_en[index]);
        if (auto* row = findChild<QPushButton*>(QStringLiteral("libraryLocal%1").arg(index)))
            row->setText(name);
    }
    // Toolbar of the library page (localMusicBrowser.py:141-160): the view box, the two
    // buttons and the search field of the template.
    if (auto* field = findChild<QLineEdit*>(QStringLiteral("libraryFilter"))) {
        const auto label = text("Titel, Interpret oder Album suchen", "Search for a title, artist or album");
        field->setPlaceholderText(text("Suchen", "Search"));
        field->setToolTip(label);
        field->setAccessibleName(label);
    }
    page_label("libraryNoMatches", "Keine passenden Titel", "No matching tracks");
    if (auto* button = findChild<QPushButton*>(QStringLiteral("librarySearchAllMusic")))
        button->setText(text("In allen Musiktiteln suchen", "Search all music"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("libraryClearSearch")))
        button->setText(text("Suche leeren", "Clear search"));
    if (auto* action = findChild<QAction*>(QStringLiteral("libraryRescanAction")))
        action->setText(text("Neu einlesen", "Rescan"));
    // localMusicBrowser.py:387-389 (context menu) and the transfer access point.
    if (library_edit_tags_) library_edit_tags_->setText(text("Tags bearbeiten…", "Edit tags…"));
    if (library_remove_) library_remove_->setText(text("Vom PC entfernen…", "Remove from the PC…"));
    if (transfer_to_ipod_) transfer_to_ipod_->setText(text("Auf den iPod übertragen…",
                                                           "Transfer to the iPod…"));
    if (library_group_) {
        const auto filter_label = text("Alben suchen", "Search albums");
        album_filter_->setPlaceholderText(filter_label);
        album_filter_->setAccessibleName(filter_label);
        album_gallery_->setAccessibleName(text("Alben", "Albums"));
        album_no_matches_->setText(text("Keine passenden Alben", "No matching albums"));
        album_back_->setText(text("Alle Alben", "All albums"));
        album_back_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
        library_group_model_->setEnglish(english_);
        refreshAlbumHeader();
        // localMusicBrowser.py:143: Titel, Alben, Künstler, Genres.
        const char* view_de[] = {"Titel", "Alben", "Künstler", "Genres"};
        const char* view_en[] = {"Titles", "Albums", "Artists", "Genres"};
        for (int index = 0; index < 4 && index < library_group_->count(); ++index)
            library_group_->setItemText(index, text(view_de[index], view_en[index]));
    }
    // The page's empty state offers the two ways to add a subscription; the title and
    // hint follow the catalogue state (updatePodcastEmptyState).
    if (podcast_empty_restore_) {
        podcast_empty_restore_->setText(
            text("Podcast-Abos aus Datei wiederherstellen…", "Restore podcast subscriptions…"));
        podcast_empty_restore_->setToolTip(
            text("Liest OPML oder die XML-Version einer iTunes-Mediathek.",
                 "Reads OPML or the XML export of an iTunes library."));
    }
    // Which catalogue the page shows follows the open source; updatePodcastMode()
    // writes the hint (device or this PC).
    updatePodcastMode();
    // The library pane's second face and the page's podcast controls. The pane is
    // 248 px wide, so the back entry keeps a short label and the full word in its
    // tooltip (a clipped button fails the layout walk).
    if (library_podcast_back_) {
        library_podcast_back_->setText(text("Übersicht", "Overview"));
        library_podcast_back_->setToolTip(text("Bibliotheksübersicht", "Library overview"));
    }
    page_label("libraryPodcastSection", "PODCASTS", "PODCASTS");
    if (podcast_mode_shows_)
        podcast_mode_shows_->setText(text("Podcasts", "Podcasts"));
    if (podcast_library_back_) {
        podcast_library_back_->setText(text("Zur Mediathek-Ansicht", "Back to Library"));
        podcast_library_back_->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
    }
    if (podcast_mode_latest_)
        podcast_mode_latest_->setText(text("Neueste", "Latest"));
    if (podcast_mode_loaded_)
        podcast_mode_loaded_->setText(text("Geladen", "Downloaded"));
    if (podcast_more_) podcast_more_->setText(text("Mehr laden", "Load more"));
    if (podcast_all_) podcast_all_->setText(text("Alle Folgen laden", "Load all episodes"));
    if (podcast_latest_range_) {
        const char* range_de[] = {"Letzte 7 Tage", "Letzte 14 Tage", "Letzte 90 Tage",
                                  "Letztes Jahr", "Alle Folgen"};
        const char* range_en[] = {"Last 7 days", "Last 14 days", "Last 90 days",
                                  "Last year", "All episodes"};
        for (int index = 0; index < 5 && index < podcast_latest_range_->count(); ++index)
            podcast_latest_range_->setItemText(index, text(range_de[index], range_en[index]));
        if (podcast_latest_range_->count() > 5)
            podcast_latest_range_->setItemText(
                podcast_latest_range_->count() - 1,
                podcast_latest_custom_days_ > 0
                    ? text("%1 Tage", "%1 days").arg(QString::number(podcast_latest_custom_days_))
                    : QStringLiteral("…"));
    }
    // The pane list names the shows in the active language (the counts as well).
    refreshPodcastShowList();
    page_label("syncPageTitle", "Sync", "Sync");
    // Library sync row: the reference's modes and its "Sync-Vorschau".
    page_label("librarySyncModeLabel", "Bibliotheks-Sync", "Library sync");
    if (library_sync_mode_) {
        library_sync_mode_->setItemText(0, sync_dialog_manual_mode(english_));
        library_sync_mode_->setItemText(1, sync_dialog_mirror_mode(english_));
        library_sync_mode_->setItemText(2, sync_dialog_session_mode(english_));
    }
    if (library_sync_button_)
        library_sync_button_->setText(text("Sync-Vorschau…", "Sync preview…"));
    refreshLibrarySyncControls();
    // Playlist sync row: the managed playlist files of the configured folders.
    page_label("playlistSyncScopeLabel", "Playlist-Sync", "Playlist sync");
    if (playlist_sync_scope_) {
        playlist_sync_scope_->setItemText(0, text("Alle Playlists", "All playlists"));
        playlist_sync_scope_->setItemText(1, text("Nur Auswahl", "Selection only"));
    }
    if (playlist_sync_button_)
        playlist_sync_button_->setText(text("Playlist-Vorschau…", "Playlist preview…"));
    refreshPlaylistSyncControls();
    page_label("photoPageTitle", "Fotos", "Photos");
    findChild<QComboBox*>("photoAlbums")->setAccessibleName(text("Fotoalbum", "Photo album"));
    auto* photo_back = findChild<QPushButton*>("photoBack");
    photo_back->setText(text("Zur Fotoübersicht", "Back to photos"));
    photo_back->setShortcut(QKeySequence(Qt::ALT | Qt::Key_Left));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoNewAlbum")))
        button->setText(text("Neues Album…", "New Album…"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAdd")))
        button->setText(text("Fotos hinzufügen", "Add photos"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoExport")))
        button->setText(text("Exportieren…", "Export…"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAddToAlbum")))
        button->setText(text("Zu Album hinzufügen", "Add to Album"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoRemoveFromAlbum")))
        button->setText(text("Aus Album entfernen", "Remove from Album"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoDelete")))
        button->setText(text("Foto löschen", "Delete Photo"));
    // "Fotos hinzufügen" writes single photos into the device shards
    // (Window::addPhotos); albums, album membership, export and deletion are
    // implemented as well - they act on the selected photo.
    page_label("photoPageNote",
               "„Fotos hinzufügen“ schreibt einzelne Bilder auf das Gerät; Alben anlegen, "
               "Albumzuordnung, Export und Löschen arbeiten auf dem ausgewählten Foto.",
               "\"Add photos\" writes single pictures to the device; new albums, album "
               "membership, export and deletion work on the selected photo.");
    page_label("settingsPageTitle", "Einstellungen", "Settings");
    page_label("settingsDisplaySection", "Oberfläche", "Interface");
    page_label("settingsStorageSection", "Dateien und Backups", "Files and backups");
    page_label("settingsLanguageLabel", "Sprache", "Language");
    page_label("settingsThemeLabel", "Erscheinungsbild", "Appearance");
    // The ported options of the reference's settings page.
    if (settings_show_art_)
        settings_show_art_->setText(text("Cover in Titellisten", "Artwork in track lists"));
    if (settings_quick_actions_)
        settings_quick_actions_->setText(text("Schnell-Buttons in Zeilen",
                                              "Quick buttons in rows"));
    page_label("settingsBackupLabel", "Backup-Ordner", "Backup folder");
    page_label("settingsMaxBackupsLabel", "Snapshots je Gerät", "Snapshots per device");
    settings_backup_reminder_->setText(text("Alle 50 Tage an iPod-Backup erinnern",
                                            "Remind me to back up the iPod every 50 days"));
    if (auto* button = findChild<QPushButton*>(QStringLiteral("settingsBackupBrowse")))
        button->setText(text("Wählen…", "Choose…"));
    if (view_quick_actions_)
        view_quick_actions_->setText(text("Schnell-Buttons in Zeilen",
                                          "Quick buttons in rows"));
    page_label("settingsLogLabel", "Protokollordner", "Log folder");
    page_label("settingsPathLabel", "Einstellungsdatei", "Settings file");
    if (auto* button = findChild<QPushButton*>(QStringLiteral("settingsLogBrowse")))
        button->setText(text("Wählen…", "Choose…"));
    if (settings_theme_) {
        // The three appearance entries follow the active language
        // (podsyncHeader.py:86-90).
        const char* theme_de[]{"System", "Hell", "Dunkel"}, *theme_en[]{"System", "Light", "Dark"};
        QSignalBlocker block(settings_theme_);
        for (int index = 0; index < 3 && index < settings_theme_->count(); ++index)
            settings_theme_->setItemText(index, QString::fromUtf8(english_ ? theme_en[index] : theme_de[index]));
    }
    // The status line under the library list keeps its wording in the active
    // language; the count follows the current filter.
    updateLibraryStatus();
    // The navigation list also carries the created playlists, so it is refreshed with
    // the same publish (creating one used to leave no trace in the window).
    refreshLocalPlaylists();
    // The device page's playlist list carries section headers and playlist titles, so it
    // follows the language like every other list of the window.
    updateDevicePlaylists();
    updateDeviceLabel();
    if (!snapshot_) setWindowTitle(QStringLiteral("DeinTunes"));
    else {
        QString suffix;
        if (deviceRoot() && !device_label_.isEmpty()) suffix = QStringLiteral(" · ") + device_label_;
        setWindowTitle((snapshot_->host_index ? text("PC-Mediathekindex", "PC Library Index")
                                              : QFileInfo(path(snapshot_->source_path)).fileName()) +
                       QStringLiteral(" — DeinTunes") + suffix);
    }
    // Der Build-Stempel hängt dauerhaft am Titel: er wird hier gesetzt, weil
    // updateHeading() den Titel nach jedem Publizieren neu schreibt. So lässt
    // sich jederzeit ablesen, welche Übersetzung wirklich läuft.
    if (const auto version = QCoreApplication::applicationVersion(); !version.isEmpty())
        setWindowTitle(windowTitle() + QStringLiteral("  [") + version + QStringLiteral("]"));
    // The device card is only re-counted when another library was published;
    // a language change rebuilds its texts from the stored state.
    if (device_snapshot_.get() != sidebar_snapshot_) updateSidebarInfo();
    // Keep the current page (clamped) and the selected category (app.py:1216).
    applyPageState();
    refreshSyncPlan();
    refreshLibrarySyncControls();
    refreshPhotoPage();
    updateHeading();
    if (snapshot_ && !busy_) statusBar()->showMessage(QString::number(tracks_->rowCount()) + text(" Titel", " tracks"));
}
QWidget* Window::createLibraryEmptyState(QWidget* parent) {
    // One panel for every empty category: a title, an explanation and the actions
    // that fill the category. Only the buttons the category needs are shown, so
    // "Musik" offers a music folder while "Playlists" offers a new playlist.
    auto* panel = new QWidget(parent);
    panel->setObjectName(QStringLiteral("libraryEmpty"));
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(8);
    layout->addStretch(1);
    library_empty_title_ = new QLabel(panel);
    library_empty_title_->setObjectName(QStringLiteral("libraryEmptyTitle"));
    library_empty_title_->setTextFormat(Qt::PlainText);
    library_empty_title_->setAlignment(Qt::AlignHCenter);
    layout->addWidget(library_empty_title_);
    library_empty_hint_ = new QLabel(panel);
    library_empty_hint_->setObjectName(QStringLiteral("libraryEmptyHint"));
    library_empty_hint_->setTextFormat(Qt::PlainText);
    library_empty_hint_->setWordWrap(true);
    library_empty_hint_->setAlignment(Qt::AlignHCenter);
    library_empty_hint_->hide();
    auto* actions = new QVBoxLayout;
    actions->setSpacing(6);
    const auto add_button = [this, panel, actions](const char* name) {
        auto* button = new QPushButton(panel);
        button->setObjectName(QString::fromLatin1(name));
        // One action per line, centred: a horizontal row of long labels is squeezed
        // below its hint on a narrow page and cuts the text (the layout walk of
        // qt-window-tests fails on exactly that).
        actions->addWidget(button, 0, Qt::AlignHCenter);
        return button;
    };
    library_empty_music_folder_ = add_button("libraryEmptyMusicFolder");
    connect(library_empty_music_folder_, &QPushButton::clicked, this,
            &Window::chooseMusicFolders);
    library_empty_files_ = add_button("libraryEmptyAddFiles");
    connect(library_empty_files_, &QPushButton::clicked, this, [this] {
        if (add_files_) add_files_->trigger();
    });
    library_empty_folder_ = add_button("libraryEmptyAddFolder");
    connect(library_empty_folder_, &QPushButton::clicked, this, [this] {
        if (import_) import_->trigger();
    });
    library_empty_subscribe_ = add_button("libraryEmptySubscribe");
    connect(library_empty_subscribe_, &QPushButton::clicked, this, &Window::subscribePodcast);
    library_empty_restore_ = add_button("libraryEmptyRestore");
    connect(library_empty_restore_, &QPushButton::clicked, this,
            &Window::importPodcastSubscriptions);
    library_empty_new_playlist_ = add_button("libraryEmptyNewPlaylist");
    connect(library_empty_new_playlist_, &QPushButton::clicked, this, &Window::createPlaylist);
    library_empty_new_smart_ = add_button("libraryEmptyNewSmart");
    connect(library_empty_new_smart_, &QPushButton::clicked, this, &Window::createSmartPlaylist);
    library_empty_reset_ = add_button("libraryEmptyReset");
    connect(library_empty_reset_, &QPushButton::clicked, this, &Window::resetLibraryFilter);
    layout->addLayout(actions);
    layout->addStretch(1);
    return panel;
}

void Window::updateLibraryEmptyState() {
    // A list that shows no title gets an explanation and the actions that fill it.
    // The category decides both: the PC's music wants a music folder, its podcasts a
    // feed or a subscription file, its playlists a new playlist. A filter that hides
    // the titles of a filled category only offers to reset the filter.
    if (!library_empty_ || !library_empty_title_ || !library_empty_hint_ || !library_list_)
        return;
    const bool host = snapshot_ && snapshot_->host_index;
    const int visible = library_proxy_ ? library_proxy_->rowCount() : 0;
    const bool playlist_pick =
        library_playlists_ != nullptr && library_playlists_->currentItem() != nullptr;
    const bool playlists_known = library_playlists_ && library_playlists_->count() > 0;
    const int category = std::clamp(library_category_, 0, kMediaCategoryCount - 1);
    // The playlists category has no media scan behind it: without a stored playlist and
    // with an open PC index it explains itself even while an older list is still loaded
    // in the model.
    // Keep the playlist navigator accessible even when the selected playlist has
    // no matching local files. Hiding the entire split made other lists and the
    // New command disappear together with the empty track table.
    const bool search_missed = host && tracks_->rowCount() > 0 && visible == 0 &&
        static_cast<LibraryProxy*>(library_proxy_)->hasSearch() &&
        (category != kPlaylistCategoryRow || playlists_known);
    if (search_missed) {
        auto* all_music = library_search_empty_->findChild<QPushButton*>(QStringLiteral("librarySearchAllMusic"));
        all_music->setVisible(category == kMusicCategoryRow && library_groups_->currentIndex().isValid());
    }
    library_search_empty_->setVisible(search_missed);
    const bool empty = !host || (!search_missed &&
        (category == kPlaylistCategoryRow ? !playlists_known : visible == 0));
    library_list_->setVisible(!empty);
    library_empty_->setVisible(empty);
    if (!empty) return;

    const auto button = [this](const char* name) {
        return findChild<QPushButton*>(QString::fromLatin1(name));
    };
    for (const char* name : {"libraryEmptyMusicFolder", "libraryEmptyAddFiles",
                             "libraryEmptyAddFolder", "libraryEmptySubscribe",
                             "libraryEmptyRestore", "libraryEmptyNewPlaylist",
                             "libraryEmptyNewSmart", "libraryEmptyReset"})
        if (auto* value = button(name)) value->hide();
    const auto show = [&button](const char* name) {
        if (auto* value = button(name)) value->show();
    };

    QString title, hint;
    if (playlist_pick) {
        title = text("Diese Playlist ist leer", "This playlist is empty");
        hint = text("Kein Titel der Mediathek gehört zu ihr. Wähle Titel aus und nutze "
                    "„Zu Playlist hinzufügen…“; „Alle Titel anzeigen“ führt die vollständige "
                    "Liste vor.",
                    "No title of the library belongs to it. Select titles and use "
                    "\"Add to playlist…\"; \"Show all titles\" shows the full list.");
        show("libraryEmptyReset");
    } else if (category == kPlaylistCategoryRow) {
        title = text("Noch keine Playlists", "No playlists yet");
        hint = text("Erstelle eine Playlist und fülle sie aus der Mediathek, oder lege eine "
                    "intelligente Playlist mit Regeln an.",
                    "Create a playlist and fill it from the library, or author a smart "
                    "playlist with rules.");
        show("libraryEmptyNewPlaylist");
        show("libraryEmptyNewSmart");
    } else if (category == kPodcastCategoryRow) {
        title = text("Noch keine Podcast-Abos", "No podcast subscriptions yet");
        hint = text("Abonniere einen Feed oder stelle Abos aus einer Datei wieder her – "
                    "OPML oder die XML-Version einer iTunes-Mediathek.",
                    "Subscribe to a feed or restore subscriptions from a file - OPML or the "
                    "XML export of an iTunes library.");
        show("libraryEmptySubscribe");
        show("libraryEmptyRestore");
    } else if (host && tracks_ && tracks_->rowCount() > 0) {
        // The category has titles, the filter hides them: adding files is the wrong
        // advice, resetting the filter is the right one.
        title = text("Keine Treffer", "No matches");
        hint = text("Der Filter blendet alle Titel dieser Liste aus. Setze ihn zurück, um "
                    "die vollständige Liste zu sehen.",
                    "The filter hides every title of this list. Reset it to see the full list.");
        show("libraryEmptyReset");
    } else if (category == kMusicCategoryRow) {
        title = text("Keine Musik auf diesem PC", "No music on this PC");
        hint = text("Lege einen Musikordner fest oder füge einzelne Dateien hinzu; danach "
                    "wird der PC-Index neu eingelesen.",
                    "Choose a music folder or add single files; the PC index is rebuilt "
                    "afterwards.");
        show("libraryEmptyMusicFolder");
        show("libraryEmptyAddFiles");
        show("libraryEmptyAddFolder");
    } else if (category == kAudiobookCategoryRow) {
        title = text("Keine Hörbücher auf diesem PC", "No audiobooks on this PC");
        hint = text("Füge Hörbuchdateien (etwa .m4b) oder einen Ordner hinzu; der PC-Index "
                    "ordnet sie den Hörbüchern zu.",
                    "Add audiobook files (for example .m4b) or a folder; the PC index files "
                    "them under Audiobooks.");
        show("libraryEmptyAddFiles");
        show("libraryEmptyAddFolder");
    } else {
        const QString name = text(categories_de[category], categories_en[category]);
        title = text("Keine ", "No ") + name + text(" auf diesem PC", " on this PC");
        hint = text("Füge Video-Dateien oder einen Ordner hinzu; der PC-Index ordnet sie "
                    "dieser Kategorie zu.",
                    "Add video files or a folder; the PC index files them under this "
                    "category.");
        show("libraryEmptyAddFiles");
        show("libraryEmptyAddFolder");
    }
    // Without an index the actions are the only way to create one; say so, so the
    // empty list does not read as a broken library.
    if (!host && category != kPodcastCategoryRow && category != kPlaylistCategoryRow)
        hint = text("Es ist noch kein PC-Index geöffnet. ", "No PC index is open yet. ") + hint;
    library_empty_title_->setText(title);
    library_empty_hint_->setText(hint);
}

void Window::resetLibraryFilter() {
    // "Alle Titel anzeigen" drops every filter the page can hold: the playlist pick
    // (its path filter), the album/artist pick and the search text.
    if (library_playlists_) library_playlists_->setCurrentRow(-1);
    if (library_groups_) library_groups_->setCurrentIndex({});
    if (auto* search = findChild<QLineEdit*>(QStringLiteral("libraryFilter"))) search->clear();
    tracks_->clearLocalPlaylist();
    updateLibraryStatus();
}

void Window::updateLibraryStatus() {
    // The status line under the library list. Reference: localMusicBrowser.py:164
    // (empty state), :341 ("{count} Titel") and :361 ("{album} · {count} Titel",
    // tooltip "Dateien auf den iPod rechts ziehen"). The count is the visible list,
    // so a selected album or artist shows how many titles it leaves.
    auto* label = findChild<QLabel*>(QStringLiteral("libraryStatus"));
    if (!label) return;
    updateLibraryNavigation();
    if (auto* title = findChild<QLabel*>(QStringLiteral("libraryPageTitle"))) {
        const auto name = library_category_ == kPlaylistCategoryRow
            ? (library_playlists_ && library_playlists_->currentItem() ? library_playlists_->currentItem()->text() : text("Playlists", "Playlists"))
            : text(categories_de[std::clamp(library_category_, 0, kMediaCategoryCount - 1)], categories_en[std::clamp(library_category_, 0, kMediaCategoryCount - 1)]);
        title->setText(name); title->setToolTip(name);
    }
    if (library_group_) library_group_->setVisible(library_category_ == 0);
    label->setVisible(library_list_->currentWidget() != album_gallery_ &&
                      (album_header_->isHidden() || static_cast<LibraryProxy*>(library_proxy_)->hasSearch()));
    if (!snapshot_ || !snapshot_->host_index) {
        label->setText(text("Keine PC-Mediathek geöffnet.", "No PC library is open."));
        label->setToolTip(QString{});
        updateLibraryEmptyState();
        return;
    }
    QString prefix;
    // A picked playlist names the list the same way an album does (localPlaylists.py
    // shows the playlist's title above its preview).
    if (library_category_ == 0 && library_group_ && library_groups_ && library_group_->currentIndex() > 0)
        if (const auto item = library_groups_->currentIndex(); item.isValid())
            prefix = item.data().toString() + QStringLiteral(" · ");
    const auto count = library_proxy_ ? library_proxy_->rowCount() : 0;
    label->setText(prefix + QString::number(count) + text(" Titel", " tracks"));
    label->setToolTip(snapshot_->host_index ? text("Dateien auf den iPod rechts ziehen",
                                                   "Drag files onto the iPod on the right")
                                            : QString{});
    updateLibraryEmptyState();
}


TrackModel::Content Window::trackContent(const LibraryFilter& filter) const {
    // MBListView.py:563-587: the column set follows the content on screen. A playlist
    // starts with its play position; the media categories map onto the template's sets.
    if (filter.playlist_id) return TrackModel::Content::playlist;
    if (!filter.category) return TrackModel::Content::music;
    switch (*filter.category) {
    case MediaCategory::podcasts: return TrackModel::Content::podcast;
    case MediaCategory::audiobooks: return TrackModel::Content::audiobook;
    case MediaCategory::tv_shows:
    case MediaCategory::movies:
    case MediaCategory::videos: return TrackModel::Content::video;
    default: return TrackModel::Content::music;
    }
}

void Window::applyColumnLayout() {
    // MBListView.py:663-676: the widths come from settings.json per content type; a
    // column without a stored width keeps its default.
    static const char* const keys[]{"music", "podcast", "audiobook", "video", "playlist"};
    const auto stored = settings_store_.columnWidths(
        QString::fromLatin1(keys[static_cast<int>(tracks_->content())]));
    const auto& columns = tracks_->columns();
    for (auto* table : {table_, findChild<QTableView*>(QStringLiteral("libraryTable"))}) {
        if (table == nullptr || table->model() == nullptr) continue;
        const bool album_detail = table != table_ && library_group_model_ &&
            library_group_model_->mode() == LibraryGroupModel::albums && library_groups_->currentIndex().isValid();
        std::vector<int> widths, floors;
        widths.reserve(columns.size()); floors.reserve(columns.size());
        for (int index = 0; index < static_cast<int>(columns.size()) &&
                            index < table->model()->columnCount(); ++index) {
            const auto& column = columns[static_cast<std::size_t>(index)];
            if (table->isColumnHidden(index)) {
                widths.push_back(0);
                floors.push_back(0);
                continue;
            }
            // The thumbnail column has a fixed width (MBListView.py:647-649); a stored
            // layout never stretches it.
            const bool playlist = tracks_->content() == TrackModel::Content::playlist ||
                                  (table != table_ && library_category_ == kPlaylistCategoryRow);
            const int floor = column.column == TrackModel::Column::artwork ? 44
                : std::max(playlist ? 44 : 56, table->horizontalHeader()->fontMetrics().horizontalAdvance(
                    table->model()->headerData(index, Qt::Horizontal).toString()) + 24);
            int readable = floor;
            if (column.column == TrackModel::Column::title) readable = std::max(playlist || album_detail ? 130 : 180, readable);
            else if (column.column == TrackModel::Column::artist || column.column == TrackModel::Column::album)
                readable = std::max(playlist ? 76 : 100, readable);
            else if (column.column == TrackModel::Column::date_added || column.column == TrackModel::Column::date_released)
                readable = std::max(100, readable);
            else if (column.column == TrackModel::Column::length) readable = std::max(playlist ? 64 : 72, readable);
            else if (column.column == TrackModel::Column::year)
                readable = std::max(64, table->fontMetrics().horizontalAdvance(QStringLiteral("8888")) + 28);
            floors.push_back(readable);
            widths.push_back(std::max(floors.back(), column.column == TrackModel::Column::artwork
                                 ? default_column_width(column.column)
                                 : stored.value(QString::fromLatin1(column.key), default_column_width(column.column))));
        }
        // The stored layout was measured in the reference's wider window. The port scales
        // it down so the columns fill the visible list instead of ending under a
        // horizontal scrollbar.
        int total = 0;
        for (const auto width : widths) total += width;
        const auto available = table->viewport()->width();
        if (available > 0 && total > available && !widths.empty()) {
            const auto factor = static_cast<double>(available) / static_cast<double>(total);
            for (std::size_t index = 0; index < widths.size(); ++index)
                widths[index] = std::max(floors[index], static_cast<int>(widths[index] * factor));
        }
        if (available > 0 && !widths.empty()) {
            // Give spare width to track names. Numeric fields and dates stay compact.
            int sum = 0;
            for (const auto width : widths) sum += width;
            while (sum > available) {
                auto widest = widths.end();
                for (auto it = widths.begin(); it != widths.end(); ++it) {
                    if (*it <= floors[static_cast<std::size_t>(it - widths.begin())]) continue;
                    if (widest == widths.end() || *it > *widest) widest = it;
                }
                if (widest == widths.end()) break; // every column sits on the floor
                --*widest;
                --sum;
            }
            const int title = tracks_->columnOf(TrackModel::Column::title);
            if (sum < available && title >= 0 && title < static_cast<int>(widths.size()))
                widths[title] += available - sum;
        }
        for (int index = 0; index < static_cast<int>(widths.size()) &&
                            index < table->model()->columnCount(); ++index)
            if (!table->isColumnHidden(index))
                table->setColumnWidth(index, widths[static_cast<std::size_t>(index)]);
        // The widths already end at the visible edge; Qt's stretch would add the scrollbar
        // width on top and clip the last column again.
        table->horizontalHeader()->setStretchLastSection(false);
    }
}

void Window::refreshLibraryGroups(bool tracks_changed) {
    if (!library_groups_) return;
    const int view = library_group_->currentIndex();
    const auto mode = snapshot_ && snapshot_->host_index && library_category_ == kMusicCategoryRow &&
                      view >= LibraryGroupModel::albums && view <= LibraryGroupModel::genres
        ? static_cast<LibraryGroupModel::Mode>(view) : LibraryGroupModel::titles;
    const auto previous = library_group_model_->mode() == mode ? library_groups_->currentIndex().data() : QVariant{};
    QSignalBlocker block(library_groups_->selectionModel());
    library_group_model_->setView(*tracks_, mode, tracks_changed);
    if (mode == LibraryGroupModel::artists || mode == LibraryGroupModel::genres)
        library_groups_->setMaximumHeight(std::min(5, library_group_model_->rowCount()) *
                                          std::max(32, library_groups_->sizeHintForRow(0)));
    if (previous.isValid() && library_group_model_->rowCount()) {
        const auto found = library_group_model_->match(library_group_model_->index(0), Qt::DisplayRole,
                                                       previous, 1, Qt::MatchExactly);
        if (!found.empty()) library_groups_->setCurrentIndex(found.front());
    }
    updateLibraryNavigation();
}

void Window::applyLibraryGroup() {
    if (!library_proxy_ || !library_group_ || !library_groups_) return;
    auto* filter = static_cast<LibraryProxy*>(library_proxy_);
    const int group = library_group_model_->groupId(library_groups_->currentIndex());
    if (group >= 0) tracks_->clearLocalPlaylist();
    filter->setGroup(group);
    // The selected group already supplies this information beside the songs.
    // Leave the device table and the source model's column indices intact.
    const auto mode = group >= 0 ? library_group_model_->mode() : LibraryGroupModel::titles;
    const auto selected = library_groups_->currentIndex();
    const bool album = mode == LibraryGroupModel::albums;
    const bool shared_artist = album && selected.data(LibraryGroupModel::CommonArtistRole).toBool();
    const bool shared_genre = album && !selected.data(LibraryGroupModel::AlbumGenreRole).toString().isEmpty();
    const bool shared_year = album && selected.data(LibraryGroupModel::AlbumYearRole).isValid();
    auto* table = findChild<QTableView*>(QStringLiteral("libraryTable"));
    if (!table) return;
    bool layout_changed = false;
    for (int i = 0; i < table->model()->columnCount(); ++i) {
        const auto column = tracks_->columns()[static_cast<std::size_t>(i)].column;
        const bool hide = (album && (column == TrackModel::Column::album || column == TrackModel::Column::artwork)) ||
                          ((shared_artist || mode == LibraryGroupModel::artists) && column == TrackModel::Column::artist) ||
                          ((shared_genre || mode == LibraryGroupModel::genres) && column == TrackModel::Column::genre) ||
                          (shared_year && column == TrackModel::Column::year);
        if (table->isColumnHidden(i) != hide) {
            table->setColumnHidden(i, hide);
            layout_changed = true;
        }
    }
    if (layout_changed) applyColumnLayout();
    refreshAlbumHeader();
    updateLibraryStatus();
}

void Window::refreshAlbumHeader() {
    if (!album_header_) return;
    const bool albums = library_group_model_->mode() == LibraryGroupModel::albums &&
                        library_category_ == kMusicCategoryRow && snapshot_ && snapshot_->host_index;
    album_header_->setAlbum(albums ? library_groups_->currentIndex() : QModelIndex{}, english_);
}

void Window::updateLibraryNavigation() {
    if (!library_list_) return;
    const bool groups = library_category_ == 0 && library_groups_ && library_group_ && library_group_->currentIndex() > 0 &&
                        library_group_model_->rowCount() > 0;
    const bool albums = groups && library_group_model_->mode() == LibraryGroupModel::albums;
    const bool detail = albums && library_groups_->currentIndex().isValid();
    const bool gallery = albums && !detail;
    const bool playlists = library_category_ == kPlaylistCategoryRow &&
                           library_playlists_ && library_playlists_->count() > 0;
    if (library_playlists_new_) library_playlists_new_->setVisible(playlists);
    const bool library_page = currentPage() == kPageLibrary;
    library_playlists_->setVisible(library_page && playlists);
    library_groups_->setVisible(library_page && groups && !albums);
    library_list_->setCurrentIndex(gallery ? 1 : 0);
    album_back_->setVisible(detail);
    findChild<QLabel*>(QStringLiteral("libraryPageTitle"))->setVisible(!detail);
    findChild<QLineEdit*>(QStringLiteral("libraryFilter"))->setVisible(!gallery);
    album_filter_->setVisible(gallery);
    album_no_matches_->setVisible(gallery && album_gallery_->model()->rowCount() == 0);
    if (!groups && album_header_) album_header_->hide();
}

void Window::refreshLocalPlaylists(std::int64_t select_id) {
    if (!library_playlists_) return;
    const auto previous = select_id ? select_id : library_playlists_->currentItem()
                              ? library_playlists_->currentItem()->data(Qt::UserRole).toLongLong() : 0;
    {
        QSignalBlocker block(library_playlists_);
        library_playlists_->clear();
        PlaylistStore store;
        std::string error;
        if (store.open(error)) {
            auto playlists = store.all();
            // localPlaylists.py:300-303 sorts by title, case-insensitive.
            std::sort(playlists.begin(), playlists.end(),
                      [](const LocalPlaylist& left, const LocalPlaylist& right) {
                          return QString::fromStdString(left.title)
                                     .compare(QString::fromStdString(right.title),
                                              Qt::CaseInsensitive) < 0;
                      });
            for (const auto& playlist : playlists) {
                const auto document =
                    QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload));
                if (!document.isObject()) continue;
                const auto object = document.object();
                const auto title = playlist.title.empty() ? QString::number(playlist.id)
                                                          : QString::fromStdString(playlist.title);
                // :311-314 names the kind in the tooltip.
                const bool smart = object.contains(QStringLiteral("smart_playlist_rules"));
                auto* item = new QListWidgetItem(title);
                item->setToolTip((smart ? text("Intelligente Playlist", "Smart playlist")
                                        : text("Playlist", "Playlist")) +
                                 QStringLiteral(" · ") + title);
                item->setData(Qt::UserRole, static_cast<qlonglong>(playlist.id));
                item->setData(Qt::UserRole + 2, smart);
                item->setData(Qt::UserRole + 3, object);
                item->setIcon(style::category_icon(6));
                library_playlists_->addItem(item);
                if (playlist.id == previous) library_playlists_->setCurrentItem(item);
            }
        }
    }
    if (library_playlists_new_) library_playlists_new_->setText(text("Neue Playlist…", "New Playlist…"));
    library_playlists_->setMaximumHeight(std::min(6, library_playlists_->count()) *
                                         std::max(28, library_playlists_->sizeHintForRow(0)));
    applyLocalPlaylist();
    updateLibraryNavigation();
    // A rebuilt list changes the empty state of the playlists category ("Noch keine
    // Playlists" vs. the stored ones).
    updateLibraryStatus();
}

void Window::renameLocalPlaylist() {
    const auto* item = library_playlists_ ? library_playlists_->currentItem() : nullptr;
    if (!item) return;
    const auto id = item->data(Qt::UserRole).toLongLong();
    PlaylistStore store; std::string error;
    if (!store.open(error)) { QMessageBox::warning(this, text("Playlist", "Playlist"), QString::fromStdString(error)); return; }
    for (const auto& playlist : store.all()) if (playlist.id == id) {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, text("Umbenennen", "Rename"), text("Name:", "Name:"),
            QLineEdit::Normal, QString::fromStdString(playlist.title), &accepted).trimmed();
        if (!accepted || name.isEmpty()) return;
        auto document = QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload)).object();
        document.insert(QStringLiteral("Title"), name);
        document.insert(QStringLiteral("playlist_id"), static_cast<qint64>(id));
        if (!store.save(QJsonDocument(document).toJson(QJsonDocument::Compact).toStdString(), error))
            QMessageBox::warning(this, text("Playlist", "Playlist"), QString::fromStdString(error));
        refreshLocalPlaylists(); return;
    }
}

void Window::addFilesToLocalPlaylist() {
    const auto* item = library_playlists_ ? library_playlists_->currentItem() : nullptr;
    if (!item || item->data(Qt::UserRole + 2).toBool()) return;
    const auto id = item->data(Qt::UserRole).toLongLong();
    const auto files = QFileDialog::getOpenFileNames(this, text("Dateien hinzufügen…", "Add Files…"), {},
        text("Audiodateien (*.mp3 *.m4a *.m4b *.aac *.wav *.aiff *.flac *.ogg *.opus)", "Audio files (*.mp3 *.m4a *.m4b *.aac *.wav *.aiff *.flac *.ogg *.opus)"));
    if (files.isEmpty()) return;
    std::set<std::string> known;
    const auto source = host_snapshot_ ? host_snapshot_ : snapshot_;
    if (source && source->host_index) for (const auto& track : source->tracks)
        if (track.local_path) known.insert(PlaybackStore::key(*track.local_path));
    for (const auto& file : files) if (!known.contains(PlaybackStore::key(fs_path(file)))) {
        QMessageBox::information(this, text("Playlist", "Playlist"),
            text("Füge diese Dateien zuerst zur Mediathek hinzu.", "Add these files to the library first."));
        return;
    }
    PlaylistStore store; std::string error;
    if (!store.open(error)) { QMessageBox::warning(this, text("Playlist", "Playlist"), QString::fromStdString(error)); return; }
    for (const auto& playlist : store.all()) if (playlist.id == id) {
        auto document = QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload)).object();
        auto paths = document.value(QStringLiteral("local_paths")).toArray();
        for (const auto& file : files) if (!paths.contains(file)) paths.append(file);
        document.insert(QStringLiteral("local_paths"), paths);
        document.insert(QStringLiteral("playlist_id"), static_cast<qint64>(id));
        if (!store.save(QJsonDocument(document).toJson(QJsonDocument::Compact).toStdString(), error))
            QMessageBox::warning(this, text("Playlist", "Playlist"), QString::fromStdString(error));
        refreshLocalPlaylists(); return;
    }
}

std::shared_ptr<const LibrarySnapshot> Window::localPlaylistSource(bool include_archived) {
    std::vector<PodcastFeed> feeds;
    if (podcast_local_ && podcasts_ && podcasts_->opened()) feeds = podcasts_->feeds();
    else feeds = load_local_subscriptions(localLibraryDirectory());
    if (!playback_store_) playback_store_ = std::make_unique<PlaybackStore>();
    return playlist_library_snapshot(host_snapshot_.get(), feeds, localLibraryDirectory(), include_archived);
}

void Window::applyLocalPlaylist() {
    auto* filter = static_cast<LibraryProxy*>(library_proxy_);
    if (!filter) return;
    auto* item = library_playlists_ ? library_playlists_->currentItem() : nullptr;
    if (!item) {
        tracks_->clearLocalPlaylist();
        updateLibraryStatus();
        return;
    }
    if (currentPage() != kPageLibrary || library_category_ != kPlaylistCategoryRow) return;
    auto payload = item->data(Qt::UserRole + 3).toJsonObject();
    if (item->data(Qt::UserRole + 2).toBool() &&
        parse_smart_preferences(payload.value("smart_playlist_data").toObject()).live_update &&
        snapshot_ && snapshot_->host_playlist_projection) {
        try {
            PlaylistStore store; std::string error;
            if (!store.open(error)) throw std::runtime_error(error);
            QJsonObject lookup;
            for (const auto& saved : store.all()) lookup.insert(QString::number(saved.id),
                QJsonDocument::fromJson(QByteArray::fromStdString(saved.payload)).object());
            const auto selected = evaluate_smart_library(payload, snapshot_->tracks, lookup, std::time(nullptr), playback_store_->facts());
            if (!selected.error.isEmpty()) throw std::runtime_error(selected.error.toUtf8().toStdString());
            QJsonArray encoded;
            for (const auto& path : selected.paths) encoded.append(QString::fromStdString(path));
            if (payload.value("local_paths").toArray() != encoded) {
                payload.insert("local_paths", encoded);
                payload.insert("playlist_id", item->data(Qt::UserRole).toLongLong());
                if (!store.save(QJsonDocument(payload).toJson(QJsonDocument::Compact).toStdString(), error)) throw std::runtime_error(error);
                item->setData(Qt::UserRole + 3, payload);
            }
        } catch (const std::exception& failure) {
            tracks_->setLocalPlaylist({});
            updateLibraryStatus();
            statusBar()->showMessage(text("Playlist konnte nicht ausgewertet werden: ", "Cannot evaluate playlist: ") + QString::fromUtf8(failure.what()));
            return;
        }
    }
    // A playlist pick is the navigation of the page, so an album or artist choice is
    // dropped (the reference shows one preview at a time).
    if (library_groups_) {
        QSignalBlocker block(library_groups_->selectionModel());
        library_groups_->clearSelection();
        library_groups_->setCurrentIndex({});
    }
    filter->setGroup(-1);
    tracks_->setLocalPlaylist(payload);
    updateLibraryStatus();
}


void Window::updateHeading() {
    syncPodcasts();
    if (reconcilePodcasts()) refreshPodcastViews();
    // Opening the subscriptions changes which device actions are available (the
    // sync preview needs them), so the actions follow the loaded state.
    updateDeviceActions();
    updateHeadingText();
}

void Window::updateHeadingText() {
    // The heading names the shown category (or playlist); it follows the filter, while
    // the catalogue and the photo page belong to the source.
    if (!snapshot_) { heading_->clear(); return; }
    if (committed_.category && *committed_.category < MediaCategory::unknown) {
        const auto category = static_cast<std::size_t>(*committed_.category);
        heading_->setText(QString::fromUtf8(english_ ? categories_en[category] : categories_de[category]));
    } else if (committed_.playlist_id) {
        const auto item = std::find_if(snapshot_->playlists.begin(), snapshot_->playlists.end(), [&](const auto& value) { return value.id == *committed_.playlist_id; });
        heading_->setText(item == snapshot_->playlists.end() ? QString{} : optional(item->title));
    } else heading_->setText(text("Alle Titel", "All Tracks"));
}
void Window::chooseFile() {
    const auto directory = snapshot_ ? QFileInfo(path(snapshot_->source_path)).absolutePath() : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const auto selected = QFileDialog::getOpenFileName(this, text("iPod-Datenbank öffnen", "Open iPod Database"), directory, text("iPod-Datenbanken (iTunesDB iTunesCDB *.db);;Alle Dateien (*)", "iPod databases (iTunesDB iTunesCDB *.db);;All files (*)"));
    if (!selected.isEmpty()) openDatabase(selected);
}
void Window::closeEvent(QCloseEvent* event) {
    if (transfer_ && transfer_->progress().active()) {
        statusBar()->showMessage(text("Die iPod-Übertragung läuft noch.", "The iPod transfer is still running."), 5000);
        event->ignore();
        return;
    }
    // settings_schema.py:271-272: the next start opens the window like this one. A
    // maximised or minimised window stores its normal size instead of the screen's.
    const auto normal = isMaximized() || isMinimized() ? normalGeometry() : geometry();
    if (normal.width() > 0 && normal.height() > 0)
        settings_store_.setWindowSize(normal.width(), normal.height());
    commitSettings();
    closePlaybackTrack(false);
    try {
        saveQueue();
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Warteschlange", "Play queue"), user_error_text(error, english_));
    }
    QMainWindow::closeEvent(event);
}

Window::~Window() {
    // The worker only references members of this window, so it must finish
    // before the window goes away.
    if (import_thread_.joinable()) {
        if (import_stop_) import_stop_->request_stop();
        import_thread_.join();
    }
    if (integrity_thread_.joinable()) {
        if (integrity_stop_) integrity_stop_->request_stop();
        integrity_thread_.join();
    }
    // The artwork worker only reads files, but it still has to be gone before the
    // window (and its mutex) go away.
    if (artwork_thread_.joinable()) artwork_thread_.join();
    local_artwork_pool_.waitForDone();
}

void Window::importFolder(const QString& folder) { importSources({}, folder); }
void Window::importFiles(const QStringList& files) {
    if (files.size() == 1 && files.first().endsWith(".itl", Qt::CaseInsensitive)) importItunesLibrary(files.first());
    else importSources(files, QString{});
}

void Window::importItunesLibrary(const QString& file, bool podcasts_only) {
    // A read-only library load can still be running when the starter supplies an ITL.
    if (import_running_ || podcast_import_running_ || (transfer_ && transfer_->progress().active()) ||
        (podcasts_ && podcasts_->progress().active())) {
        statusBar()->showMessage(text("Ein Vorgang läuft noch. Bitte danach erneut importieren.",
                                      "Another operation is running. Please retry when it finishes."), 8000);
        return;
    }
    const auto source = fs_path(file), directory = localLibraryDirectory();
    const auto title = podcasts_only
        ? text("iTunes-Podcasts werden importiert…", "Importing iTunes podcasts…")
        : text("iTunes-Mediathek wird importiert…", "Importing iTunes library…");
    last_error_.clear();
    try {
        const auto result = run_background_operation(this, title, [source, directory, podcasts_only] {
            return import_itunes_library(source, directory, podcasts_only);
        });
        if (result.feeds && podcast_local_) {
            std::string error;
            if (!podcasts_->open_local(directory,error)) throw std::runtime_error(error);
            refreshPodcastViews();
        }
        if (podcasts_only) {
            openLibraryCategory(kPodcastCategoryRow);
            QMessageBox::information(this,text("Podcast-Import", "Podcast import"),
                text("Podcast-Abos: %1\nPodcast-Folgen: %2", "Podcast subscriptions: %1\nPodcast episodes: %2")
                    .arg(result.feeds).arg(result.episodes));
            return;
        }
        refreshLocalPlaylists();
        openHostIndex(path(directory / "media-index.sqlite3"), result.configuration);
        QMessageBox::information(this, text("iTunes-Mediathek importiert", "iTunes library imported"),
            text("Titel mit Dateipfad: %1\nPlaylists: %2\nPodcast-Abos: %3\nPodcast-Folgen: %4",
                 "Tracks with a file location: %1\nPlaylists: %2\nPodcast subscriptions: %3\nPodcast episodes: %4")
                .arg(result.files).arg(result.playlists).arg(result.feeds).arg(result.episodes));
        if (result.feeds && !result.music) openLibraryCategory(kPodcastCategoryRow);
        else setPage(kPageLibrary);
    } catch (const std::exception& error) {
        last_error_ = user_error_text(error,english_);
        QMessageBox::warning(this, text("iTunes-Import fehlgeschlagen", "iTunes import failed"), last_error_);
    }
}

void Window::locateItunesMusic() {
    if (busy_ || import_running_ || (transfer_ && transfer_->progress().active())) {
        statusBar()->showMessage(text("Bitte warte, bis der laufende Vorgang beendet ist.",
                                      "Please wait for the current operation to finish."), 8000);
        return;
    }
    const auto title = text("Fehlende iTunes-Musikdateien suchen", "Locate missing iTunes music files");
    const auto folder = QFileDialog::getExistingDirectory(this, text("Neuen Musikordner auswählen", "Choose the new music folder"),
                                                         QStandardPaths::writableLocation(QStandardPaths::MusicLocation));
    if (folder.isEmpty()) return;
    const auto directory = localLibraryDirectory();
    try {
        std::stop_source stop;
        auto job = std::async(std::launch::async, [directory, folder, token = stop.get_token()] {
            return find_itunes_files(directory, folder, token);
        });
        QProgressDialog progress(text("Musikdateien werden gesucht…", "Searching for music files…"),
                                 text("Abbrechen", "Cancel"), 0, 0, this);
        progress.setWindowTitle(title);
        QTimer ready;
        connect(&ready, &QTimer::timeout, &progress, [&] {
            if (job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) progress.accept();
        });
        ready.start(40);
        if (progress.exec() != QDialog::Accepted) { stop.request_stop(); return; }
        ready.stop();
        const auto missing = job.get();
        if (missing.empty()) {
            QMessageBox::information(this, title, text("Keine fehlenden iTunes-Musikdateien gefunden.",
                                                       "No missing iTunes music files found."));
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle(title);
        dialog.resize(780, 430);
        auto* layout = new QVBoxLayout(&dialog);
        auto* summary = new QLabel;
        layout->addWidget(summary);
        auto* table = new QTableWidget(static_cast<int>(missing.size()), 2);
        table->setObjectName("itunesLocationPreview");
        table->setHorizontalHeaderLabels({text("Bisherige Datei", "Previous file"), text("Neue Datei", "New file")});
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        layout->addWidget(table);
        QHash<QString,int> references;
        for (const auto& item : missing)
            for (const auto& candidate : item.candidates) ++references[candidate];
        int unique = 0, ambiguous = 0;
        for (int i = 0; i < table->rowCount(); ++i) {
            const auto& item = missing[i];
            auto* old = new QTableWidgetItem(QDir::toNativeSeparators(item.path));
            old->setToolTip(old->text());
            table->setItem(i, 0, old);
            if (item.candidates.size() == 1 && references.value(item.candidates.front()) == 1) {
                ++unique;
                old->setCheckState(Qt::Checked);
                auto* match = new QTableWidgetItem(QDir::toNativeSeparators(item.candidates.front()));
                match->setToolTip(match->text());
                table->setItem(i, 1, match);
            } else if (!item.candidates.isEmpty()) {
                ++ambiguous;
                auto* pick = new QComboBox;
                pick->addItem(text("Nicht zuordnen", "Skip"));
                for (const auto& candidate : item.candidates) pick->addItem(QDir::toNativeSeparators(candidate), candidate);
                table->setCellWidget(i, 1, pick);
            } else table->setItem(i, 1, new QTableWidgetItem(text("Kein Treffer", "No match")));
        }
        summary->setText(text("%1 eindeutig · %2 mehrdeutig · %3 ohne Treffer",
                              "%1 unique · %2 ambiguous · %3 unmatched")
                             .arg(unique).arg(ambiguous).arg(table->rowCount() - unique - ambiguous));
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        auto* apply = buttons->addButton(text("Zuordnung übernehmen", "Apply locations"), QDialogButtonBox::AcceptRole);
        apply->setEnabled(unique + ambiguous > 0);
        layout->addWidget(buttons);
        std::vector<std::pair<MissingItunesFile, QString>> choices;
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            choices.clear();
            QSet<QString> selected;
            for (int i = 0; i < table->rowCount(); ++i) {
                QString target;
                if (auto* pick = qobject_cast<QComboBox*>(table->cellWidget(i, 1))) target = pick->currentData().toString();
                else if (table->item(i, 0)->checkState() == Qt::Checked) target = missing[i].candidates.front();
                if (target.isEmpty()) continue;
                if (selected.contains(target)) {
                    QMessageBox::information(&dialog, title, text("Die gleiche Datei wurde für zwei Titel gewählt.",
                                                                  "The same file was selected for two tracks."));
                    return;
                }
                choices.emplace_back(missing[i], target);
                selected.insert(target);
            }
            dialog.accept();
        });
        if (dialog.exec() != QDialog::Accepted || choices.empty()) return;
        run_background_operation(this, title, [&] { relink_itunes_files(directory, choices); });
        refreshLocalPlaylists();
        const auto index = directory / "media-index.sqlite3";
        if (host_snapshot_ && host_snapshot_->source_path == index)
            openHostIndex(path(index), host_snapshot_->configuration);
        statusBar()->showMessage(text("%1 Musikdateien zugeordnet.", "Updated %1 file locations.").arg(choices.size()), 8000);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, title, user_error_text(error, english_));
    }
}

void Window::importSources(const QStringList& files, const QString& folder) {
    if (import_running_) return;
    QString directory;
    if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty())
        directory = portable + "/data/library";
    else
        directory = QDir::homePath() + "/iOpenPod/library";
    const auto index = directory + "/media-index.sqlite3";
    std::error_code error;
    std::filesystem::create_directories(path(directory), error);
    if (error) {
        last_error_ = text("Der Importordner konnte nicht angelegt werden.",
                           "The import folder could not be created.");
        statusBar()->showMessage(last_error_);
        return;
    }
    import_running_ = true;
    import_->setEnabled(false);
    add_files_->setEnabled(false);
    import_done_ = std::make_shared<std::atomic<bool>>(false);
    import_outcome_ = std::make_shared<ImportOutcome>();
    import_stop_ = std::make_shared<std::stop_source>();
    last_error_.clear();
    statusBar()->showMessage(files.isEmpty()
                                 ? text("Ordner wird eingelesen…", "Reading folder…")
                                 : text("Dateien werden eingelesen…", "Reading files…"));
    const auto index_path = path(index), folder_path = path(folder);
    std::vector<std::filesystem::path> picked;
    picked.reserve(static_cast<std::size_t>(files.size()));
    for (const auto& file : files) picked.push_back(path(file));
    auto done = import_done_;
    auto outcome = import_outcome_;
    auto stop = import_stop_;
    import_thread_ = std::thread(
        [this, done, outcome, stop, index_path, folder_path, picked = std::move(picked), index] {
            ImportOutcome result;
            result.index = index;
            try {
                // Files join the collection of their own folder; a folder import
                // scans and replaces one.
                const auto imported = picked.empty()
                                          ? import_media_folder(index_path, folder_path, true,
                                                                stop->get_token(), {"music", "video"})
                                          : import_media_files(index_path, picked,
                                                               stop->get_token(), {"music", "video"});
                result.ok = true;
                result.configuration = imported.configuration;
                result.message =
                    QStringLiteral("%1 / %2").arg(imported.tracks_written).arg(imported.candidates);
            } catch (const std::exception& error) {
                result.ok = false;
                result.message = user_error_text(error, english_);
            }
            {
                std::lock_guard lock(import_mutex_);
                *outcome = std::move(result);
            }
            *done = true;
        });
    import_poll_.start();
}

void Window::pollImport() {
    if (!import_running_ || !import_done_ || !import_done_->load()) return;
    import_poll_.stop();
    if (import_thread_.joinable()) import_thread_.join();
    ImportOutcome outcome;
    {
        std::lock_guard lock(import_mutex_);
        outcome = *import_outcome_;
    }
    const bool cancelled = import_stop_ && import_stop_->stop_requested();
    import_running_ = false;
    import_->setEnabled(true);
    add_files_->setEnabled(true);
    import_done_.reset();
    import_outcome_.reset();
    import_stop_.reset();
    if (cancelled) {
        statusBar()->showMessage(text("Import abgebrochen.", "Import cancelled."));
        return;
    }
    if (!outcome.ok) {
        last_error_ = outcome.message;
        statusBar()->showMessage(outcome.message);
        return;
    }
    statusBar()->showMessage(text("Import abgeschlossen: ", "Import finished: ") + outcome.message);
    openHostIndex(outcome.index, outcome.configuration);
}

void Window::openDatabase(const QString& file) {
    if (file.endsWith(".itl", Qt::CaseInsensitive)) { importItunesLibrary(file); return; }
    debounce_.stop(); last_error_.clear(); opening_ = true; candidate_.reset();
    ticket_ = reader_.open(path(file)); setBusy(true); statusBar()->showMessage(text("Datenbank einlesen…", "Reading database…")); poll_.start();
}
void Window::selectDeviceDatabase(const QString& file) {
    if (file.isEmpty() || file.endsWith(".itl", Qt::CaseInsensitive)) return;
    openDatabase(file);
    // A later explicit navigation supersedes this request on the same reader.
    device_selection_ticket_ = ticket_;
}

void Window::publishBackgroundDevice(std::shared_ptr<const LibrarySnapshot> device) {
    // The PC view owns tracks_, its proxy filters, selection and scroll position.
    // Only publish the device tree, so a later sidebar click can activate it.
    device_snapshot_ = std::move(device);
    podcast_device_seen_ = deviceRootOf(device_snapshot_);
    artwork_catalog_.reset();
    artwork_catalog_key_.clear();
    artwork_cache_.clear();
    device_filter_ = {};
    {
        const QSignalBlocker block(tree_->selectionModel());
        sources_->replace(device_snapshot_);
        tree_->expand(sources_->index(0, 0));
    }
    opening_ = false;
    poll_.stop();
    setBusy(false);
    updateDeviceLabel();
    updateSidebarInfo();
    if (!podcast_local_ && podcasts_ && podcasts_->opened()) {
        openPodcasts(device_snapshot_ != nullptr);
    } else if (device_snapshot_ && podcast_local_ && reconcilePodcasts()) {
        // Reconciliation changes local episode states, never the subscription
        // order. Keep the current row, paging and expansion when updating badges.
        const auto mode = podcast_tree_->presentation();
        if (mode == PodcastPresentation::loaded || mode == PodcastPresentation::unplayed ||
            podcast_tree_->unplayedOnly()) {
            refreshPodcastViews(); // membership of the filtered list may have changed
        } else {
            for (int i = 0; i < podcast_feeds_->rowCount(); ++i) {
                const auto* previous = podcast_feeds_->feed(i);
                const auto current = podcasts_->feed(i);
                if (!current || previous->episodes.size() != current->episodes.size()) {
                    refreshPodcastViews();
                    break;
                }
                for (int j = 0; j < static_cast<int>(current->episodes.size()); ++j) {
                    const auto& episode = current->episodes[j];
                    if (previous->episodes[j] == episode) continue;
                    podcast_feeds_->updateEpisode(i, j, episode);
                    podcast_tree_->setTransferProgress(i, j, -1, &episode);
                }
            }
        }
    }
    updatePodcastActions();
    if (device_snapshot_) {
        statusBar()->showMessage(text("iPod verbunden", "iPod connected"), 4000);
        checkBackupReminder(device_snapshot_);
    }
}

void Window::chooseHostIndex() {
    QString directory;
    if (host_snapshot_) directory = QFileInfo(path(host_snapshot_->source_path)).absolutePath();
    else if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty()) directory = portable + "/data/library";
    else directory = QDir::homePath() + "/iOpenPod/library";
    const auto selected = QFileDialog::getOpenFileName(this, text("PC-Mediathekindex öffnen", "Open PC Library Index"), directory,
        text("DeinTunes-Mediathekindex (media-index.sqlite3);;SQLite-Datenbanken (*.sqlite3);;Alle Dateien (*)", "DeinTunes library index (media-index.sqlite3);;SQLite databases (*.sqlite3);;All files (*)"));
    if (!selected.isEmpty()) openHostIndex(selected);
}
void Window::openHostIndex(const QString& file, std::string configuration) {
    if (file.endsWith(".itl", Qt::CaseInsensitive)) { importItunesLibrary(file); return; }
    invalidateLocalArtwork();
    debounce_.stop(); last_error_.clear(); opening_ = true; candidate_.reset();
    ticket_ = reader_.open_projected(path(file), [configuration = std::move(configuration)](const auto& source, auto limits, auto stop) {
        return read_host_index(source, configuration, limits, stop);
    });
    setBusy(true); statusBar()->showMessage(text("PC-Mediathekindex einlesen…", "Reading PC library index…")); poll_.start();
}
void Window::activateSource(bool host, const QModelIndex& index) {
    const auto source = host ? host_snapshot_ : device_snapshot_; auto model = host ? pc_sources_ : sources_;
    if (!source || !index.isValid() || index.internalId() == 8) return;
    debounce_.stop();
    auto filter = model->filter(index);
    filter.search = snapshot_ == source ? search_->text().toUtf8().toStdString() : (host ? host_filter_.search : device_filter_.search);
    filter.sort = filter.playlist_id ? TrackSort::source_order : TrackSort::title;
    // The empty state of the library page follows the clicked row; a playlist row
    // keeps the category it opened under.
    if (host) {
        if (filter.category && *filter.category < MediaCategory::unknown)
            library_category_ = static_cast<int>(*filter.category);
        else if (filter.playlist_id)
            library_category_ = kPlaylistCategoryRow;
    }
    opening_ = source != snapshot_;
    // A playlist row keeps the device page's playlist pane open, a category row closes it
    // (see updateDevicePlaylists).
    if (!host) device_playlist_mode_ = filter.playlist_id.has_value();
    requested_ = std::move(filter); last_error_.clear(); ticket_ = reader_.select(source, requested_); setBusy(true); poll_.start();
}
void Window::submit(LibraryFilter filter) {
    if (!snapshot_) return;
    requested_ = std::move(filter); last_error_.clear(); ticket_ = reader_.select(snapshot_, requested_); setBusy(true); poll_.start();
}
void Window::setBusy(bool busy) {
    if (auto* brand = findChild<QPushButton*>("headerBrand")) brand->setEnabled(!busy);
    busy_ = busy;
    cancel_->setEnabled(busy_ || podcast_refresh_run_ != PodcastRefresh::none || podcast_download_running_);
    progress_->setVisible(busy); search_->setEnabled(snapshot_ && !opening_); tree_->setEnabled(!opening_); pc_tree_->setEnabled(!opening_);
    updateDeviceActions();
    updatePlaylistActions();
    updatePlaybackActions();
}
void Window::updateNavigationSelection() {
    if (!central_ || !sidebar_) return;
    const int page = currentPage();
    const bool pc_view = page == kPageLibrary || (page == kPagePodcasts && podcast_local_) ||
                         (page == kPageDevice && snapshot_ && snapshot_->host_index);
    const int category = page == kPagePodcasts ? kPodcastCategoryRow : library_category_;
    for (int index = 0; index < kMediaCategoryCount; ++index)
        if (auto* button = findChild<QPushButton*>(QStringLiteral("libraryLocal%1").arg(index)))
            button->setChecked(pc_view && index == category);
    sidebar_->setNavigationActive((page == kPageDevice && !pc_view) ||
                                  (page == kPagePodcasts && !podcast_local_));
}

void Window::updateDeviceActions() {
    if (show_duplicates_) show_duplicates_->setEnabled(!busy_ && snapshot_ && !snapshot_->tracks.empty());
    const bool transferring = transfer_ && transfer_->progress().active();
    const bool device = deviceRoot().has_value() && !busy_ && !transferring;
    // Only a database that sits in an iPod_Control tree can lose a track or be
    // ejected. A PC index or a loose copy stays untouched.
    if (remove_track_ && table_ && table_->selectionModel()) {
        const auto rows = static_cast<int>(table_->selectionModel()->selectedRows(0).size());
        // The label names the size of the batch, like the reference's
        // "Remove N Track(s) from iPod" (trackContextMenu.py:262-265).
        remove_track_->setText(rows > 1
            ? QString(text("%1 Titel vom iPod entfernen…", "Remove %1 tracks from iPod…")).arg(rows)
            : text("Titel vom iPod entfernen…", "Remove track from iPod…"));
        remove_track_->setEnabled(device && rows > 0);
    }
    // The track editor needs a selected device row, like the removal does.
    if (track_edit_ && table_ && table_->selectionModel())
        track_edit_->setEnabled(device && snapshot_ && snapshot_->database &&
                                !snapshot_->host_index && table_->selectionModel()->hasSelection());
    const bool device_present = deviceRootOf(device_snapshot_).has_value() && !busy_;
    if (eject_) eject_->setEnabled(device_present && !transferring);
    if (integrity_) integrity_->setEnabled(device && !integrity_running_);
    if (protect_itunes_) protect_itunes_->setEnabled(device);
    if (device_info_) device_info_->setEnabled(device);
    // The storage report needs the sizes below the device root only.
    if (storage_manage_) storage_manage_->setEnabled(device);
    if (tag_normalize_) tag_normalize_->setEnabled(device);
    if (commit_counts_) commit_counts_->setEnabled(device);
    if (photos_) photos_->setEnabled(device);          // podsyncHeader.py:271 supports_photo
    // The iPod menu follows the open device (podsyncHeader.py:97-104).
    if (rescan_device_) rescan_device_->setEnabled(device_present && !transferring);
    // Device settings refer to the retained iPod, independently of the current
    // PC page. Selection-dependent operations above still use the active source.
    if (backups_) backups_->setEnabled(device_present && !transferring);
    if (sidebar_) {
        sidebar_->setRescanAvailable(device_present && !transferring);
        sidebar_->setSyncSettingsAvailable(device_present);
    }
    if (manual_transfer_) manual_transfer_->setEnabled(device_present && !transferring);
    // "Auswahl löschen…" follows the open view (podsyncHeader.py:296-311).
    // "Kopieren" follows the selection of the view in front, not only the device list.
    if (copy_) copy_->setEnabled(!selectedModelRows().empty());
    if (delete_selection_) {
        // The selection can live in either view (podsyncHeader.py:296-311).
        const bool selection = !selectedModelRows().empty();
        const bool local_index = snapshot_ && snapshot_->host_index && !busy_ && selection;
        delete_selection_->setEnabled(local_index || (device && selection));
    }
    // Editing policy does not require an open podcast catalogue.
    if (sync_plan_)
        sync_plan_->setEnabled(device_present);
    // "Auf diesem iPod" follows the device categories (podsyncHeader.py:270),
    // "Auf diesem PC" needs an open library (podsyncHeader.py:70) - except
    // "Podcasts": the PC's subscriptions are its own file and need no index
    // (localCategoryReady).
    // The "Auf diesem iPod" rows belong to the mounted iPod (library_navigation.py:33-39
    // checks device_path), so they also work while a PC folder is shown - the click then
    // switches to the device library.
    updateNavigationSelection();
    for (QAction* action : view_device_actions_) if (action) action->setEnabled(device_present);
    // The right sidebar's music and video rows belong to the device browser:
    // library_navigation.py:17-20 disables the device shortcuts without a device, so
    // they never fall back to the PC library. They follow a *loaded* iPod, because
    // clicking one switches the view to it.
    if (sidebar_) {
        // The seven rows of sidebar.py:1062 belong to the iPod; without a loaded
        // device they stay visible but unclickable. "Podcasts" is no exception: its
        // subscriptions are a device file, and the PC's own list is the left pane's
        // row (podsyncHeader.py:70). With a device the row works even while the
        // catalogue holds no subscription, because the page offers subscribing.
        const bool device_loaded = device_present;
        // Transfer destinations remain reachable when their device category is empty.
        const int content = sidebarCategoryMask();
        for (int index = 0; index < kSidebarCategoryCount; ++index) {
            const bool has_content = (content & (1 << index)) != 0;
            sidebar_->setCategoryEnabled(index, device_loaded &&
                (has_content || transfer_kind(static_cast<MediaCategory>(index)).has_value()));
        }
        // "Backups" needs a device directory (sidebar.py:1029-1031).
        sidebar_->setBackupsAvailable(device_loaded);
    }
    for (int index = 0; index < kMediaCategoryCount; ++index)
        if (view_local_actions_[index]) view_local_actions_[index]->setEnabled(localCategoryReady(index));
    // The library pane mirrors the two menus (podsyncHeader.py:66-71).
    for (int index = 0; index < kMediaCategoryCount; ++index) {
        if (auto* row = findChild<QPushButton*>(QStringLiteral("libraryLocal%1").arg(index)))
            row->setEnabled(localCategoryReady(index));
    }
    // The library page's toolbar and its context-menu actions are greyed whenever they
    // cannot act: "Neu einlesen" needs the open PC index, "Tags bearbeiten…" and "Vom
    // PC entfernen…" a selected local row, "Auf den iPod übertragen…" also a loaded
    // device.
    const bool pc_library = snapshot_ && snapshot_->host_index && !busy_;
    qsizetype selected_count = 0;
    if (auto* library_table = findChild<QTableView*>(QStringLiteral("libraryTable")))
        if (library_list_->currentWidget() != album_gallery_ && library_table->selectionModel())
            selected_count = library_table->selectionModel()->selectedRows().size();
    if (auto* action = findChild<QAction*>(QStringLiteral("libraryRescanAction")))
        action->setEnabled(pc_library && host_snapshot_ != nullptr);
    if (library_playlists_new_) library_playlists_new_->setEnabled(pc_library);
    if (library_edit_tags_) library_edit_tags_->setEnabled(pc_library && selected_count == 1);
    if (library_remove_) library_remove_->setEnabled(pc_library && selected_count > 0 && !snapshot_->host_playlist_projection);
    if (transfer_to_ipod_) {
        transfer_to_ipod_->setText(selected_count > 1
            ? text("%L1 Titel auf den iPod übertragen…", "Send %L1 tracks to the iPod…").arg(selected_count)
            : text("Auf den iPod übertragen…", "Transfer to the iPod…"));
        transfer_to_ipod_->setEnabled(device_present && pc_library && selected_count > 0 &&
                                     !transfer_->progress().active());
    }
    updateConnectionLabel();
}

int Window::sidebarCategoryMask() const {
    if (!device_snapshot_) return 0;
    if (sidebar_mask_snapshot_.lock() == device_snapshot_) return sidebar_category_mask_;
    // The user asked for rows without content to stay visible but greyed; the template
    // only gates them by an open device (sidebar.py:1165-1174) and by capabilities
    // (:1179-1212). The right sidebar reads the device snapshot.
    int mask = 0;
    const auto scan = [&mask](const std::shared_ptr<const LibrarySnapshot>& snapshot) {
        if (!snapshot) return;
        for (const auto& track : snapshot->tracks) {
            switch (track.category) {
            case MediaCategory::music:
            case MediaCategory::unknown: mask |= 1 << kSidebarMusicCategory; break;
            case MediaCategory::podcasts: mask |= 1 << kSidebarPodcastCategory; break;
            case MediaCategory::audiobooks: mask |= 1 << kSidebarAudiobookCategory; break;
            case MediaCategory::tv_shows: mask |= 1 << kSidebarSeriesCategory; break;
            case MediaCategory::movies: mask |= 1 << kSidebarMovieCategory; break;
            case MediaCategory::videos: mask |= 1 << kSidebarVideoCategory; break;
            }
        }
        // The master playlist is the device's whole library, not a playlist of its own.
        for (const auto& playlist : snapshot->playlists)
            if (!playlist.master) {
                mask |= 1 << kSidebarPlaylistCategory;
                break;
            }
    };
    scan(device_snapshot_);
    sidebar_mask_snapshot_ = device_snapshot_;
    sidebar_category_mask_ = mask;
    // The PC's subscriptions are not a device category: their row is the left pane's
    // "Podcasts" (localCategoryReady) and the right sidebar belongs to the iPod. The
    // mask therefore never lights the iPod's podcast row from the PC file.
    return mask;
}

void Window::updateConnectionLabel() {
    // podsyncHeader.py:313-317 set_connected()
    if (!header_connection_) return;
    const bool connected = deviceRootOf(device_snapshot_).has_value();
    const auto label = connected ? text("● VERBUNDEN", "● CONNECTED") : text("● GETRENNT", "● DISCONNECTED");
    if (header_connection_->text() != label) header_connection_->setText(label);
    const auto sheet = style::connection_style(connected);
    if (header_connection_->styleSheet() != sheet) header_connection_->setStyleSheet(sheet);
}
void Window::refreshMenuActions() {
    // podsyncHeader.py:216-278 refresh_menu_actions: every menu re-derives its
    // enablement when it opens, so a stale state can never be triggered.
    updateDeviceActions();
    updatePlaylistActions();
    updatePlaybackActions();
    // "Playlist löschen…" needs a stored playlist; the rule editor next to it is
    // ported (playlist_rules_dialog.hpp).
    if (playlist_delete_) playlist_delete_->setEnabled(localPlaylistCount() > 0);
}
void Window::openDeviceCategory(int category) {
    // podsyncHeader.py:71 window._open_device_category(value): the device browser
    // shows that category. The right sidebar and the "Auf diesem iPod" rows are about
    // the iPod, so they must never filter the open PC index instead.
    // No iPod library loaded: nothing to show (and never the PC index). The device is
    // the mounted iPod, not the page in front: library_navigation.py:33-39 checks
    // window.device_manager.device_path, so the entry also works while a PC folder is
    // shown and then switches to the device library.
    if (!deviceRootOf(device_snapshot_)) return;
    // library_navigation.py:54-57: "Podcasts" opens the podcast browser, never the
    // device track list. The port fell through to the plain device page here, so the
    // View entry showed nothing.
    if (category == kPodcastCategoryRow) {
        if (sidebar_) sidebar_->markCategory(kSidebarPodcastCategory);
        openPodcasts(true);
        setPage(kPagePodcasts);
        return;
    }
    // library_navigation.py:75-76 marks the matching sidebar row as selected.
    if (sidebar_) sidebar_->markCategory(category);
    // Only the playlists row keeps the page's playlist pane (see below); every other
    // category drops it before its query publishes.
    device_playlist_mode_ = category == kSidebarPlaylistCategory;
    updateDevicePlaylists();
    setPage(kPageDevice);
    const auto root = sources_->index(0, 0);
    if (!root.isValid()) return;
    tree_->expand(root);
    // The "Playlists" row is a node, not a media category: it carries the device's
    // playlists as children (SourceModel ids 8 and 9+). The row now opens the page's
    // playlist list (playlistBrowser.py:1795-1815) with the first playlist displayed -
    // the reference's browser does the same (it restores or picks a playlist, so the
    // track list is never blank). Selecting the node itself filtered nothing.
    if (category == kSidebarPlaylistCategory) {
        const auto node = sources_->index(kSidebarPlaylistCategory, 0, root);
        if (!node.isValid()) return;
        tree_->expand(node);
        const auto first = sources_->index(0, 0, node);
        if (first.isValid()) { tree_->setCurrentIndex(first); return; }
        // A device without playlists still shows its library instead of keeping the
        // list of the previous category on screen.
        submit(LibraryFilter{});
        return;
    }
    // This row switch is the source change: activateSource() reads the device
    // library with the category filter and publishes it.
    tree_->setCurrentIndex(sources_->index(category, 0, root));
}
void Window::updateDevicePlaylists() {
    // playlistBrowser.py:1795-1815: the reference's playlist browser is a list panel of
    // every playlist beside the track list, grouped by kind ("NORMALE PLAYLISTS",
    // "INTELLIGENTE PLAYLISTS", playlistBrowser.py:1458-1471). The port had none, so
    // "Playlists" showed the one playlist its hidden category tree listed first.
    if (!device_playlists_) return;
    const auto* device = device_playlist_mode_ && snapshot_ && !snapshot_->host_index && deviceRootOf(device_snapshot_)
                             ? device_snapshot_.get() : nullptr;
    const auto current = device_playlists_->currentItem();
    const auto previous = current && current->data(Qt::UserRole).isValid()
                              ? current->data(Qt::UserRole).toULongLong() : 0ULL;
    device_playlists_->setUpdatesEnabled(false);
    {
        QSignalBlocker block(device_playlists_);
        device_playlists_->clear();
        if (device) {
            const auto section = [this](const char* de, const char* en) {
                auto* item = new QListWidgetItem(text(de, en));
                item->setFlags(Qt::NoItemFlags);
                auto font = item->font(); font.setBold(true); item->setFont(font);
                device_playlists_->addItem(item);
            };
            const auto row = [this](const LibraryPlaylist& playlist) {
                auto* item = new QListWidgetItem(optional(playlist.title));
                item->setData(Qt::UserRole, static_cast<qulonglong>(playlist.id));
                item->setIcon(style::category_icon(6));
                item->setToolTip(text("%1 Titel", "%1 tracks")
                                     .arg(static_cast<qulonglong>(playlist.track_ids.size())));
                device_playlists_->addItem(item);
            };
            // The library rows carry the smart flag, not the reference's playlist kind, so
            // regular and smart lists are the device's two groups (the master is the
            // library itself and opens through "Musik").
            std::vector<const LibraryPlaylist*> regular, smart;
            for (const auto& playlist : device->playlists) {
                if (playlist.master) continue;
                (playlist.smart ? smart : regular).push_back(&playlist);
            }
            const bool mixed = !regular.empty() && !smart.empty();
            if (mixed) section("Playlists", "Playlists");
            for (const auto* entry : regular) row(*entry);
            if (mixed) section("Intelligente Playlists", "Smart playlists");
            for (const auto* entry : smart) row(*entry);
            if (regular.empty() && smart.empty()) {
                auto* item = new QListWidgetItem(text("Keine Playlists", "No playlists"));
                item->setFlags(Qt::NoItemFlags);
                device_playlists_->addItem(item);
            }
        }
    }
    device_playlists_->setUpdatesEnabled(true);
    const int row_height = std::max(28, device_playlists_->sizeHintForRow(0));
    device_playlists_->setFixedHeight(std::min(5, device_playlists_->count()) * row_height);
    device_playlists_->setVisible(device && currentPage() == kPageDevice);
    if (!device) return;
    // The list follows the open playlist; a freshly opened page picks the first one
    // (playlistBrowser.py:2003 selects the previous playlist the same way).
    QSignalBlocker block(device_playlists_);
    auto target = previous;
    if (!target && snapshot_ == device_snapshot_ && committed_.playlist_id) target = *committed_.playlist_id;
    for (int index = 0; index < device_playlists_->count(); ++index) {
        auto* item = device_playlists_->item(index);
        if (!item || !item->data(Qt::UserRole).isValid()) continue;
        const auto id = item->data(Qt::UserRole).toULongLong();
        if (!target) target = id;
        if (id == target) { device_playlists_->setCurrentItem(item); break; }
    }
}
void Window::openDevicePlaylist(std::uint64_t id) {
    // A playlist row of the device page opens that playlist's titles. The hidden
    // category tree stays the navigation state, so its row is selected with the signals
    // blocked and the query runs once, exactly like activateSource() would.
    if (!snapshot_ || snapshot_->host_index) return;
    const auto node = sources_->index(kSidebarPlaylistCategory, 0, sources_->index(0, 0));
    if (!node.isValid()) return;
    for (int row = 0; row < sources_->rowCount(node); ++row) {
        const auto index = sources_->index(row, 0, node);
        auto filter = sources_->filter(index);
        if (!filter.playlist_id || *filter.playlist_id != id) continue;
        { QSignalBlocker block(tree_->selectionModel()); tree_->setCurrentIndex(index); }
        filter.search = snapshot_ == device_snapshot_ ? search_->text().toUtf8().toStdString()
                                                      : device_filter_.search;
        filter.sort = TrackSort::source_order;
        device_playlist_mode_ = true;
        submit(filter);
        return;
    }
}
bool Window::localCategoryReady(int category) const {
    // "Podcasts" of the PC is the host catalogue (podcasts/local_store.py) and needs
    // neither a device nor an open index. Every other row opens the library page even
    // without an index: its empty state names the category and offers the action that
    // fills it ("Musikordner hinzufügen", files, a playlist), so a fresh start is not
    // a row of greyed-out dead ends (podsyncHeader.py:70 still navigates the scans).
    if (category == kPodcastCategoryRow) return podcasts_ != nullptr;
    return !busy_;
}
void Window::openLibraryCategory(int category) {
    // podsyncHeader.py:70 navigate(value) shows that category of the local library.
    // "Podcasts" switches the page instead of selecting a scan row: the PC's
    // subscriptions exist without any index.
    if (category == kPodcastCategoryRow) {
        library_category_ = category;
        if (!localCategoryReady(category)) return;
        // The PC's own catalogue, never the iPod's (podsyncHeader.py:70).
        openPodcasts(false);
        setPage(kPagePodcasts);
        if (!podcast_local_) return;
        // The reference swaps the library pane for the show list; its first show opens
        // with the newest page of episodes.
        showPodcastPane();
        selectPodcastShow(podcast_show_row_);
        return;
    }
    library_category_ = std::clamp(category, 0, kMediaCategoryCount - 1);
    setPage(kPageLibrary);
    // Any other category browses "Auf diesem PC", so the pane returns to its category
    // list; the subscription list belongs to the podcasts row alone.
    showLibraryCategoriesPane();
    if (library_category_ == kPlaylistCategoryRow) {
        try {
            auto source = localPlaylistSource(true);
            requested_ = {}; requested_.sort = TrackSort::source_order;
            opening_ = true; last_error_.clear();
            ticket_ = reader_.select(std::move(source), requested_); setBusy(true); poll_.start();
            if (library_playlists_ && !library_playlists_->currentItem() && library_playlists_->count())
                library_playlists_->setCurrentRow(0);
        } catch (const std::exception& failure) {
            tracks_->setLocalPlaylist({});
            statusBar()->showMessage(QString::fromUtf8(failure.what()));
        }
        updateLibraryStatus();
        return;
    }
    // A category pick drops the page's playlist navigation: its path filter would
    // otherwise keep hiding the new category's titles.
    if (library_playlists_) {
        QSignalBlocker block(library_playlists_);
        library_playlists_->setCurrentRow(-1);
    }
    tracks_->clearLocalPlaylist();
    // The shared track model may currently show the iPod. The PC navigation
    // belongs to its cached host snapshot, not whichever source was shown last.
    if (!host_snapshot_) {
        if (snapshot_ && snapshot_->host_playlist_projection) {
            snapshot_.reset(); tracks_->replace({}, {});
        }
        updateLibraryStatus();
        return;
    }
    const auto root = pc_sources_->index(0, 0);
    if (!root.isValid()) {
        updateLibraryStatus();
        return;
    }
    // "Playlists" is the stored-playlist list, not a media scan: its first entry opens
    // the way a click on the navigation row does (localPlaylists.py:165-191).
    pc_tree_->expand(root);
    const auto index = pc_sources_->index(library_category_, 0, root);
    // currentChanged is not emitted for a repeated pick. Select explicitly so
    // returning from another source cannot leave its rows under this heading.
    { QSignalBlocker block(pc_tree_->selectionModel()); pc_tree_->setCurrentIndex(index); }
    activateSource(true, index);
    updateLibraryStatus();
}
void Window::openLogFolder() {
    // podsyncHeader.py:205-213 with infrastructure/settings_paths.py: the
    // configured log directory wins, otherwise logs live below the data directory.
    const auto configured = settings_store_.logDirectory();
    const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR");
    const QString base = portable.isEmpty() ? QDir::homePath() + QStringLiteral("/iOpenPod")
                                            : portable + QStringLiteral("/data");
    const QString folder = configured.isEmpty() ? QDir(base).filePath(QStringLiteral("logs")) : configured;
    if (!QDir().mkpath(folder)) {
        statusBar()->showMessage(text("Protokollordner nicht verfügbar", "Log folder is unavailable"));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}
void Window::commitSettings() {
    // settings_persistence.py:53-66: one atomic write per change.
    QString error;
    if (!settings_store_.save(error)) {
        QMessageBox::warning(this, text("Einstellungen nicht gespeichert", "Settings were not saved"), error);
        return;
    }
    if (auto* path = findChild<QLabel*>(QStringLiteral("settingsPath"))) {
        path->setText(settings_store_.path());
        path->setToolTip(settings_store_.path());
    }
}

void Window::applyShowArtworkSetting() {
    // The artwork column shifts every field of the list, so the stored widths have to
    // be re-applied after the model rebuilt its columns (MBListView.py:663-676).
    if (!tracks_) return;
    const bool artwork = settings_store_.showArtworkInTracklist();
    tracks_->setArtwork(artwork);
    // Keep a two-pixel inset above and below each thumbnail.
    const int height = artwork ? style::design::ART_ROW_HEIGHT : style::design::TEXT_ROW_HEIGHT;
    if (table_) table_->verticalHeader()->setDefaultSectionSize(height);
    if (auto* table = findChild<QTableView*>(QStringLiteral("libraryTable")))
        table->verticalHeader()->setDefaultSectionSize(height);
    updateTrackSortIndicators();
    applyColumnLayout();
}

void Window::updateTrackSortIndicators() {
    auto column = TrackModel::Column::title;
    switch (committed_.sort) {
    case TrackSort::artist: column = TrackModel::Column::artist; break;
    case TrackSort::album: column = TrackModel::Column::album; break;
    case TrackSort::duration: column = TrackModel::Column::length; break;
    case TrackSort::date_added: column = TrackModel::Column::date_added; break;
    case TrackSort::date_released:
        column = tracks_->columnOf(TrackModel::Column::date_released) >= 0
            ? TrackModel::Column::date_released : TrackModel::Column::year;
        break;
    default: break;
    }
    const int section = committed_.sort == TrackSort::source_order ? -1 : tracks_->columnOf(column);
    for (auto* view : {table_, findChild<QTableView*>(QStringLiteral("libraryTable"))}) {
        if (!view) continue;
        auto* header = view->horizontalHeader();
        const QSignalBlocker block(header);
        header->setSortIndicatorShown(section >= 0);
        header->setSortIndicator(section, committed_.ascending ? Qt::AscendingOrder : Qt::DescendingOrder);
    }
}

void Window::applyQuickActionsSetting() {
    // One delegate paints the page tree; the switch is a property of it, so the rows
    // relayout without touching the model (podcastBrowser.py:676-678).
    if (!podcast_tree_view_) return;
    if (auto* delegate = static_cast<PodcastRowDelegate*>(podcast_tree_view_->itemDelegate())) {
        delegate->quick_actions = settings_store_.quickActions();
        // The card draws "mehr"/"weniger" itself, so it follows the window's language.
        delegate->english = english_;
    }
    podcast_tree_view_->doItemsLayout();
    podcast_tree_view_->viewport()->update();
}

std::filesystem::path Window::backupDirectory() const {
    // settings.json `backup_dir` wins; the default is the port's <data>/backups
    // (backup_manager.py:72-83 resolves the same fallback on the PC).
    const auto configured = settings_store_.backupDirectory();
    if (!configured.isEmpty()) return fs_path(configured);
    const auto data = settings_store_.directory().isEmpty() ? default_settings_directory()
                                                            : settings_store_.directory();
    return fs_path(device_backup_directory(data));
}

void Window::pruneDeviceBackups(const std::filesystem::path& device_folder) {
    // "Snapshots je Gerät" (settingsPage.py:1419-1421, settings_schema.py:282): the
    // list is newest first, so everything past the limit of this device goes.
    if (device_folder.empty()) return;
    const auto limit = settings_store_.maxBackups();
    const auto directory = backupDirectory();
    int kept = 0;
    for (const auto& snapshot : list_device_backups(directory)) {
        if (fs_path(snapshot.directory).parent_path() != device_folder) continue;
        if (++kept <= limit) continue;
        QString error;
        delete_device_backup(directory, snapshot.id, &error);
    }
}

void Window::checkBackupReminder(const std::shared_ptr<const LibrarySnapshot>& device) {
    if (!settings_store_.backupReminder()) return;
    const auto root = deviceRootOf(device);
    if (!root) return;
    QString error;
    const auto key = device_policy_key(*root, error);
    if (key.isEmpty()) return;
    constexpr qint64 interval = 50 * 24 * 60 * 60;
    const auto now = QDateTime::currentSecsSinceEpoch();
    const auto last = settings_store_.backupReminderAt(key);
    if (last > 0 && last <= now && now - last < interval) return;
    settings_store_.setBackupReminderAt(key, now);
    commitSettings();
    if (last > 0)
        statusBar()->showMessage(text("Zeit für ein iPod-Backup. Datei → Geräte → Geräte-Backups…",
                                      "Time for an iPod backup. File → Devices → Device Backups…"), 12000);
}

void Window::createPlaylist() {
    // localPlaylists.py:372-377 create_regular(): a regular playlist is a title
    // and an empty path list; the store assigns the reference's id.
    bool accepted = false;
    const auto title = QInputDialog::getText(this, text("Neue Playlist", "New playlist"),
                                             text("Name:", "Name:"), QLineEdit::Normal, QString{},
                                             &accepted).trimmed();
    if (!accepted || title.isEmpty()) return;
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) {
        QMessageBox::warning(this, text("Playlist nicht gespeichert", "Playlist was not saved"),
                             QString::fromStdString(error));
        return;
    }
    const QJsonObject payload{{QStringLiteral("Title"), title},
                              {QStringLiteral("local_paths"), QJsonArray{}},
                              {QStringLiteral("sort_order"), 1}};
    const auto json = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact)).toStdString();
    if (store.save(json, error) == 0) {
        QMessageBox::warning(this, text("Playlist nicht gespeichert", "Playlist was not saved"),
                             QString::fromStdString(error));
        return;
    }
    statusBar()->showMessage(text("Playlist angelegt: ", "Playlist created: ") + title, 8000);
    // The new playlist appears in the page's navigation list (localPlaylists.py:372-377
    // ends with refresh(); without it the command left no trace in the window).
    refreshLocalPlaylists();
    // While the page shows the playlists category the new row opens right away: the
    // "Noch keine Playlists" state disappears and the (still empty) playlist names
    // itself.
    if (library_category_ == kPlaylistCategoryRow && library_playlists_)
        if (const auto row = library_playlists_->count() - 1; row >= 0)
            library_playlists_->setCurrentRow(row);
    updatePlaylistActions();
}
void Window::createSmartPlaylist() {
    // localPlaylists.py:369-370 create(): the editor starts empty and the user
    // authors the rules; the port opens it with one empty rule row.
    openSmartPlaylistEditor(QJsonObject{});
}

void Window::createSmartPlaylistFromPreset(const QString& preset) {
    // localPlaylists.py:365-367: a template pre-fills the editor.
    openSmartPlaylistEditor(smart_playlist_preset(preset));
}

void Window::editPlaylistRules() {
    if (currentPage() == kPageDevice && device_playlist_mode_) { inspectDevicePlaylist(true); return; }
    // localPlaylists.py:470-476 edit(): only a smart playlist has rules.
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) {
        QMessageBox::warning(this, text("Regeln nicht bearbeitet", "Rules were not edited"),
                             QString::fromStdString(error));
        return;
    }
    if (library_playlists_ && library_playlists_->isVisible() && library_playlists_->currentItem()) {
        const auto* item = library_playlists_->currentItem();
        const auto id = item->data(Qt::UserRole).toLongLong();
        if (item->data(Qt::UserRole + 2).toBool()) {
            for (const auto& playlist : store.all()) if (playlist.id == id) {
                openSmartPlaylistEditor(QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload)).object());
                return;
            }
        }
    }
    QStringList titles;
    std::vector<LocalPlaylist> smart;
    for (const auto& playlist : store.all()) {
        const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload));
        if (!document.isObject() ||
            !document.object().contains(QStringLiteral("smart_playlist_rules")))
            continue;
        smart.push_back(playlist);
        titles << (playlist.title.empty() ? QString::number(playlist.id)
                                          : QString::fromStdString(playlist.title));
    }
    if (smart.empty()) {
        QMessageBox::information(this, text("Keine intelligente Playlist",
                                            "No smart playlist"),
                                 text("Es gibt keine intelligente Playlist mit Regeln.",
                                      "There is no smart playlist with rules."));
        return;
    }
    bool accepted = false;
    const auto chosen = QInputDialog::getItem(this, text("Regeln bearbeiten", "Edit rules"),
                                              text("Playlist:", "Playlist:"), titles, 0, false,
                                              &accepted);
    if (!accepted) return;
    const auto index = titles.indexOf(chosen);
    if (index < 0) return;
    openSmartPlaylistEditor(
        QJsonDocument::fromJson(QByteArray::fromStdString(smart[static_cast<std::size_t>(index)]
                                                               .payload))
            .object());
}

void Window::openSmartPlaylistEditor(const QJsonObject& payload) {
    // A rule may reference a stored playlist, so the editor needs their names.
    std::vector<PlaylistOption> options;
    QJsonObject lookup;
    {
        PlaylistStore store;
        std::string error;
        if (store.open(error)) {
            for (const auto& playlist : store.all()) {
                const auto document =
                    QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload));
                if (!document.isObject()) continue;
                options.push_back(PlaylistOption{
                    playlist.id, playlist.title.empty() ? QString::number(playlist.id)
                                                        : QString::fromStdString(playlist.title)});
                lookup.insert(QString::number(playlist.id), document.object());
            }
        }
    }
    SmartPlaylistDialog dialog(options, [this](const char* german, const char* english) {
        return text(german, english);
    }, this);
    try { dialog.set_payload(payload); }
    catch (const std::exception& error) {
        QMessageBox::warning(this, text("Regeln nicht lesbar", "Cannot read rules"), QString::fromUtf8(error.what())); return;
    }
    if (payload.isEmpty()) {
        // The reference starts a new playlist with one rule row.
        SmartRule first;
        first.field_id = 0x02;
        first.action_id = 0x01000002;
        dialog.add_rule(first);
    }
    const auto evaluate = [this, &lookup](const QJsonObject& rules, const LibrarySnapshot& source) {
        return evaluate_smart_library(rules, source.tracks, lookup, std::time(nullptr), playback_store_->facts());
    };
    dialog.set_preview([this, &dialog, &evaluate](const QJsonObject& rules) {
        try {
            const auto source = localPlaylistSource();
            const auto selection = evaluate(rules, *source);
            if (!selection.error.isEmpty()) throw std::runtime_error(selection.error.toStdString());
            constexpr std::size_t sample_size = 12;
            const auto count = std::min(sample_size, selection.paths.size());
            QHash<QString, QString> titles;
            for (std::size_t at = 0; at < count; ++at)
                titles.insert(QString::fromStdString(selection.paths[at]), {});
            for (const auto& track : source->tracks) {
                if (!track.local_path) continue;
                auto title = titles.find(path(*track.local_path));
                if (title != titles.end() && track.title) title.value() = string(*track.title);
            }
            QStringList examples;
            for (std::size_t at = 0; at < count; ++at) {
                const auto file = QString::fromStdString(selection.paths[at]);
                const auto title = titles.value(file);
                examples << (title.isEmpty() ? QFileInfo(file).completeBaseName() : title);
            }
            QMessageBox preview(QMessageBox::Information, text("Vorschau", "Preview"),
                text("%L1 Treffer", "%L1 matches").arg(selection.paths.size()), QMessageBox::Ok, &dialog);
            preview.setTextFormat(Qt::PlainText);
            if (selection.paths.size() > count)
                examples << text("… und %L1 weitere", "… and %L1 more").arg(selection.paths.size() - count);
            preview.setInformativeText(examples.join(QLatin1Char('\n')));
            preview.exec();
        } catch (const std::exception& error) {
            QMessageBox::warning(&dialog, text("Vorschau fehlgeschlagen", "Preview failed"),
                                 QString::fromUtf8(error.what()));
        }
    });
    while (dialog.exec() == QDialog::Accepted) {
        auto result = dialog.payload();
        const auto title = result.value("Title").toString().trimmed();
        if (title.isEmpty()) continue;
        if (!result.value("playlist_id").toInteger())
            result.insert("playlist_id", static_cast<qint64>(new_playlist_id()));
        try {
            const auto source = localPlaylistSource();
            const auto selection = evaluate(result, *source);
            if (!selection.error.isEmpty()) throw std::runtime_error(selection.error.toUtf8().toStdString());
            QJsonArray paths;
            for (const auto& path : selection.paths) paths.append(QString::fromStdString(path));
            result.insert("local_paths", paths);
            PlaylistStore store; std::string error;
            if (!store.open(error)) throw std::runtime_error(error);
            const auto saved_id = store.save(QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString(), error);
            if (!saved_id) throw std::runtime_error(error);
            refreshLocalPlaylists(saved_id);
            openLibraryCategory(kPlaylistCategoryRow);
            statusBar()->showMessage(text("Intelligente Playlist gespeichert: ", "Smart playlist saved: ") + title, 5000);
            updatePlaylistActions();
            return;
        } catch (const std::exception& failure) {
            QMessageBox::warning(this, text("Regeln nicht gespeichert", "Rules were not saved"),
                QString::fromUtf8(failure.what()));
        }
    }
}



void Window::deletePlaylist() {
    // localPlaylists.py:638 remove(): the reference deletes the selected
    // playlist; the port asks which stored playlist is meant.
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) {
        QMessageBox::warning(this, text("Playlist nicht gelöscht", "Playlist was not deleted"),
                             QString::fromStdString(error));
        return;
    }
    const auto playlists = store.all();
    if (playlists.empty()) {
        QMessageBox::information(this, text("Keine Playlist", "No playlist"),
                                 text("Es gibt keine lokale Playlist zum Löschen.",
                                      "There is no local playlist to delete."));
        return;
    }
    QStringList titles;
    for (const auto& playlist : playlists)
        titles << (playlist.title.empty() ? QString::number(playlist.id)
                                          : QString::fromStdString(playlist.title));
    bool accepted = false;
    const auto chosen = QInputDialog::getItem(this, text("Playlist löschen", "Delete playlist"),
                                              text("Playlist:", "Playlist:"), titles, 0, false,
                                              &accepted);
    if (!accepted) return;
    const auto index = titles.indexOf(chosen);
    if (index < 0) return;
    if (QMessageBox::question(this, text("Playlist löschen", "Delete playlist"),
                              text("Diese Playlist löschen? Die Musikdateien bleiben erhalten.",
                                   "Delete this playlist? The music files stay.")) != QMessageBox::Yes)
        return;
    if (!store.remove(playlists[static_cast<std::size_t>(index)].id, error)) {
        QMessageBox::warning(this, text("Playlist nicht gelöscht", "Playlist was not deleted"),
                             QString::fromStdString(error));
        return;
    }
    statusBar()->showMessage(text("Playlist gelöscht.", "Playlist deleted."), 8000);
    // A deleted playlist leaves the navigation list (localPlaylists.py:638-650).
    refreshLocalPlaylists();
    updatePlaylistActions();
}

void Window::chooseDevice() {
    // podsyncHeader.py:96 window.selectDevice(): the reference lists the devices
    // its service discovered. The port scans the machines' mount points and opens
    // the chosen database through the normal read path.
    const auto devices = scan_for_ipods();
    if (devices.empty()) {
        QMessageBox::information(
            this, text("iPod auswählen", "Select iPod"),
            text("Kein iPod gefunden. Gesucht wird ein Laufwerk mit "
                 "iPod_Control/iTunes/iTunesDB.",
                 "No iPod found. The port looks for a drive that carries "
                 "iPod_Control/iTunes/iTunesDB."));
        return;
    }
    QStringList labels;
    for (const auto& device : devices)
        labels << path(device.root) + QStringLiteral("  ·  ") + path(device.database);
    bool accepted = false;
    const auto chosen = QInputDialog::getItem(this, text("iPod auswählen", "Select iPod"),
                                              text("Gerät:", "Device:"), labels, 0, false, &accepted);
    if (!accepted) return;
    const auto index = labels.indexOf(chosen);
    if (index < 0) return;
    selectDeviceDatabase(path(devices[static_cast<std::size_t>(index)].database));
}

void Window::showStorageManagement() {
    // databaseStorageBrowser.py:112-156: a component tree with size, limit and
    // details. A classic database is split into its chunks below the iTunesDB
    // row (database_storage.py:382-413); an SQLite device stays file-based.
    const auto report = analyze_database_storage(snapshot_ ? snapshot_->source_path : std::filesystem::path{});
    const bool has_breakdown = snapshot_ && snapshot_->database && !snapshot_->host_index &&
                               report.mode == QStringLiteral("classic");
    StorageBreakdownNode breakdown;
    if (has_breakdown)
        breakdown = build_classic_storage_tree(snapshot_->database->bytes(), report.physical_bytes);
    QDialog dialog(this);
    dialog.setObjectName("storageDialog");
    dialog.setWindowTitle(text("Speicherverwaltung", "Manage Storage"));
    dialog.resize(760, 460);
    auto* layout = new QVBoxLayout(&dialog);
    auto* heading = new QLabel(report.database.isEmpty() ? text("Keine Datenbank geöffnet.", "No database is open.")
                                                         : report.database,
                               &dialog);
    heading->setObjectName("storagePath");
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    heading->setWordWrap(true);
    layout->addWidget(heading);
    auto* tree = new QTreeWidget(&dialog);
    tree->setObjectName("storageTree");
    tree->setColumnCount(5);
    tree->setRootIsDecorated(true);
    tree->setAlternatingRowColors(false);
    tree->setHeaderLabels({text("Komponente", "Component"), text("Größe", "Size"),
                           text("Grenze", "Limit"), text("Details", "Details"),
                           text("Aktion", "Action")});
    // The breakdown rows of one node, with the reference's per-row control
    // (databaseStorageBrowser.py:296-334): only the fields it can shorten get
    // a button, and the button is read-only here.
    const std::function<void(QTreeWidgetItem*, const StorageBreakdownNode&)> add_rows =
        [&](QTreeWidgetItem* parent, const StorageBreakdownNode& node) {
            for (const auto& child : node.children) {
                auto* row = new QTreeWidgetItem(parent);
                row->setText(0, child.label);
                row->setText(1, format_storage_size(child.bytes));
                row->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
                row->setText(3, child.detail);
                row->setData(0, Qt::UserRole, child.kind);
                if (child.mhod_type) {
                    row->setData(0, Qt::UserRole + 1, static_cast<int>(*child.mhod_type));
                    if (is_truncatable_mhod_type(*child.mhod_type)) {
                        auto* inspect = new QPushButton(text("Inspizieren…", "Inspect…"), tree);
                        inspect->setObjectName(QStringLiteral("storageInspectButton"));
                        inspect->setToolTip(text("Feldgrößen und Werte ansehen",
                                                 "Inspect field sizes and values"));
                        const auto type = *child.mhod_type;
                        connect(inspect, &QPushButton::clicked, &dialog,
                                [this, type]() { showStorageFieldInspection(type); });
                        tree->setItemWidget(row, 4, inspect);
                    }
                }
                add_rows(row, child);
            }
        };
    for (const auto& entry : report.entries) {
        auto* item = new QTreeWidgetItem(tree);
        item->setText(0, entry.label);
        item->setText(1, entry.size);
        item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        item->setText(2, entry.limit);
        item->setText(3, entry.details);
        if (has_breakdown && entry.label == QStringLiteral("iTunesDB")) add_rows(item, breakdown);
    }
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(3, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    layout->addWidget(tree, 1);
    const auto summary = report.capacity_size.isEmpty()
                             ? QString{}
                             : QString(text("Frei: %1 von %2", "Free: %1 of %2"))
                                   .arg(report.free_size, report.capacity_size);
    const auto split_note =
        has_breakdown
            ? text("Die Aufteilung zählt Chunk-Köpfe und MHOD-Nutzlasten der logischen Datenbank; "
                   "„Unattributed bytes“ ist, was der Spaziergang nicht zuordnet.",
                   "The split counts chunk headers and MHOD payloads of the logical database; "
                   "\"Unattributed bytes\" is what the walk cannot attribute.")
            : text("Ohne geöffnete klassische Datenbank bleiben es Dateigrößen.",
                   "Without an open classic database these stay file sizes.");
    auto* footer = new QLabel(QStringList{summary, report.note, split_note}
                                  .join(QStringLiteral("  ·  ")),
                              &dialog);
    footer->setObjectName("storageSummary");
    footer->setWordWrap(true);
    layout->addWidget(footer);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

void Window::showStorageFieldInspection(std::uint32_t mhod_type) {
    // database_storage.py:170-244: every stored value of one field, with the
    // payload bytes it occupies, and the limit that can shorten them.
    const bool loaded = snapshot_ && snapshot_->database && !snapshot_->host_index;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("storageFieldDialog"));
    dialog.setWindowTitle(text("Feldwerte: %1", "Field values: %1")
                              .arg(storage_mhod_label(mhod_type)));
    dialog.resize(640, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* heading = new QLabel;
    heading->setObjectName(QStringLiteral("storageFieldSummary"));
    heading->setTextFormat(Qt::PlainText);
    heading->setWordWrap(true);
    heading->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(heading);
    auto* values_view = new QPlainTextEdit;
    values_view->setObjectName(QStringLiteral("storageFieldValues"));
    values_view->setReadOnly(true);
    layout->addWidget(values_view, 1);
    if (!loaded) {
        heading->setText(text("Kein Gerät geöffnet.", "No device is open."));
    } else {
        const auto values = read_storage_field_values(snapshot_->database->bytes(), mhod_type);
        quint64 payload = 0;
        for (const auto& value : values) payload += value.bytes;
        heading->setText(text("%1 Wert(e), zusammen %2 Nutzbytes.",
                              "%1 value(s), %2 payload bytes in total.")
                             .arg(static_cast<qulonglong>(values.size()))
                             .arg(format_storage_size(payload)));
        QStringList lines;
        for (const auto& value : values)
            lines << QStringLiteral("%1   (%2)")
                         .arg(value.value.isEmpty() ? text("(leer)", "(empty)") : value.value,
                              format_storage_size(value.bytes));
        if (lines.isEmpty()) lines << text("Kein Wert gespeichert.", "No value is stored.");
        values_view->setPlainText(lines.join(QLatin1Char('\n')));
    }
    auto* note = new QLabel(text("Kürzen schreibt die Datenbank neu (mit Sicherung); die "
                                 "Musikdateien bleiben unangetastet.",
                                 "Shortening rewrites the database (with a backup); the media "
                                 "files stay untouched."));
    note->setObjectName(QStringLiteral("storageFieldNote"));
    note->setTextFormat(Qt::PlainText);
    note->setWordWrap(true);
    note->setEnabled(false);
    layout->addWidget(note);
    // database_storage.py:247-299: a byte limit per value, 0 removes the field.
    auto* limit_row = new QWidget;
    auto* limit_layout = new QHBoxLayout(limit_row);
    limit_layout->setContentsMargins(0, 0, 0, 0);
    limit_layout->setSpacing(8);
    auto* limit_label = new QLabel(text("Byte-Grenze je Wert:", "Byte limit per value:"));
    limit_layout->addWidget(limit_label);
    auto* limit_box = new QSpinBox;
    limit_box->setObjectName(QStringLiteral("storageTrimBytes"));
    limit_box->setRange(0, 1 << 20);
    limit_box->setSingleStep(64);
    limit_box->setValue(4096);
    limit_box->setSuffix(QStringLiteral(" B"));
    limit_box->setSpecialValueText(text("Feld entfernen", "Remove the field"));
    limit_box->setEnabled(loaded);
    limit_layout->addWidget(limit_box);
    limit_layout->addStretch(1);
    layout->addWidget(limit_row);
    auto* preview = new QLabel;
    preview->setObjectName(QStringLiteral("storageTrimPreview"));
    preview->setTextFormat(Qt::PlainText);
    preview->setWordWrap(true);
    layout->addWidget(preview);
    const auto update_preview = [this, mhod_type, limit_box, preview, loaded]() {
        if (!loaded || !snapshot_ || !snapshot_->database) {
            preview->clear();
            return;
        }
        const auto plan = plan_storage_trim(*snapshot_->database, mhod_type,
                                            static_cast<std::size_t>(limit_box->value()));
        if (plan.empty()) {
            preview->setText(text("Nichts zu kürzen.", "Nothing to shorten."));
            return;
        }
        preview->setText(text("%1 Wert(e) betroffen: %2 → %3.",
                              "%1 value(s) affected: %2 → %3.")
                             .arg(static_cast<qulonglong>(plan.count()))
                             .arg(format_storage_size(plan.bytes_before))
                             .arg(format_storage_size(plan.bytes_after)));
    };
    connect(limit_box, &QSpinBox::valueChanged, preview, [update_preview](int) { update_preview(); });
    update_preview();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto* shorten = new QPushButton(text("Kürzen…", "Shorten…"));
    shorten->setObjectName(QStringLiteral("storageTrimApply"));
    shorten->setEnabled(loaded && is_truncatable_mhod_type(mhod_type));
    buttons->addButton(shorten, QDialogButtonBox::AcceptRole);
    connect(shorten, &QPushButton::clicked, &dialog,
            [this, mhod_type, limit_box, &dialog]() {
                if (!snapshot_ || !snapshot_->database) return;
                const auto plan = plan_storage_trim(*snapshot_->database, mhod_type,
                                                    static_cast<std::size_t>(limit_box->value()));
                if (plan.empty()) {
                    QMessageBox::information(this, text("Kürzen", "Shorten"),
                                             text("Nichts zu kürzen.", "Nothing to shorten."));
                    return;
                }
                const auto question =
                    text("%1 Wert(e) kürzen (%2 → %3)? Die Datenbank wird neu geschrieben.",
                         "Shorten %1 value(s) (%2 → %3)? The database is rewritten.")
                        .arg(static_cast<qulonglong>(plan.count()))
                        .arg(format_storage_size(plan.bytes_before))
                        .arg(format_storage_size(plan.bytes_after));
                if (QMessageBox::question(this, text("Kürzen", "Shorten"), question) !=
                    QMessageBox::Yes)
                    return;
                QString error;
                if (!applyStorageTrim(mhod_type, plan, &error) && !error.isEmpty())
                    QMessageBox::warning(this, text("Kürzen", "Shorten"), error);
                dialog.accept();
            });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
}

bool Window::applyStorageTrim(std::uint32_t mhod_type, const StorageTrimPlan& plan,
                              QString* error) {
    if (error) error->clear();
    // database_storage.py:247-299: the plan is shortened into one draft and
    // written through the guarded removal path, like the tag fixer.
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return false;
    }
    if (!is_truncatable_mhod_type(mhod_type) || plan.empty()) {
        if (error) *error = text("Nichts zu kürzen.", "Nothing to shorten.");
        return false;
    }
    const auto applied = apply_storage_trim(*snapshot_->database, plan);
    if (!applied.content_changed) {
        if (error) *error = text("Die Änderung schreibt nichts.", "The change writes nothing.");
        return false;
    }
    setBusy(true);
    try {
        const auto device = ipod::inspect_device(*root);
        (void)ipod::commit_database_edit(device, snapshot_->database->bytes(), applied.bytes);
    } catch (const std::exception& failure) {
        setBusy(false);
        if (error) *error = QString::fromUtf8(failure.what());
        return false;
    }
    setBusy(false);
    statusBar()->showMessage(text("%1 Wert(e) gekürzt: %2 → %3.",
                                  "%1 value(s) shortened: %2 → %3.")
                                 .arg(static_cast<qulonglong>(plan.count()))
                                 .arg(format_storage_size(plan.bytes_before))
                                 .arg(format_storage_size(plan.bytes_after)), 6000);
    openDatabase(path(snapshot_->source_path));
    return true;
}

void Window::showLibraryMaintenance() {
    // podsyncHeader.py:46 "Lokale Mediathek sichern / übernehmen…". The reference
    // packs the metadata into a ZIP and lets the next start restore it
    // (library_backup.py); the port keeps directory snapshots instead
    // (library_backup.hpp) and defers the restore the same way.
    const auto settings_directory = fs_path(settings_store_.directory().isEmpty()
                                                ? default_settings_directory()
                                                : settings_store_.directory());
    const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR");
    const auto library_directory =
        fs_path(portable.isEmpty() ? QDir::homePath() + "/iOpenPod/library"
                                   : portable + "/data/library");
    const auto root = library_backup_root(settings_directory);

    QDialog dialog(this);
    dialog.setObjectName("libraryMaintenanceDialog");
    dialog.setWindowTitle(text("Lokale Mediathek sichern / übernehmen…",
                               "Back up / import local library…"));
    dialog.resize(720, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel(text("Sichert Einstellungen, Abgleichregeln, Wiedergabelisten und den "
                                 "Mediathekindex – ohne Musikdateien.",
                                 "Backs up settings, sync rules, playlists and the library index – "
                                 "without media files."),
                            &dialog);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* tree = new QTreeWidget(&dialog);
    tree->setObjectName("libraryBackupList");
    tree->setColumnCount(3);
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(true);
    tree->setHeaderLabels({text("Zeitpunkt", "Created"), text("Größe", "Size"),
                           text("Dateien", "Files")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    layout->addWidget(tree, 1);
    auto* footer = new QLabel(&dialog);
    footer->setObjectName("libraryBackupSummary");
    footer->setWordWrap(true);
    layout->addWidget(footer);
    auto* buttons = new QDialogButtonBox(&dialog);
    auto* build = buttons->addButton(text("Sicherung anlegen", "Back Up Now"),
                                     QDialogButtonBox::ActionRole);
    build->setObjectName("libraryBackupCreate");
    auto* restore = buttons->addButton(text("Übernehmen", "Restore"), QDialogButtonBox::ActionRole);
    restore->setObjectName("libraryBackupRestore");
    auto* open_folder =
        buttons->addButton(text("Ordner öffnen", "Open"), QDialogButtonBox::ActionRole);
    open_folder->setObjectName("libraryBackupOpen");
    auto* close = buttons->addButton(QDialogButtonBox::Close);
    close->setObjectName("libraryBackupClose");
    layout->addWidget(buttons);

    const auto fill = [&] {
        tree->clear();
        const auto snapshots = list_library_backups(root);
        for (const auto& snapshot : snapshots) {
            auto* item = new QTreeWidgetItem(tree);
            item->setText(0, snapshot.created);
            item->setText(1, snapshot.size);
            item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
            item->setText(2, QString::number(snapshot.files));
            // The directory name is the id the restore takes, as for devices.
            item->setData(0, Qt::UserRole, snapshot.id);
        }
        footer->setText(
            has_pending_library_restore(root)
                ? text("Eine Sicherung ist für den nächsten Start vorgemerkt.",
                       "A backup is queued for the next start.")
                : text("%1 Sicherungen in %2", "%1 backups in %2")
                      .arg(snapshots.size())
                      .arg(path(root)));
    };
    // fill() clears the list and would re-enter the selection signal, so the
    // button state is a step of its own.
    const auto refresh_restore = [&] {
        restore->setEnabled(tree->currentItem() != nullptr && !has_pending_library_restore(root));
    };
    fill();
    refresh_restore();
    connect(tree, &QTreeWidget::itemSelectionChanged, &dialog, [&] { refresh_restore(); });

    connect(build, &QPushButton::clicked, &dialog, [&] {
        const auto outcome = create_library_backup(settings_directory, library_directory);
        if (!outcome.ok) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), outcome.error);
            return;
        }
        fill();
        refresh_restore();
        statusBar()->showMessage(QString(text("Sicherung angelegt: %1", "Backup created: %1"))
                                     .arg(outcome.snapshot.size),
                                 5000);
    });
    connect(restore, &QPushButton::clicked, &dialog, [&] {
        const auto selected = tree->currentItem();
        if (!selected) return;
        // The stores of the running window keep their databases open, so the
        // restore is only marked here and applied at the next start.
        QString error;
        if (!schedule_library_restore(root, selected->data(0, Qt::UserRole).toString(), &error)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), error);
            return;
        }
        fill();
        refresh_restore();
        QMessageBox::information(&dialog, dialog.windowTitle(),
                                 text("Die Sicherung wird beim nächsten Start übernommen.",
                                      "The backup is applied at the next start."));
    });
    connect(open_folder, &QPushButton::clicked, &dialog, [&] {
        std::error_code ignored;
        std::filesystem::create_directories(root, ignored);
        QDesktopServices::openUrl(QUrl::fromLocalFile(path(root)));
    });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.exec();
}

void Window::showDeviceBackups() {
    const auto device = device_snapshot_;
    const auto root = deviceRootOf(device);
    if (busy_ || !root || transfer_->progress().active()) return;
    // gui/widgets/backupBrowser.py:670: a snapshot list with "Backup Now" and
    // "Open". The port keeps plain file snapshots (backup_store.hpp); the root is
    // settings.json `backup_dir` or <data>/backups.
    const auto directory = backupDirectory();
    QDialog dialog(this);
    dialog.setObjectName("backupDialog");
    dialog.setWindowTitle(text("Geräte-Backups", "Device backups"));
    dialog.resize(720, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* tree = new QTreeWidget(&dialog);
    tree->setObjectName("backupList");
    tree->setColumnCount(4);
    tree->setRootIsDecorated(false);
    tree->setAlternatingRowColors(false);
    tree->setHeaderLabels({text("Zeitpunkt", "Created"), text("Gerät", "Device"),
                           text("Größe", "Size"), text("Dateien", "Files")});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    // The root the dialog uses: settings.json `backup_dir` or <data>/backups. Naming it
    // makes a custom folder visible without opening the settings file.
    auto* folder_label = new QLabel(&dialog);
    folder_label->setObjectName("backupFolder");
    folder_label->setWordWrap(true);
    folder_label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    folder_label->setText(text("Ordner: ", "Folder: ") + path(directory));
    layout->addWidget(folder_label);
    layout->addWidget(tree, 1);
    auto* footer = new QLabel(&dialog);
    footer->setObjectName("backupSummary");
    footer->setWordWrap(true);
    layout->addWidget(footer);
    auto* buttons = new QDialogButtonBox(&dialog);
    auto* backup_now = buttons->addButton(text("Sicherung jetzt anlegen", "Backup Now"),
                                          QDialogButtonBox::ActionRole);
    backup_now->setObjectName("backupNow");
    auto* open_folder = buttons->addButton(text("Ordner öffnen", "Open"), QDialogButtonBox::ActionRole);
    open_folder->setObjectName("backupOpen");
    auto* restore = buttons->addButton(text("Wiederherstellen", "Restore"), QDialogButtonBox::ActionRole);
    restore->setObjectName("backupRestore");
    auto* remove = buttons->addButton(text("Löschen", "Delete"), QDialogButtonBox::ActionRole);
    remove->setObjectName("backupDelete");
    auto* close = buttons->addButton(QDialogButtonBox::Close);
    close->setObjectName("backupClose");
    layout->addWidget(buttons);

    const auto fill = [&] {
        tree->clear();
        const auto snapshots = list_device_backups(directory);
        for (const auto& snapshot : snapshots) {
            auto* item = new QTreeWidgetItem(tree);
            item->setText(0, snapshot.created);
            item->setText(1, snapshot.label);
            item->setText(2, snapshot.size);
            item->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
            item->setText(3, QString::number(snapshot.files));
            item->setData(0, Qt::UserRole, snapshot.directory);
            // The ID includes the device directory to disambiguate equal timestamps.
            item->setData(0, Qt::UserRole + 1, snapshot.id);
        }
        footer->setText(QString(text("%1 Sicherungen in %2", "%1 backups in %2"))
                            .arg(snapshots.size())
                            .arg(path(directory)));
    };
    fill();

    connect(backup_now, &QPushButton::clicked, &dialog, [&] {
        if (device_snapshot_ != device || busy_ || transfer_->progress().active()) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     text("Kein Gerät geöffnet.", "No device is open."));
            return;
        }
        const auto label = device_label_.isEmpty() ? QStringLiteral("iPod") : device_label_;
        const auto outcome = run_backup(&dialog, text("Sicherung wird angelegt…", "Creating backup…"),
            [root = *root, directory, label] { return create_device_backup(root, directory, label); });
        if (!outcome.ok) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), outcome.error);
            return;
        }
        // "Snapshots je Gerät": the new backup pushes the older ones past the limit out
        // (settingsPage.py:1419-1421).
        pruneDeviceBackups(fs_path(outcome.snapshot.directory).parent_path());
        QString key_error;
        const auto key = device_policy_key(*root, key_error);
        if (!key.isEmpty()) {
            settings_store_.setBackupReminderAt(key, QDateTime::currentSecsSinceEpoch());
            commitSettings();
        }
        fill();
        statusBar()->showMessage(QString(text("Sicherung angelegt: %1", "Backup created: %1"))
                                     .arg(outcome.snapshot.size),
                                 5000);
    });
    connect(restore, &QPushButton::clicked, &dialog, [&] {
        const auto selected = tree->currentItem();
        if (!selected) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     text("Keine Sicherung ausgewählt.", "No backup selected."));
            return;
        }
        if (device_snapshot_ != device || busy_ || transfer_->progress().active()) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     text("Kein Gerät geöffnet.", "No device is open."));
            return;
        }
        const auto id = selected->data(0, Qt::UserRole + 1).toString();
        const auto question = text("Sicherung „%1“ von %2 auf diesem iPod wiederherstellen?",
                                   "Restore backup “%1” from %2 to this iPod?")
                                  .arg(selected->text(1), selected->text(0));
        if (QMessageBox::question(&dialog, dialog.windowTitle(), question,
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
            != QMessageBox::Yes)
            return;
        const auto outcome = run_backup(&dialog, text("Sicherung wird wiederhergestellt…", "Restoring backup…"),
            [root = *root, directory, id] { return restore_device_backup(root, directory, id); });
        if (!outcome.ok) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), outcome.error);
            return;
        }
        fill();
        dialog.accept();
        openDatabase(path(device->source_path));
        statusBar()->showMessage(text("Sicherung wiederhergestellt: %1",
                                      "Backup restored: %1").arg(outcome.snapshot.created), 5000);
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        const auto selected = tree->currentItem();
        if (!selected) {
            QMessageBox::information(&dialog, dialog.windowTitle(),
                                     text("Keine Sicherung ausgewählt.", "No backup selected."));
            return;
        }
        const auto id = selected->data(0, Qt::UserRole + 1).toString();
        if (QMessageBox::question(&dialog, dialog.windowTitle(),
                                  text("Diese Sicherung wird dauerhaft gelöscht. Fortsetzen?",
                                       "This backup is deleted permanently. Continue?"))
            != QMessageBox::Yes)
            return;
        QString error;
        if (!delete_device_backup(directory, id, &error)) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), error);
            return;
        }
        fill();
        statusBar()->showMessage(text("Sicherung gelöscht.", "Backup deleted."), 5000);
    });
    connect(open_folder, &QPushButton::clicked, &dialog, [&] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(path(directory)));
    });
    connect(close, &QPushButton::clicked, &dialog, &QDialog::reject);
    dialog.exec();
}

void Window::applyPodcastBadge(const QString& mode) {
    // localPodcastBrowser.py:576-589: which counter a subscription row shows.
    const auto badge = mode == QLatin1String("not_transferred") ? PodcastBadge::notTransferred
                                                                : PodcastBadge::unplayed;
    if (podcast_feeds_) podcast_feeds_->badgeMode(badge);
    if (podcast_badge_unplayed_ && podcast_badge_not_transferred_) {
        const QSignalBlocker block_a(podcast_badge_unplayed_);
        const QSignalBlocker block_b(podcast_badge_not_transferred_);
        podcast_badge_unplayed_->setChecked(badge == PodcastBadge::unplayed);
        podcast_badge_not_transferred_->setChecked(badge == PodcastBadge::notTransferred);
    }
}


int Window::localPlaylistCount() {
    PlaylistStore store;
    std::string error;
    if (!store.open(error)) return 0;
    return static_cast<int>(store.all().size());
}

void Window::rememberMusicFolder(const QString& folder) {
    auto entries = settings_store_.mediaFolders();
    for (const auto& value : entries) {
        const auto directory = value.toObject().value(QStringLiteral("directory")).toString();
        if (QString::compare(QDir::cleanPath(directory), QDir::cleanPath(folder),
                             Qt::CaseInsensitive) == 0)
            return;
    }
    QJsonObject entry;
    entry.insert(QStringLiteral("directory"), QDir::toNativeSeparators(QDir::cleanPath(folder)));
    entry.insert(QStringLiteral("recurse"), true);
    entry.insert(QStringLiteral("media_types"),
                 QJsonArray{QStringLiteral("music"), QStringLiteral("video"),
                            QStringLiteral("photo"), QStringLiteral("playlists")});
    entries.append(entry);
    settings_store_.setMediaFolders(entries);
    commitSettings();
}

void Window::chooseMusicFolders() {
    // settings_schema.py:214-215 and infrastructure/media_folders.py: the list
    // holds one {directory, recurse, media_types} entry per folder. The port then
    // runs its normal folder import, so the index gets the collection key the
    // reference would write for the same folder.
    // Start at the stored folder: choosing a new one must not look like the old one
    // was forgotten.
    QString start = QDir::homePath();
    for (const auto& value : settings_store_.mediaFolders()) {
        const auto directory = value.toObject().value(QStringLiteral("directory")).toString();
        if (!directory.isEmpty() && QDir(directory).exists()) {
            start = directory;
            break;
        }
    }
    const auto folder = QFileDialog::getExistingDirectory(
        this, text("Musikordner festlegen", "Choose music folders"), start,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (folder.isEmpty()) return;
    rememberMusicFolder(folder);
    statusBar()->showMessage(text("Musikordner: ", "Music folder: ") + folder, 8000);
    importFolder(folder);
}


void Window::poll() {
    const auto notice = reader_.take_notice(); if (!notice || notice->ticket != ticket_) return;
    if (notice->stage == LibraryLoadStage::failed || notice->stage == LibraryLoadStage::cancelled) {
        last_error_ = notice->stage == LibraryLoadStage::failed ? string(notice->error) : QString{};
        opening_ = false; candidate_.reset(); requested_ = committed_; setBusy(false); poll_.stop();
        if (!debounce_.isActive()) { QSignalBlocker block(search_); search_->setText(string(committed_.search)); }
        { QSignalBlocker block(tree_->selectionModel()), pc_block(pc_tree_->selectionModel());
          tree_->setCurrentIndex(snapshot_ && !snapshot_->host_index ? sources_->indexForFilter(committed_) : QModelIndex{});
          pc_tree_->setCurrentIndex(snapshot_ && snapshot_->host_index ? pc_sources_->indexForFilter(committed_) : QModelIndex{}); }
        statusBar()->showMessage(last_error_.isEmpty() ? text("Abgebrochen", "Cancelled") : last_error_);
        if (device_selection_ticket_ == notice->ticket) return;
        // A remembered collection can vanish when the index was rebuilt for another
        // folder set. Forget the key and read again without one instead of leaving the
        // remembered music folder empty.
        if (notice->stage == LibraryLoadStage::failed &&
            last_error_.contains(QStringLiteral("no longer exists")) &&
            !settings_store_.hostCollection().isEmpty() && !notice->path.empty()) {
            settings_store_.setHostCollection(QString());
            commitSettings();
            openHostIndex(path(notice->path), {});
            return;
        }
        if (!notice->choices.empty()) {
            QStringList titles; for (const auto& choice : notice->choices) titles.push_back(string(choice.title));
            bool accepted = false;
            const auto chosen = QInputDialog::getItem(this, text("PC-Sammlung auswählen", "Choose PC Collection"), QString{}, titles, 0, false, &accepted);
            const auto index = titles.indexOf(chosen);
            if (accepted && index >= 0) openHostIndex(path(notice->path), notice->choices[static_cast<std::size_t>(index)].key);
            else { last_error_.clear(); statusBar()->showMessage(text("Abgebrochen", "Cancelled")); }
        }
        return;
    }
    if (notice->stage != LibraryLoadStage::ready) return;
    const bool picked_device = device_selection_ticket_ == notice->ticket;
    if (!notice->selection) {
        const bool pc_view = snapshot_ ? snapshot_->host_index :
            currentPage() == kPageLibrary || (currentPage() == kPagePodcasts && podcast_local_);
        if (picked_device && pc_view) {
            publishBackgroundDevice(notice->snapshot);
            return;
        }
        candidate_ = notice->snapshot; requested_ = {}; requested_.sort = TrackSort::title;
        if (candidate_->host_index) requested_.category = MediaCategory::music;
        if (picked_device && snapshot_ && !snapshot_->host_index) {
            requested_ = committed_;
            if (requested_.playlist_id) {
                const auto& lists = candidate_->playlists;
                const auto match = std::find_if(lists.begin(), lists.end(), [&](const auto& entry) {
                    return !entry.master && entry.id == *requested_.playlist_id;
                });
                if (match == lists.end()) {
                    requested_.playlist_id.reset();
                    for (const auto& entry : lists)
                        if (!entry.master) { requested_.playlist_id = entry.id; break; }
                }
            }
        }
        ticket_ = reader_.select(candidate_, requested_);
        if (picked_device) device_selection_ticket_ = ticket_;
        return;
    }
    if (picked_device && podcast_local_) podcast_device_seen_ = deviceRootOf(notice->snapshot);
    const bool new_source = snapshot_ != notice->snapshot;
    if (new_source && !notice->snapshot->host_index && notice->snapshot != device_snapshot_) {
        artwork_catalog_.reset();
        artwork_catalog_key_.clear();
        artwork_cache_.clear();
    }
    snapshot_ = notice->snapshot; committed_ = requested_; opening_ = false;
    // The library page's empty state follows the published category, so a rebuilt
    // page never explains the previous one.
    if (snapshot_->host_index) {
        if (committed_.category && *committed_.category < MediaCategory::unknown)
            library_category_ = static_cast<int>(*committed_.category);
        else if (committed_.playlist_id)
            library_category_ = kPlaylistCategoryRow;
    }
    // The template switches the column set with the content on screen, and its widths
    // come from the settings file (MBListView.py:563-587, :663-676).
    tracks_->replace(snapshot_, notice->selection);
    tracks_->content(trackContent(committed_));
    applyColumnLayout();
    updateTrackSortIndicators();
    if (new_source) {
        candidate_.reset();
        auto& stored = snapshot_->host_index ? host_snapshot_ : device_snapshot_;
        auto model = snapshot_->host_index ? pc_sources_ : sources_; auto source_tree = snapshot_->host_index ? pc_tree_ : tree_;
        if (stored != snapshot_) {
            if (!snapshot_->host_playlist_projection) stored = snapshot_;
            QSignalBlocker block(source_tree->selectionModel()); model->replace(snapshot_);
        }
        // The tree is the port's navigation state, not a column of the view (see the
        // device page): expanded so its rows stay resolvable, never shown.
        source_tree->expand(model->index(0, 0));
    }
    (snapshot_->host_index ? host_filter_ : device_filter_) = committed_;
    { QSignalBlocker block(search_); search_->setText(string(committed_.search)); }
    { QSignalBlocker block(tree_->selectionModel()), pc_block(pc_tree_->selectionModel());
      auto active_tree = snapshot_->host_index ? pc_tree_ : tree_; auto inactive_tree = snapshot_->host_index ? tree_ : pc_tree_;
      auto model = snapshot_->host_index ? pc_sources_ : sources_;
      inactive_tree->clearSelection(); inactive_tree->setCurrentIndex({});
      const auto selected = model->indexForFilter(committed_); active_tree->setCurrentIndex(selected); active_tree->expand(selected.parent()); }
    setBusy(false); poll_.stop();
    if (new_source) {
        // Remember the PC collection so the next start reopens it directly instead of
        // asking for one.
        if (snapshot_->host_index && !snapshot_->host_playlist_projection && !snapshot_->configuration.empty()) {
            const auto key = QString::fromStdString(snapshot_->configuration);
            if (settings_store_.hostCollection() != key) {
                settings_store_.setHostCollection(key);
                commitSettings();
            }
        }
        // A published source changes the texts around the list (window title, device
        // card, pages) and the podcast catalogue; retranslate() is that whole update.
        retranslate();
        // Cover thumbnails of a device library are decoded once per image on a worker;
        // the first paint of a row no longer reads and parses the whole ArtworkDB.
        requestArtworkPrefetch();
    } else {
        // Only the filter changed (search text, sort, category of the same library).
        // The publish path must not repeat the whole text update: it re-selected the
        // sidebar, rebuilt the photo page and reconciled the podcast catalogue on every
        // keystroke, which is what made all texts in the window flicker.
        updateLibraryStatus();
        updateHeadingText();
        updateDeviceActions();
    }
    // The podcast catalogue follows the published source in syncPodcasts() (called by
    // updateHeading), so an open music folder never replaces a chosen PC catalogue.
    updateDevicePlaylists();
    if (snapshot_->host_index && !snapshot_->host_playlist_projection) statusBar()->clearMessage();
    else if (!snapshot_->host_index) statusBar()->showMessage(QString::number(tracks_->rowCount()) + text(" Titel", " tracks"));
    if (new_source && !snapshot_->host_index) checkBackupReminder(device_snapshot_);
    if (device_playlist_after_reload_ && !snapshot_->host_index) {
        const auto id = *device_playlist_after_reload_;
        device_playlist_after_reload_.reset();
        openDevicePlaylist(id);
        updateDevicePlaylists();
        if (device_playlists_) {
            const QSignalBlocker block(device_playlists_);
            for (int row = 0; row < device_playlists_->count(); ++row) {
                if (device_playlists_->item(row)->data(Qt::UserRole).toULongLong() == id) {
                    device_playlists_->setCurrentRow(row);
                    break;
                }
            }
        }
    }
}
int Window::currentPage() const { return central_ ? central_->currentIndex() : kPageDevice; }
int Window::pageCount() const { return central_ ? central_->count() : 0; }
void Window::setPage(int page) {
    if (!central_ || central_->count() == 0) return;
    // app.py:1216 clamps a restored page instead of trusting the old index.
    restore_page_ = std::clamp(page, 0, central_->count() - 1);
    central_->setCurrentIndex(restore_page_);
    // The podcast page names its catalogue on the left: the PC catalogue shows its
    // subscription list there, while the device page keeps "Auf diesem PC" as its sidebar
    // and lists the device's shows plainly in the content area.
    if (restore_page_ == kPagePodcasts) {
        if (podcast_local_) showPodcastPane();
        else showLibraryCategoriesPane();
    } else {
        showLibraryCategoriesPane();
    }
    updateNavigationSelection();
    updatePlaybackActions();
}
void Window::showCategory(int category) {
    // app.py:1126-1134: a category opens its page; the reference then displays
    // the matching library category (library_navigation.py:33-46).
    restore_category_ = category;
    switch (category) {
    // The sidebar's categories belong to the device browser (sidebar.py:1062 and
    // add_device_shortcuts in podsyncShell.py:63-82). Its rows therefore open the
    // iPod's own categories, never the PC titles of an open index.
    case kSidebarMusicCategory: openDeviceCategory(0); break;      // Tracks
    // The row belongs to the iPod, so it opens the device's subscriptions; the PC
    // catalogue is the left pane's row (podsyncHeader.py:70). Without a loaded device
    // the row is greyed (updateDeviceActions) and this does nothing.
    case kSidebarPodcastCategory:
        if (!deviceRootOf(device_snapshot_)) return;
        openPodcasts(true);
        setPage(kPagePodcasts);
        break;
    case kSidebarAudiobookCategory: openDeviceCategory(2); break;
    case kSidebarSeriesCategory: openDeviceCategory(3); break;
    case kSidebarMovieCategory: openDeviceCategory(4); break;
    case kSidebarVideoCategory: openDeviceCategory(5); break;
    case kSidebarPlaylistCategory: openDeviceCategory(6); break;
    default: setPage(kPageDevice); break;
    }
}
void Window::applyPageState() {
    // app.py:1217-1218 restores page and category after a rebuild.
    if (central_ && central_->count() > 0) central_->setCurrentIndex(std::min(restore_page_, central_->count() - 1));
    restore_page_ = currentPage();
    if (sidebar_) {
        if (restore_category_ < 0) sidebar_->clearCategory();
        else sidebar_->markCategory(restore_category_);
    }
    updateNavigationSelection();
}
void Window::updateDeviceLabel() {
    const auto root = deviceRootOf(device_snapshot_);
    if (root && *root == device_label_root_) return;
    device_label_root_ = root.value_or(std::filesystem::path{});
    device_label_.clear();
    if (root) {
        if (const auto model = ipod::read_device_model(*root / "iPod_Control"))
            device_label_ = QString::fromStdString(model->family) + QStringLiteral(" · ") +
                            QString::fromStdString(model->generation);
    }
}
void Window::updateSidebarInfo() {
    sidebar_snapshot_ = device_snapshot_.get();
    if (!sidebar_) return;
    if (!device_snapshot_) {
        // A saved PC index is not a device: the card stays empty (app.py:1346).
        sidebar_->clearDeviceInfo();
        return;
    }
    // app.py:1456-1487 fills the card from the loaded device library.
    QString name;
    for (const auto& playlist : device_snapshot_->playlists)
        if (playlist.master && playlist.title) { name = QString::fromStdString(*playlist.title); break; }
    // app.py:1456 falls back to the identity name and then to "Unk iPod".
    if (name.isEmpty()) name = device_label_.isEmpty() ? QStringLiteral("iPod") : device_label_;
    std::set<std::string> albums; // build_album_list (app.py:1438)
    std::int64_t duration = 0;
    for (const auto& track : device_snapshot_->tracks) {
        if (track.duration_ms) duration += static_cast<std::int64_t>(*track.duration_ms);
        if (track.album && !track.album->empty()) albums.insert(*track.album);
    }
    // app.py:1456-1487 fills the card from the loaded device library; the summary's
    // size argument stays 0 because the card quotes the free space instead.
    sidebar_->updateDeviceInfo(name, device_label_, static_cast<int>(device_snapshot_->tracks.size()),
                               static_cast<int>(albums.size()), 0, duration);
    // sidebar.py:713-745: the two meters and the technical rows come from the device
    // inspection, never from the library rows, so a large library costs nothing here.
    if (const auto root = deviceRootOf(device_snapshot_)) {
        // The meters need no SysInfo: a device with a broken identity still has a disk.
        std::error_code space_error;
        const auto space = std::filesystem::space(*root, space_error);
        if (!space_error) sidebar_->setDeviceStorage(space.capacity, space.available);
        try {
            const auto info = ipod::inspect_device(*root);
            // device/capabilities.py:26-27, :576-595: 32 MiB by default, 64 MiB for a
            // 5th/5.5th generation iPod with 60 GB or more.
            quint64 limit = 32ull * 1024ull * 1024ull;
            if (info.model && info.model->family == "iPod" &&
                (info.model->generation == "5th Gen" ||
                 info.model->generation == "5.5th Gen")) {
                int capacity_gb = 0;
                for (const char digit : info.model->capacity) {
                    if (digit >= '0' && digit <= '9') capacity_gb = capacity_gb * 10 + (digit - '0');
                    else if (capacity_gb > 0) break;
                }
                if (capacity_gb >= 60) limit = 64ull * 1024ull * 1024ull;
            }
            quint64 database_bytes = 0;
            std::error_code size_error;
            const auto database_size = std::filesystem::file_size(info.database_path, size_error);
            if (!size_error) database_bytes = database_size;
            sidebar_->setDatabaseStorage(database_bytes,
                                         device_snapshot_ && device_snapshot_->database ? limit : 0,
                                         path(info.database_path));
            sidebar_->clearTechnicalDetails();
            const auto or_dash = [](const std::string& value) {
                return value.empty() ? QStringLiteral("—") : QString::fromStdString(value);
            };
            const auto model_number = ipod::canonical_model_number(info.identity.model_number);
            sidebar_->setTechnicalValue(
                "Model #", or_dash(model_number.empty() ? info.identity.model_number : model_number));
            sidebar_->setTechnicalValue("Serial", or_dash(info.identity.serial_number));
            sidebar_->setTechnicalValue("FW GUID", or_dash(info.identity.firewire_guid_hex));
            if (info.model) {
                QString product = QString::fromStdString(info.model->family);
                if (!info.model->generation.empty())
                    product += QLatin1Char(' ') + QString::fromStdString(info.model->generation);
                sidebar_->setTechnicalValue("Product", product);
            }
            sidebar_->setTechnicalValue(
                "Database",
                QString::number(info.database_version) +
                    (info.compressed ? text(" (komprimiert)", " (compressed)") : QString{}));
            sidebar_->setTechnicalValue("DB Limit", format_storage_size(limit));
            const auto scheme = info.hashing_scheme == 1   ? QStringLiteral("HASH58")
                                : info.hashing_scheme == 2 ? QStringLiteral("HASH72")
                                : info.hashing_scheme == 3 ? QStringLiteral("HASHAB")
                                                           : text("keine", "none");
            sidebar_->setTechnicalValue("Checksum", scheme);
            sidebar_->setTechnicalValue("Hash Scheme", QString::number(info.hashing_scheme));
            if (!space_error) {
                const auto gigabytes = [](quint64 bytes) {
                    return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0),
                                           'f', 1) + QStringLiteral(" GB");
                };
                sidebar_->setTechnicalValue("Disk Size", gigabytes(space.capacity));
                sidebar_->setTechnicalValue("Free Space", gigabytes(space.available));
            }
            if (info.model) {
                // The port's table knows the format IDs, not the reference's pixel
                // sizes, so the row lists the IDs instead of inventing dimensions.
                const auto formats = ipod::device_cover_art_formats(info.model->family,
                                                                    info.model->generation);
                QStringList ids;
                for (const auto id : formats) ids << QString::number(id);
                sidebar_->setTechnicalValue("Art Formats", ids.join(QStringLiteral(", ")));
            }
        } catch (const std::exception&) {
            // A broken SysInfo leaves the meters hidden; nothing is invented.
        }
    }
    // The photo page of the reference is a View entry, not a sidebar row; the entry
    // follows the device's photo database (library_navigation.py:9-11).
    bool photo_database = false;
    if (const auto device = deviceRootOf(device_snapshot_); device) {
        const auto photos = ipod::read_photo_database(*device);
        photo_database = photos.present && photos.valid;
    }
    sidebar_->setVideoVisible(true);
    sidebar_->setPodcastVisible(true);
    if (photos_) photos_->setEnabled(photo_database);
    // app.py:1456-1487: the tag-fix row shows what the normalizer would change.
    // The port has the scanner, the suggestion and the dialog, so the row is live
    // instead of permanently disabled.
    if (device_snapshot_ && device_snapshot_->database) {
        const auto scanned = read_tag_scan_tracks(*device_snapshot_->database);
        const auto suggestion = suggest_ipod_library_tag_fixes(scanned, ipodProfile());
        sidebar_->setTagFixesAvailable(!scanned.empty());
        sidebar_->setTagFixCount(static_cast<int>(suggestion.changed_field_count()),
                                 static_cast<int>(suggestion.changed_track_count()));
    } else {
        sidebar_->setTagFixesAvailable(false);
        sidebar_->setTagFixCount(0);
    }
}
void Window::copySelection() {
    QStringList lines;
    for (const auto row : selectedModelRows()) {
        const auto* track = tracks_->track(row);
        if (track)
            lines.push_back(optional(track->title) + QLatin1Char('\t') + optional(track->artist) +
                            QLatin1Char('\t') + optional(track->album));
    }
    if (!lines.empty()) QApplication::clipboard()->setText(lines.join(QLatin1Char('\n')));
}
std::optional<std::filesystem::path> Window::deviceRoot() const {
    return deviceRootOf(snapshot_);
}
std::optional<std::filesystem::path> Window::deviceRootOf(
    const std::shared_ptr<const LibrarySnapshot>& snapshot) const {
    if (!snapshot || snapshot->host_index) return std::nullopt;
    const auto itunes = snapshot->source_path.parent_path();
    if (itunes.filename() != "iTunes") return std::nullopt;
    const auto control = itunes.parent_path();
    if (control.filename() != "iPod_Control") return std::nullopt;
    return control.parent_path();
}
bool Window::eventFilter(QObject* watched, QEvent* event) {
    // A half-built window must not see an event: the filter is installed at the end of
    // the constructor, but Qt may deliver events earlier on some platforms.
    if (!table_ || !sidebar_) return QMainWindow::eventFilter(watched, event);
    // The tree can consume Left after closing a context menu. Route Alt+Left
    // directly to the visible back button before the view handles navigation.
    if (watched == podcast_tree_view_ && podcast_library_back_->isVisible() &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Left && key->modifiers() == Qt::AltModifier) {
            event->accept();
            if (event->type() == QEvent::KeyPress) podcast_library_back_->click();
            return true;
        }
    }
    // A media drop onto the sidebar transfers into the category row under the cursor
    // Each drop targets the media category under the cursor.
    if (sidebar_ && watched == sidebar_ &&
        (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove ||
         event->type() == QEvent::DragLeave || event->type() == QEvent::Drop)) {
        const auto row_under = [this](const QPoint& position) {
            const auto global = sidebar_->mapToGlobal(position);
            for (int index = 0; index < kSidebarCategoryCount; ++index) {
                auto* row = sidebar_->categoryButton(index);
                if (!row || !row->isVisible()) continue;
                if (row->rect().contains(row->mapFromGlobal(global))) return index;
            }
            return -1;
        };
        const auto device_ready = [this] {
            return !busy_ && deviceRootOf(device_snapshot_).has_value() && !transfer_->progress().active();
        };
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            auto* drag = static_cast<QDragMoveEvent*>(event);
            const auto category = row_under(drag->position().toPoint());
            const auto kind = transfer_kind(static_cast<MediaCategory>(category));
            const bool allowed = device_ready() && kind && !transfer_files(drag->mimeData(), *kind).isEmpty() &&
                                 (!dynamic_cast<const PodcastEpisodeDrag*>(drag->mimeData()) ||
                                  category == kSidebarPodcastCategory);
            sidebar_->setDropTarget(allowed ? category : -1);
            if (allowed) drag->acceptProposedAction(); else drag->ignore();
            return true;
        }
        if (event->type() == QEvent::DragLeave) {
            sidebar_->setDropTarget(-1);
            return true;
        }
        sidebar_->setDropTarget(-1);
        auto* drop = static_cast<QDropEvent*>(event);
        const auto category = row_under(drop->position().toPoint());
        const auto kind = transfer_kind(static_cast<MediaCategory>(category));
        if (!device_ready() || !kind) {
            drop->ignore();
            return true;
        }
        if (const auto* drag = dynamic_cast<const PodcastEpisodeDrag*>(drop->mimeData())) {
            drop->ignore();
            if (!podcast_local_ || category != kSidebarPodcastCategory || !podcast_feeds_ ||
                drag->episodes.empty()) return true;
            std::vector<PodcastRow> rows;
            for (const auto& item : drag->episodes) {
                const auto* feed = podcast_feeds_->feed(item.location.feed);
                const auto at = static_cast<std::size_t>(item.location.episode);
                // Reject the entire drag if a feed refresh invalidated any row.
                if (!feed || feed->feed_url != item.feed_url || at >= feed->episodes.size() ||
                    feed->episodes[at].guid != item.guid ||
                    feed->episodes[at].downloaded_path != item.downloaded_path) return true;
                rows.push_back({item.location.feed, item.location.episode});
            }
            transferPodcastRows(std::move(rows));
            drop->acceptProposedAction();
            return true;
        }
        const auto files = transfer_files(drop->mimeData(), *kind);
        if (files.isEmpty()) {
            drop->ignore();
            return true;
        }
        startTransfer(files, *kind, true);
        drop->acceptProposedAction();
        return true;
    }
    // The library page's table only needs the resize refit: its drops are not device
    // transfers (that target stays the device table below).
    if (auto* library_table = findChild<QTableView*>(QStringLiteral("libraryTable"));
        library_table && watched == library_table->viewport()) {
        if (event->type() == QEvent::Resize) applyColumnLayout();
        return QMainWindow::eventFilter(watched, event);
    }
    if (watched != table_->viewport()) return QMainWindow::eventFilter(watched, event);
    // The columns fill the visible list: after a resize the stored layout is scaled to
    // the new width again instead of running under the pane's right edge.
    if (event->type() == QEvent::Resize) {
        applyColumnLayout();
        return QMainWindow::eventFilter(watched, event);
    }
    // The device pane shows its accent frame while a drop is over the device
    // (window_layout.py:72-81, property podsyncDropActive).
    const auto set_drop_frame = [this](bool active) {
        if (!device_pane_ || device_pane_->property("podsyncDropActive").toBool() == active) return;
        device_pane_->setProperty("podsyncDropActive", active);
        device_pane_->style()->unpolish(device_pane_);
        device_pane_->style()->polish(device_pane_);
        device_pane_->update();
    };
    // The list shows one category, so that category decides whether a drop is allowed.
    const auto target = [this] {
        return committed_.category ? *committed_.category : MediaCategory::unknown;
    };
    const auto supported = [](MediaCategory category) {
        return transfer_kind(category).has_value();
    };
    if (event->type() == QEvent::DragEnter) {
        auto* drag = static_cast<QDragEnterEvent*>(event);
        const bool allowed = snapshot_ && !snapshot_->host_index && !transfer_->progress().active() &&
                             supported(target()) && !transfer_files(drag->mimeData(), *transfer_kind(target())).isEmpty() &&
                             !dynamic_cast<const PodcastEpisodeDrag*>(drag->mimeData());
        if (allowed) drag->acceptProposedAction(); else drag->ignore();
        set_drop_frame(allowed);
        return true;
    }
    if (event->type() == QEvent::DragMove) {
        auto* drag = static_cast<QDragMoveEvent*>(event);
        if (snapshot_ && !snapshot_->host_index && !transfer_->progress().active() &&
            supported(target()) && !transfer_files(drag->mimeData(), *transfer_kind(target())).isEmpty() &&
            !dynamic_cast<const PodcastEpisodeDrag*>(drag->mimeData()))
            drag->acceptProposedAction();
        else
            drag->ignore();
        return true;
    }
    if (event->type() == QEvent::DragLeave) {
        set_drop_frame(false);
        return false;
    }
    if (event->type() == QEvent::Drop) {
        set_drop_frame(false);
        auto* drop = static_cast<QDropEvent*>(event);
        const auto category = target();
        if (dynamic_cast<const PodcastEpisodeDrag*>(drop->mimeData())) { drop->ignore(); return true; }
        if (!snapshot_ || snapshot_->host_index || !supported(category)) { drop->ignore(); return true; }
        const auto kind = *transfer_kind(category);
        const auto files = transfer_files(drop->mimeData(), kind);
        if (files.isEmpty()) { drop->ignore(); return true; }
        startTransfer(files, kind, true);
        drop->acceptProposedAction();
        return true;
    }
    return QMainWindow::eventFilter(watched, event);
}
void Window::startTransfer(const QStringList& files, ipod::MediaKind kind, bool direct) {
    // The target is the mounted iPod, not the page in front: a drop onto the sidebar
    // or a transfer from the PC library happens while a PC index is shown
    // (window_layout.py:72-81 accepts the drop on the window, app.py:3241-3327).
    const auto device = device_snapshot_;
    const auto root = deviceRootOf(device);
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet.", "No device is open."));
        return;
    }
    if (busy_ || transfer_->progress().active() || files.isEmpty()) return;
    if (!direct || files.size() != 1) {
        const auto category = kind == ipod::MediaKind::music ? text("Musik", "Music")
                            : kind == ipod::MediaKind::podcast ? text("Podcasts", "Podcasts")
                            : kind == ipod::MediaKind::movie ? text("Filme", "Movies")
                            : kind == ipod::MediaKind::tv_show ? text("Serien", "TV Shows")
                                                              : text("Hörbücher", "Audiobooks");
        QMessageBox confirm(QMessageBox::Question, text("Übertragung bestätigen", "Confirm transfer"),
            text("%L1 Dateien übertragen?", "Transfer %L1 files?").arg(files.size()),
            QMessageBox::Yes | QMessageBox::No, this);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setInformativeText(category);
        confirm.setDetailedText(files.join(QLatin1Char('\n')));
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec() != QMessageBox::Yes || device != device_snapshot_) return;
    }
    std::vector<std::filesystem::path> paths;
    paths.reserve(static_cast<std::size_t>(files.size()));
    for (const auto& file : files) paths.push_back(fs_path(file));
    // A PC title can differ from both its filename and embedded tags. Match
    // names by path because a drag can have a different order than the table.
    QStringList names;
    if (snapshot_ && snapshot_->host_index) {
        QHash<QString, QString> selected;
        for (const int row : selectedModelRows()) {
            const auto* track = tracks_->track(row);
            if (!track || !track->local_path || !track->title) continue;
            auto title = string(*track->title).simplified();
            if (title.isEmpty()) continue;
            const auto& context = kind == ipod::MediaKind::podcast && track->album ? track->album : track->artist;
            if (context && !context->empty() && *context != *track->title)
                title += QStringLiteral(" · ") + string(*context).simplified();
            selected.insert(QDir::fromNativeSeparators(path(*track->local_path)), title);
        }
        for (const auto& file : files) names << selected.value(QDir::fromNativeSeparators(file));
    }
    try {
        transfer_->start(*root, std::move(paths), kind, device->database, std::move(names));
    } catch (const std::exception& error) {
        statusBar()->showMessage(user_error_text(error, english_));
        return;
    }
    beginTransferProgress(path(device->source_path), static_cast<int>(files.size()));
}

QString Window::transferDetail(const TransferProgress& progress) const {
    if (!progress.files) return {};
    if (progress.files == 1) return progress.item_label;
    const auto position = text("%L1 von %L2", "%L1 of %L2")
        .arg(static_cast<qulonglong>(progress.item_number)).arg(static_cast<qulonglong>(progress.files));
    return position + QStringLiteral(" · ") + progress.item_label;
}

void Window::beginTransferProgress(const QString& database, int files) {
    transfer_database_path_ = database;
    progress_->setRange(0, files);
    progress_->setValue(0);
    progress_->show();
    transfer_poll_.start();
    updatePodcastActions();
    updateDeviceActions();
    updatePlaylistActions();
    statusBar()->showMessage(text("Übertragung läuft…", "Transferring…"));
    // The strip appears right away, so the run is visible before the first poll tick.
    showTransferPanel(text("iPod-Übertragung — Vorbereitung", "iPod transfer — preparing"),
                      transferDetail(transfer_->progress()),
                      0, files);
}
void Window::pollTransfer() {
    if (!transfer_) return;
    if (const auto finished = transfer_->take_finished()) {
        transfer_poll_.stop();
        progress_->hide();
        progress_->setRange(0, 0);
        QString detail;
        if (finished->stage == TransferStage::cancelled) {
            showTransferPanel(text("Übertragung abgebrochen", "Transfer cancelled"), {}, 0, 0);
        } else if (finished->stage == TransferStage::failed) {
            detail = string(finished->error);
            showTransferPanel(text("Übertragung fehlgeschlagen", "Transfer failed"),
                              detail, 0, 0);
        } else {
            QStringList changes;
            if (finished->files_done == 1) changes << finished->item_label;
            else if (finished->files_done > 1)
                changes << text("%L1 Dateien übertragen", "%L1 files transferred").arg(finished->files_done);
            if (finished->replaced)
                changes << text("%L1 ersetzt", "%L1 replaced").arg(finished->replaced);
            if (finished->skipped)
                changes << text("%L1 übersprungen", "%L1 skipped").arg(finished->skipped);
            if (finished->files_removed)
                changes << text("%L1 Dateien entfernt", "%L1 files removed").arg(finished->files_removed);
            if (finished->cleanup_failures)
                changes << text("%L1 Dateien blieben auf dem iPod", "%L1 files remain on the iPod").arg(finished->cleanup_failures);
            detail = changes.join(QStringLiteral(" · "));
            const bool unchanged = !finished->files_done && !finished->files_removed && finished->skipped;
            showTransferPanel(unchanged ? text("Übertragung übersprungen", "Transfer skipped")
                                        : text("Übertragung abgeschlossen", "Transfer finished"), detail, 1, 1);
        }
        if (transfer_cancel_) transfer_cancel_->setEnabled(false);
        // The finished strip names the outcome for a moment, then the pages take the
        // space back (the reference's TransferStatus hides itself after its message).
        QTimer::singleShot(6000, this, [this] {
            if (!transfer_->progress().active()) hideTransferPanel();
        });
        statusBar()->showMessage(detail);
        if (finished->stage == TransferStage::done) {
            if ((finished->files_done || finished->files_removed || finished->cleanup_failures) &&
                !transfer_database_path_.isEmpty()) selectDeviceDatabase(transfer_database_path_);
        } else if (finished->stage == TransferStage::failed) {
            QMessageBox::critical(this, text("Übertragung fehlgeschlagen", "Transfer failed"),
                                  string(finished->error));
        }
        updateDeviceActions();
        updatePlaylistActions();
        updatePodcastActions();
        return;
    }
    const auto progress = transfer_->progress();
    if (!progress.active()) return;
    if (progress.stage == TransferStage::duplicate) {
        transfer_poll_.stop();
        showTransferPanel(text("Bereits auf dem iPod", "Already on the iPod"), transferDetail(progress), 0, 0);
        QMessageBox prompt(QMessageBox::Question, text("Bereits auf dem iPod", "Already on the iPod"),
            text("„%1“ ist bereits auf dem iPod.", "“%1” is already on the iPod.").arg(progress.existing_label),
            QMessageBox::NoButton, this);
        prompt.setObjectName("transferDuplicate");
        prompt.setTextFormat(Qt::PlainText);
        prompt.setInformativeText(text("Die Datei durch „%1“ ersetzen? Playlists, Bewertungen und Hörstände bleiben erhalten.",
                                       "Replace the file with “%1”? Playlists, ratings and listening history are retained.")
                                      .arg(progress.item_label));
        auto* overwrite = prompt.addButton(text("Überschreiben", "Overwrite"), QMessageBox::DestructiveRole);
        auto* skip = prompt.addButton(text("Überspringen", "Skip"), QMessageBox::RejectRole);
        prompt.setDefaultButton(skip);
        prompt.setEscapeButton(skip);
        prompt.exec();
        transfer_->resolve_duplicate(prompt.clickedButton() == overwrite);
        transfer_poll_.start();
        return;
    }
    progress_->show();
    progress_->setRange(0, static_cast<int>(progress.files));
    progress_->setValue(static_cast<int>(progress.files_done));
    // The bar follows bytes written to the iPod; preparation has no percent estimate.
    const auto heading = progress.stage == TransferStage::inspecting
                             ? text("iPod-Übertragung — Gerät wird gelesen",
                                    "iPod transfer — reading the device")
                         : progress.stage == TransferStage::probing
                             ? text("iPod-Übertragung — Dateien werden geprüft",
                                    "iPod transfer — probing the files")
                         : progress.stage == TransferStage::staging
                             ? text("Dateien werden vorbereitet…", "Preparing files…")
                         : progress.stage == TransferStage::authoring
                             ? text("Änderungen werden vorbereitet…", "Preparing changes…")
                         : progress.files_done < progress.files
                             ? text("Dateien werden auf den iPod kopiert…", "Copying files to the iPod…")
                             : text("iPod-Datenbank wird aktualisiert…", "Updating the iPod database…");
    const auto detail = transferDetail(progress);
    const bool copying = progress.stage == TransferStage::committing && progress.bytes > 0;
    const int value = copying ? static_cast<int>(1000.0 * progress.bytes_done / progress.bytes) : 0;
    showTransferPanel(heading, detail, value, copying ? 1000 : 0);
}

void Window::showTransferPanel(const QString& heading, const QString& detail, int value,
                               int maximum) {
    if (!transfer_panel_) return;
    if (transfer_heading_) transfer_heading_->setText(heading);
    const bool active = transfer_->progress().active();
    if (transfer_cancel_) transfer_cancel_->setEnabled(active);
    if (transfer_detail_) {
        const int width = transfer_panel_->parentWidget()->width() - 2 * style::design::PAGE_MARGIN;
        transfer_detail_->setText(maximum == 0 && !active ? detail :
            transfer_detail_->fontMetrics().elidedText(detail, Qt::ElideRight, std::max(100, width)));
        transfer_detail_->setAccessibleName(detail);
        transfer_detail_->setToolTip(detail);
        transfer_detail_->setVisible(!detail.isEmpty());
    }
    if (transfer_bar_) {
        transfer_bar_->setRange(0, maximum > 0 ? maximum : 0);
        if (maximum > 0) transfer_bar_->setValue(std::clamp(value, 0, maximum));
    }
    transfer_panel_->show();
}

void Window::hideTransferPanel() {
    if (transfer_panel_) transfer_panel_->hide();
}

// ── podcast catalogue ────────────────────────────────────────────────────
void Window::syncPodcasts() {
    // "Connected" means a mounted iPod, not "the shown snapshot is a device": reading a
    // PC music folder publishes a host index while the device stays attached. Treating
    // the shown snapshot as the connectivity signal made that read look like a
    // disconnection and replaced the open catalogue (the reference keeps the chosen
    // source: podsyncHeader.py offers both rows through the same browser).
    const auto device = deviceRootOf(device_snapshot_);
    const bool connected = device.has_value();
    // A freshly mounted device switches the browser to its own catalogue; a music
    // folder that is read afterwards must not (the PC row keeps the PC catalogue).
    const bool newly_connected = connected && podcast_device_seen_ != device;
    podcast_device_seen_ = device;
    if (podcasts_ && podcasts_->opened()) {
        if (newly_connected) {
            openPodcasts(true);
            return;
        }
        // A disconnected device returns the browser to the PC's subscriptions - but only
        // while the device catalogue is what the browser shows.
        if (!podcast_local_ && !connected) {
            openPodcasts(false);
            return;
        }
        return;
    }
    openPodcasts(connected);
}

QIcon Window::podcastIcon(const PodcastFeed& feed) {
    // podcastTree.py:188-194: the show row carries its artwork, the episodes reuse it
    // (:176). The catalogue caches the picture next to its subscriptions
    // (podcast_artwork.cpp, artwork.py:202-297), and `artwork_path` holds a path
    // relative to that directory; an absolute legacy path is used as it is.
    if (feed.artwork_path.empty()) return {};
    if (const auto cached = podcast_icon_cache_.find(feed.artwork_path);
        cached != podcast_icon_cache_.end())
        return cached->second;
    const auto directory = podcasts_ ? podcasts_->podcast_directory() : std::filesystem::path{};
    const auto file = resolve_podcast_artwork(feed.artwork_path, directory);
    QIcon icon;
    const QPixmap pixmap(file ? path(*file) : QString{});
    if (!pixmap.isNull()) {
        const int side = std::min(pixmap.width(), pixmap.height());
        const auto square = pixmap.copy((pixmap.width() - side) / 2, (pixmap.height() - side) / 2,
                                        side, side);
        icon = style::cover_icon(square.scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    // A missing file must not poison the cache: the next refresh may have cached it.
    if (!icon.isNull()) podcast_icon_cache_.insert({feed.artwork_path, icon});
    return icon;
}

void Window::openPodcasts(bool device_source) {
    if (!podcast_feed_table_ || !podcasts_) return;
    // The device catalogue belongs to the mounted iPod even while a PC music folder is
    // shown: the row's owner decides the source, not the page in front (sidebar.py:1062).
    const auto device = deviceRootOf(device_snapshot_);
    // The right sidebar row belongs to the iPod, the left pane row to the PC
    // (sidebar.py:1062 vs podsyncHeader.py:70). Without a device the device row falls
    // back to the PC catalogue, which is the only one that exists then.
    const bool from_device = device_source && device.has_value();
    // Keep polling until the terminal result (and any remaining queued jobs) has
    // been handled for its original catalogue, even if the worker has just finished.
    if (podcast_poll_.isActive() || podcasts_->progress().active()) {
        if ((!from_device && !podcast_local_) ||
            (from_device && (podcast_local_ || podcast_root_ != *device))) {
            setPodcastStatus(text("Ein Vorgang läuft noch. Bitte gleich erneut versuchen.",
                                  "A task is still running. Please try again shortly."));
        }
        return;
    }
    // The catalogue follows the open source. A device keeps its own file; without
    // one the PC's own subscriptions are used (podcasts/local_store.py), so
    // subscribing works without an iPod - the reference's PC podcasts behave the
    // same way (gui/widgets/localPodcastBrowser.py).
    if (!from_device) {
        const auto library = localLibraryDirectory();
        if (podcast_local_ && podcasts_->opened()) return;
        podcast_poll_.stop();
        podcast_refresh_run_ = PodcastRefresh::none;
        podcast_progress_->hide();
        podcast_root_.clear();
        std::string error;
        // The cache key is the relative artwork path, which means a file of another
        // catalogue: switching source re-reads the pictures.
        podcast_icon_cache_.clear();
        podcast_local_ = true;
        if (!podcasts_->open_local(library, error)) {
            setPodcastStatus(text("Die Abo-Datei konnte nicht gelesen werden: ",
                                  "The subscription file could not be read: ") +
                             QString::fromUtf8(error.c_str()));
            refreshPodcastViews();
            updatePodcastMode();
            return;
        }
        if (podcasts_->feed_count() == 0) {
            setPodcastStatus(text("Noch keine Abos. Über „Abo hinzufügen…“ beginnt eines.",
                                  "No subscriptions yet. Start one with \"Add subscription…\"."));
        } else {
            setPodcastStatus(QString{});
        }
        refreshPodcastViews();
        updatePodcastMode();
        updateDeviceActions(); // "Auf diesem PC -> Podcasts" follows the catalogue
        return;
    }
    if (device && podcast_root_ == *device && podcasts_->opened() && !podcast_local_) {
        // Already the device's catalogue: refill it from the database that belongs to it,
        // so the shows the device carries without a subscription still appear (§94).
        if (reconcilePodcasts()) refreshPodcastViews();
        updatePodcastMode();
        return;
    }
    podcast_poll_.stop();
    podcast_progress_->hide();
    podcast_root_ = *device;
    podcast_local_ = false;
    std::string error;
    podcast_icon_cache_.clear();
    if (!podcasts_->open(*device, error, local_podcast_directory(localLibraryDirectory()) / "downloads")) {
        // A malformed subscription file is reported, never replaced.
        setPodcastStatus(text("Die Abo-Datei konnte nicht gelesen werden: ",
                                      "The subscription file could not be read: ") +
                                 QString::fromUtf8(error.c_str()));
    } else if (podcasts_->feed_count() == 0) {
        setPodcastStatus(text("Noch keine Abos. Über „Abo hinzufügen…“ beginnt eines.",
                                      "No subscriptions yet. Start one with \"Add subscription…\"."));
    } else {
        setPodcastStatus(QString{});
    }
    reconcilePodcasts();
    refreshPodcastViews();
    updatePodcastEmptyState();
    updatePodcastMode();
    // The catalogue is open now, so the device's own shows can be folded in: the reconcile
    // needs the open catalogue, and without this call the page listed only the
    // subscription file until the next heading refresh (§94).
    // The dock is the data host, not a surface: it stays hidden. The reference has one
    // podcast browser and it is the page.
}

void Window::setPodcastStatus(const QString& message) {
    // One text for both surfaces: the dock (only visible on request) and the page,
    // which is the surface the reference shows (podcastBrowser._set_status).
    // Wrapped like the hint, so nothing clips: the fit test forbids cut-off text.
    if (podcast_status_) { podcast_status_->setText(message); podcast_status_->setToolTip(QString{}); podcast_status_->setVisible(!message.isEmpty()); }
    if (auto* label = findChild<QLabel*>(QStringLiteral("podcastPageStatus"))) {
        label->setText(message);
        label->setToolTip(QString{});
        label->setVisible(!message.isEmpty());
    }
}

void Window::placeFeedPoll() {
    auto* button = podcast_pane_refresh_;
    if (!button) return;
    // The poll re-reads subscriptions from their feed addresses. The device page lists
    // what the device holds - its subscriptions and the shows it merely carries - so
    // there is nothing to poll there; the button belongs to the PC catalogue's
    // subscription list.
    if (!podcast_local_) {
        if (feed_poll_row_) feed_poll_row_->hide();
        button->hide();
        return;
    }
    auto* target = podcast_pane_layout_;
    if (!target) return;
    if (!feed_poll_row_) {
        // A row of its own below the subscription list (the list keeps the layout's
        // stretch, so this row ends up at the pane's bottom): the stretches keep the
        // button at its natural width and centred, where a bare widget in the vertical
        // layout stretched over the whole pane.
        feed_poll_row_ = new QWidget;
        feed_poll_row_->setObjectName(QStringLiteral("feedPollRow"));
        auto* row = new QHBoxLayout(feed_poll_row_);
        row->setContentsMargins(0, 6, 0, 2);
        row->setSpacing(0);
        row->addStretch(1);
        row->addWidget(button);
        row->addStretch(1);
        // A vertical Fixed policy keeps the row at its hint; an explicit maximum
        // clipped the button, because sizeHint ignores the sheet's padding.
        feed_poll_row_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        target->addWidget(feed_poll_row_);
    }
    feed_poll_row_->show();
    button->show();
}

void Window::showFeedPollProgress(std::int64_t done, std::int64_t total) {
    auto* button = dynamic_cast<FeedPollButton*>(podcast_pane_refresh_);
    if (!button) return;
    const int per_mille = total > 0 ? static_cast<int>(done * 1000 / total) : 0;
    button->setProgress(per_mille);
    const auto seconds = podcast_refresh_started_ > 0
                             ? (QDateTime::currentMSecsSinceEpoch() - podcast_refresh_started_) / 1000
                             : 0;
    button->setText(text("Aktualisiere… %1/%2 · %3 s", "Refreshing… %1/%2 · %3 s")
                        .arg(static_cast<qlonglong>(done))
                        .arg(static_cast<qlonglong>(total))
                        .arg(seconds));
}

void Window::resetFeedPollProgress() {
    if (auto* button = dynamic_cast<FeedPollButton*>(podcast_pane_refresh_))
        button->setProgress(-1);
    if (podcast_pane_refresh_)
        podcast_pane_refresh_->setText(text("Aktualisieren", "Refresh"));
    podcast_refresh_started_ = 0;
}

void Window::updatePodcastMode() {
    if (podcast_tree_view_) podcast_tree_view_->setSelectionMode(podcast_local_
        ? QAbstractItemView::ExtendedSelection : QAbstractItemView::SingleSelection);
    // The page names the catalogue it shows: the open device, or this PC
    // (podsyncHeader.py offers both paths through the same sidebar category).
    auto* hint = findChild<QLabel*>(QStringLiteral("podcastPageHint"));
    if (!hint) return;
    const auto hint_text = podcast_local_
                       ? text("PC-Abos - ohne Geraet. Neu: unter \"library/podcasts\".",
                              "PC subscriptions - no device needed. New: under \"library/podcasts\".")
                       : text("Abos des Geraets - Auswahl gilt auch fuer die Geraeteansicht.",
                              "Device subscriptions - selection drives the device view.");
    hint->setText(hint_text);
    hint->setToolTip(QString{}); // short enough for one line, nothing clips
    placeFeedPoll();
    if (podcast_filter_) {
        const QSignalBlocker block(podcast_filter_);
        podcast_filter_->setText(podcast_searches_[podcast_local_ ? 0 : 1]);
        if (podcast_tree_) podcast_tree_->search(podcast_filter_->text());
    }
    if (podcast_tree_) {
        // The device holds a finite number of episodes: the page lists them all at once,
        // so neither "Mehr laden" nor "alle Folgen laden" has anything left to fetch. The
        // PC catalogue keeps the reference's newest-50 page with both steps
        // (localPodcastBrowser.py).
        podcast_tree_->episodeLimit(podcast_local_ ? kPodcastPageEpisodes : 0);
        // A source switch repaints the decoration column with the active catalogue's covers.
        if (podcast_tree_->rowCount() > 0)
            emit podcast_tree_->dataChanged(podcast_tree_->index(0, 0),
                                            podcast_tree_->index(podcast_tree_->rowCount() - 1, 0),
                                            {Qt::DecorationRole});
    }
    if (podcast_tree_view_) podcast_tree_view_->viewport()->update();
    // The sidebar's subscribe button and the presentation controls are for PC podcasts.
    if (auto* sub = findChild<QPushButton*>(QStringLiteral("podcastPageSubscribe")))
        sub->setVisible(podcast_local_);
    for (const char* name : {"podcastModeShows", "podcastModeLatest", "podcastModeLoaded"})
        if (auto* pill = findChild<QWidget*>(QString::fromLatin1(name)))
            pill->setVisible(podcast_local_);
    // The page size changed with the mode, so the "Mehr laden"/"Alle Folgen laden" row has
    // to follow right away: the limit alone does not hide the buttons (§95).
    syncPodcastPageMode();
}

int Window::podcastSelectedFeedRow() const {
    if (podcast_feed_table_) {
        const auto current = podcast_feed_table_->currentIndex().row();
        if (current >= 0) return current;
    }
    // A page switch or a model reset can drop the view's current row; the remembered show
    // keeps the browser's selection like the reference's `_selected_feed`.
    if (podcast_selected_row_ >= 0) return podcast_selected_row_;
    return podcast_feeds_ && podcast_feeds_->rowCount() > 0 ? 0 : -1;
}

void Window::applyPodcastFeedSelection(int feed_row) {
    if (feed_row >= 0) podcast_selected_row_ = feed_row;
    const auto* feed = podcast_feeds_->feed(feed_row);
    podcast_episodes_->replace(feed ? feed->episodes : std::vector<PodcastEpisode>{});
    if (feed_row >= 0 && podcast_episode_filter_->rowCount() > 0 &&
        !podcast_episode_table_->currentIndex().isValid())
        podcast_episode_table_->setCurrentIndex(podcast_episode_filter_->index(0, 0));
}

void Window::updatePodcastActions() {
    if (cancel_) cancel_->setEnabled(busy_ || podcast_refresh_run_ != PodcastRefresh::none || podcast_download_running_);
    const auto row = podcast_feed_table_ ? podcast_feed_table_->currentIndex().row() : -1;
    const bool opened = podcasts_ && podcasts_->opened();
    const bool active = podcasts_ && podcasts_->progress().active();
    const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(row) : nullptr;
    const bool has_feed = feed != nullptr;
    const bool has_episode = podcast_episode_table_ && podcast_episode_table_->currentIndex().row() >= 0;
    podcast_subscribe_->setEnabled(opened && !active);
    podcast_subscribe_button_->setEnabled(opened && !active);
    if (auto* page_button = findChild<QPushButton*>(QStringLiteral("podcastPageSubscribe")))
        page_button->setEnabled(opened && !active);
    if (podcast_pane_refresh_) podcast_pane_refresh_->setEnabled(opened && !active);
    const bool can_refresh = opened && !active && feed && feed->has_subscription();
    podcast_refresh_->setEnabled(opened && !active);
    podcast_refresh_button_->setEnabled(can_refresh);
    const bool can_remove = opened && has_feed && !active && !podcast_poll_.isActive() &&
                            (!podcast_local_ || !transfer_->progress().active());
    podcast_remove_->setText(feed && !feed->subscribed ? text("Aus Mediathek entfernen…", "Remove from Library…")
                                                       : text("Podcast-Abo beenden…", "Unsubscribe from podcast…"));
    podcast_remove_->setEnabled(can_remove);
    podcast_remove_button_->setEnabled(can_remove);
    podcast_settings_button_->setEnabled(opened && has_feed && !active);
    const bool can_apply = opened && has_feed && !active && !transfer_->progress().active() &&
                           snapshot_ && snapshot_->database && !snapshot_->host_index;
    podcast_apply_->setEnabled(can_apply);
    podcast_apply_button_->setEnabled(can_apply);
    const bool can_download = feed && feed->subscribed && has_episode && canQueuePodcastDownloads();
    podcast_download_->setEnabled(can_download);
    podcast_download_button_->setEnabled(can_download);
    // The downloads list and its folder only need an open catalogue (podsyncHeader.py:196-197).
    if (podcast_downloads_) podcast_downloads_->setEnabled(opened && !active);
    if (podcast_folder_) podcast_folder_->setEnabled(opened && !active);
    podcast_send_->setEnabled(opened && has_feed && has_episode && !active &&
                              !transfer_->progress().active());
    podcast_send_button_->setEnabled(opened && has_feed && has_episode && !active &&
                                     !transfer_->progress().active());
    // The page's empty state offers the same two entries; they follow the catalogue
    // like the toolbar button does.
    if (podcast_empty_restore_) podcast_empty_restore_->setEnabled(opened && !active);
    if (podcast_unplayed_) podcast_unplayed_->setEnabled(opened);
    if (podcast_series_) podcast_series_->setEnabled(opened);
    if (podcast_latest_) podcast_latest_->setEnabled(opened);
    if (podcast_loaded_) podcast_loaded_->setEnabled(opened);
}

void Window::restorePodcastTreeExpansion(const std::set<int>& feed_rows) {
    if (!podcast_tree_view_ || !podcast_tree_) return;
    for (const auto row : feed_rows) {
        const auto index = podcast_tree_->indexForFeed(row);
        if (index.isValid()) podcast_tree_view_->expand(index);
    }
}

void Window::setPodcastPresentation(PodcastPresentation mode) {
    if (!podcast_tree_) return;
    const bool card = mode != PodcastPresentation::shows;
    if (podcast_tree_view_) {
        static_cast<PodcastRowDelegate*>(podcast_tree_view_->itemDelegate())->latest_list =
            mode == PodcastPresentation::latest;
        // Qt measures ResizeToContents columns synchronously on model reset.
        // Hide them while the small grouped view is still active, before
        // exposing thousands of cards with their own date and duration.
        if (card && !podcast_tree_view_->isHeaderHidden()) {
            podcast_tree_view_->setHeaderHidden(true);
            for (int column = 1; column < 4; ++column)
                podcast_tree_view_->setColumnHidden(column, true);
        }
    }
    podcast_tree_->presentation(mode);
    // The two page buttons and the View entries are the same switch.
    if (podcast_mode_shows_) {
        QSignalBlocker block(podcast_mode_shows_);
        podcast_mode_shows_->setChecked(mode == PodcastPresentation::shows);
    }
    if (podcast_mode_latest_) {
        QSignalBlocker block(podcast_mode_latest_);
        podcast_mode_latest_->setChecked(mode == PodcastPresentation::latest);
    }
    if (podcast_mode_loaded_) {
        QSignalBlocker block(podcast_mode_loaded_);
        podcast_mode_loaded_->setChecked(mode == PodcastPresentation::loaded);
    }
    if (podcast_loaded_ && !podcast_loaded_->isChecked() &&
        mode == PodcastPresentation::loaded) {
        QSignalBlocker block(podcast_loaded_);
        podcast_loaded_->setChecked(true);
    }
    if (mode == PodcastPresentation::shows && podcast_series_ && !podcast_series_->isChecked()) {
        QSignalBlocker block(podcast_series_);
        podcast_series_->setChecked(true);
    }
    if (mode == PodcastPresentation::latest && podcast_latest_ && !podcast_latest_->isChecked()) {
        QSignalBlocker block(podcast_latest_);
        podcast_latest_->setChecked(true);
    }
    if (!podcast_tree_view_) return;
    if (!card && podcast_tree_view_->isHeaderHidden()) {
        podcast_tree_view_->setHeaderHidden(false);
        for (int column = 1; column < 4; ++column)
            podcast_tree_view_->setColumnHidden(column, false);
    }
    // "Neueste Podcasts" owns the range box; the flat lists have no episode page.
    if (podcast_latest_range_) podcast_latest_range_->setVisible(mode == PodcastPresentation::latest);
    syncPodcastPageMode();
}

void Window::leavePodcastUnplayedView() {
    if (!podcast_unplayed_ || !podcast_unplayed_->isChecked()) return;
    QSignalBlocker block(podcast_unplayed_);
    podcast_unplayed_->setChecked(false);
    if (podcast_episode_filter_) podcast_episode_filter_->unplayedOnly(false);
    if (podcast_tree_) podcast_tree_->unplayedOnly(false);
}

void Window::showPodcastSeries() {
    leavePodcastUnplayedView();
    if (podcast_episode_filter_) podcast_episode_filter_->sort(-1);
    setPodcastPresentation(PodcastPresentation::shows);
}

void Window::showPodcastLatest() {
    leavePodcastUnplayedView();
    // The proxy sorts the publication timestamp, independent of localized text.
    if (podcast_episode_filter_) podcast_episode_filter_->sort(1, Qt::DescendingOrder);
    setPodcastPresentation(PodcastPresentation::latest);
}

void Window::showPodcastLoaded() {
    leavePodcastUnplayedView();
    // Same order as the newest list: the most recently published download first.
    if (podcast_episode_filter_) podcast_episode_filter_->sort(1, Qt::DescendingOrder);
    setPodcastPresentation(PodcastPresentation::loaded);
}

void Window::syncPodcastPageMode() {
    if (!podcast_tree_ || !podcast_tree_view_) return;
    updatePodcastLayout();
    const auto mode = podcast_tree_->presentation();
    const bool shows = mode == PodcastPresentation::shows;
    const auto pick = shows && podcast_local_ ? podcast_show_row_ : -1;
    auto* delegate = static_cast<PodcastRowDelegate*>(podcast_tree_view_->itemDelegate());
    delegate->single_series = pick >= 0;
    podcast_tree_->showOnly(pick);
    const auto root = podcast_tree_->indexForFeed(pick);
    if (root.isValid() && podcast_tree_->fetchedCount(pick) == 0)
        podcast_tree_->fetchEpisodePage(pick);
    if (podcast_tree_view_->rootIndex() != root)
        podcast_tree_view_->setRootIndex(root);
    podcast_tree_view_->setRootIsDecorated(shows);
    if (auto* title = findChild<QLabel*>(QStringLiteral("podcastPageTitle"))) {
        const auto* feed = podcast_tree_->feed(pick);
        const auto label = feed && !feed->title.empty() ? QString::fromStdString(feed->title)
                                                       : podcast_page_title(mode, english_);
        title->setText(label);
        title->setToolTip(feed ? label : QString{});
        auto* cover = findChild<QLabel*>("podcastSeriesCover");
        auto* byline = findChild<QLabel*>("podcastSeriesByline");
        cover->setVisible(feed != nullptr);
        byline->setVisible(feed && (!feed->author.empty() || !feed->subscribed));
        if (feed) {
            refresh_series_cover(cover, library_podcast_shows_);
            byline->setText(feed->subscribed ? QString::fromStdString(feed->author)
                                              : text("Abo beendet", "Unsubscribed"));
            byline->setToolTip(byline->text());
        }
    }
    updatePodcastEpisodeButtons();
    updatePodcastEmptyState();
}

void Window::updatePodcastLayout() {
    if (!podcast_tree_ || !podcast_library_back_) return;
    const bool latest = podcast_tree_->presentation() == PodcastPresentation::latest;
    library_pane_stack_->parentWidget()->setVisible(currentPage() != kPagePodcasts || !latest);
    podcast_library_back_->setVisible(latest);
    if (auto* bar = findChild<QWidget*>("podcastModeRow")) bar->setVisible(podcast_local_ && !latest);
}

void Window::updatePodcastEpisodeButtons() {
    if (!podcast_more_ || !podcast_all_ || !podcast_tree_) return;
    const bool shows = podcast_tree_->presentation() == PodcastPresentation::shows;
    const auto row = shows ? podcast_show_row_ : -1;
    // The reference's show list is paged: both entries only exist while a page size is
    // set and rows are left. The device page lists every episode it holds (limit 0), so
    // it never offers them.
    const bool paged = podcast_tree_->episodeLimit() > 0;
    const bool more = paged && row >= 0 &&
                      podcast_tree_->fetchedCount(row) < podcast_tree_->visibleCount(row);
    podcast_more_->setVisible(more);
    podcast_all_->setVisible(more);
    if (podcast_episode_row_) podcast_episode_row_->setVisible(more);
}

void Window::applyPodcastLatestRange() {
    if (!podcast_latest_range_ || !podcast_tree_) return;
    auto days = podcast_latest_range_->currentData().toInt();
    if (days < 0) {
        // The "…" entry asks for a number of days (the reference's custom range).
        bool accepted = false;
        days = QInputDialog::getInt(this, text("Neueste Podcasts", "Latest podcasts"),
                                    text("Tage:", "Days:"), 30, 1, 3650, 1, &accepted);
        if (!accepted) {
            const QSignalBlocker block(podcast_latest_range_);
            const int previous = podcast_tree_->latestDays();
            const int index = podcast_latest_range_->findData(previous);
            podcast_latest_range_->setCurrentIndex(index >= 0 ? index : podcast_latest_range_->count() - 1);
            return;
        } else {
            podcast_latest_custom_days_ = days;
            podcast_latest_range_->setItemText(
                podcast_latest_range_->count() - 1,
                text("%1 Tage", "%1 days").arg(QString::number(days)));
        }
    }
    podcast_tree_->latestDays(days);
    if (podcast_tree_view_) podcast_tree_view_->doItemsLayout();
    updatePodcastEmptyState();
}

void Window::selectPodcastShow(int row) {
    const auto count = podcast_feeds_ ? podcast_feeds_->rowCount() : 0;
    podcast_show_row_ = row >= 0 && row < count ? row : -1;
    // The pane pick also drives the action surface (the dock's two tables), so
    // download/send/remove keep working from the list.
    if (podcast_show_row_ >= 0 && podcast_feed_table_ && podcast_feeds_) {
        if (podcast_feed_table_->currentIndex().row() != podcast_show_row_) {
            QSignalBlocker block(podcast_feed_table_->selectionModel());
            podcast_feed_table_->setCurrentIndex(podcast_feeds_->index(podcast_show_row_, 0));
            applyPodcastFeedSelection(podcast_show_row_);
        }
        updatePodcastActions();
        updatePodcastFeedSettings();
    }
    if (!podcast_tree_) return;
    // A pick leaves the flat lists: the reference then shows that one show.
    if (podcast_tree_->presentation() != PodcastPresentation::shows) {
        showPodcastSeries();
        return;
    }
    syncPodcastPageMode();
}

void Window::refreshPodcastShowList() {
    if (!library_podcast_shows_ || !podcast_feeds_) return;
    const auto previous = podcast_show_row_;
    {
        QSignalBlocker block(library_podcast_shows_);
        // A catalogue rebuild replaces every item; without this the list repaints once per
        // inserted item while a refresh runs.
        library_podcast_shows_->setUpdatesEnabled(false);
        library_podcast_shows_->clear();
        for (int row = 0; row < podcast_feeds_->rowCount(); ++row) {
            const auto& feed = *podcast_feeds_->feed(row);
            const auto title = feed.title.empty() ? QString::fromStdString(feed.feed_url)
                                                  : QString::fromStdString(feed.title);
            auto* item = new QListWidgetItem(title, library_podcast_shows_);
            const auto icon = podcastIcon(feed);
            if (!icon.isNull()) item->setIcon(icon);
            const auto author = QString::fromStdString(feed.author);
            const auto detail = feed.subscribed ? author : text("Abo beendet", "Unsubscribed");
            const auto count_text = feed.episodes.size() == 1
                ? text("1 Folge", "1 episode")
                : text("%1 Folgen", "%1 episodes").arg(feed.episodes.size());
            item->setData(LibraryPodcastDelegate::MetadataRole,
                          detail.isEmpty() ? count_text : count_text + QStringLiteral(" · ") + detail);
            // The row elides long texts, so the tooltip carries the full title, author and count.
            item->setToolTip(title + QLatin1Char('\n') + detail + QLatin1Char('\n') + count_text);
        }
        const auto count = library_podcast_shows_->count();
        const auto pick = previous >= 0 && previous < count ? previous : (count > 0 ? 0 : -1);
        if (pick >= 0) library_podcast_shows_->setCurrentRow(pick);
        podcast_show_row_ = pick;
        library_podcast_shows_->setUpdatesEnabled(true);
    }
}

void Window::showPodcastPane() {
    if (!library_pane_stack_) return;
    library_pane_stack_->setCurrentIndex(1);
}

void Window::showLibraryCategoriesPane() {
    if (library_pane_stack_) library_pane_stack_->setCurrentIndex(0);
}

void Window::selectPodcastTreeRow(const QModelIndex& index) {
    if (!index.isValid() || !podcast_tree_ || !podcast_feed_table_ || !podcast_feeds_) return;
    const auto place = podcast_tree_->location(index);
    if (place.feed < 0 || place.feed >= podcast_feeds_->rowCount()) return;
    // The dock is the action surface, so a tree pick moves its two selections.
    // The signals stay blocked: the rebuild below is this handler's own work.
    if (podcast_feed_table_->currentIndex().row() != place.feed) {
        {
            QSignalBlocker block(podcast_feed_table_->selectionModel());
            podcast_feed_table_->setCurrentIndex(podcast_feeds_->index(place.feed, 0));
        }
        applyPodcastFeedSelection(place.feed);
    }
    if (place.episode >= 0 && podcast_episode_filter_ && podcast_episode_table_) {
        // The dock lists one show's episodes and its filter may hide some of
        // them, so the catalogue row has to be mapped to the visible one.
        for (int row = 0; row < podcast_episode_filter_->rowCount(); ++row) {
            const auto visible = podcast_episode_filter_->index(row, 0);
            if (podcast_episode_filter_->mapToSource(visible).row() != place.episode) continue;
            QSignalBlocker block(podcast_episode_table_->selectionModel());
            podcast_episode_table_->setCurrentIndex(visible);
            break;
        }
    }
    updatePodcastActions();
}

QWidget* Window::createPodcastEmptyState(QWidget* parent) {
    // The empty page offers importing subscriptions from OPML or iTunes XML.
    auto* panel = new QWidget(parent);
    panel->setObjectName(QStringLiteral("podcastEmpty"));
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(8);
    layout->addStretch(1);
    auto* title = new QLabel(panel);
    title->setObjectName(QStringLiteral("podcastEmptyTitle"));
    title->setTextFormat(Qt::PlainText);
    title->setAlignment(Qt::AlignHCenter);
    layout->addWidget(title);
    podcast_empty_restore_ = new QPushButton(panel);
    podcast_empty_restore_->setObjectName(QStringLiteral("podcastEmptyRestore"));
    connect(podcast_empty_restore_, &QPushButton::clicked, this,
            &Window::importPodcastSubscriptions);
    layout->addWidget(podcast_empty_restore_, 0, Qt::AlignHCenter);
    layout->addStretch(1);
    return panel;
}

void Window::updatePodcastEmptyState() {
    // The empty state replaces the tree when there are no visible episodes.
    if (!podcast_empty_ || !podcast_tree_view_) return;
    const bool no_feeds = !podcast_feeds_ || podcast_feeds_->rowCount() == 0;
    const bool no_rows = podcast_tree_ && podcast_tree_->rowCount(podcast_tree_view_->rootIndex()) == 0;
    const bool empty = no_feeds || no_rows;
    if (auto* title = findChild<QLabel*>(QStringLiteral("podcastEmptyTitle"))) {
        title->setText(no_feeds ? text("Noch keine Podcast-Abos", "No podcast subscriptions yet")
                                : text("Keine Folgen gefunden", "No episodes found"));
    }
    if (podcast_empty_restore_) podcast_empty_restore_->setVisible(no_feeds && podcast_local_);
    podcast_empty_->setVisible(empty);
    podcast_tree_view_->setVisible(!empty);
}

void Window::refreshPodcastViews(bool library_files_changed) {
    if (!podcast_feeds_ || !podcast_episodes_) return;
    // A refresh must not collapse the grouped tree (PodcastTree.set_rows:94).
    std::set<int> expanded;
    if (podcast_tree_ && podcast_tree_view_)
        for (int row = 0; row < podcast_tree_->rowCount(); ++row) {
            const auto index = podcast_tree_->index(row, 0);
            if (index.isValid() && podcast_tree_view_->isExpanded(index)) expanded.insert(podcast_tree_->location(index).feed);
        }
    auto selected = podcast_feed_table_->currentIndex().row();
    if (selected < 0) selected = podcastSelectedFeedRow();
    // The catalogue's vector carries every episode description (the reference's file
    // does the same): one copy into the feed model, one move into the tree, and the
    // episode rows are taken from the same vector instead of asking the catalogue again.
    auto feeds = podcasts_ ? podcasts_->feeds() : std::vector<PodcastFeed>{};
    const auto root = podcasts_ ? podcasts_->root() : std::filesystem::path{};
    const auto identity = [](const PodcastFeed& feed) {
        return std::pair{feed.device_only, feed.device_only ? feed.title : feed.feed_url};
    };
    std::map<std::pair<bool, std::string>, int> new_rows;
    for (int i = 0; i < static_cast<int>(feeds.size()); ++i) new_rows.emplace(identity(feeds[i]), i);
    const auto remap = [&](int old_row) {
        const auto* old = podcast_feeds_->feed(old_row);
        if (!old || root != displayed_podcast_root_) return -1;
        const auto found = new_rows.find(identity(*old));
        return found == new_rows.end() ? -1 : found->second;
    };
    const int first = feeds.empty() ? -1 : 0;
    auto row = remap(selected);
    if (row < 0) row = first;
    podcast_show_row_ = remap(podcast_show_row_);
    if (podcast_show_row_ < 0) podcast_show_row_ = first;
    std::set<int> expanded_now;
    for (int old : expanded) if (const auto next = remap(old); next >= 0) expanded_now.insert(next);
    if (displayed_podcast_root_ != root) {
        failed_downloads_.clear();
        clearPodcastQueue();
        podcast_change_running_ = false;
    } else {
        std::erase_if(failed_downloads_, [&](const auto& entry) {
            const auto row = new_rows.find({false, entry.first});
            return row == new_rows.end() || !feeds[row->second].subscribed;
        });
    }
    retry_downloads_->setVisible(!failed_downloads_.empty());
    displayed_podcast_root_ = root;
    podcast_feeds_->replace(feeds);
    {
        QSignalBlocker block(podcast_feed_table_->selectionModel());
        if (row >= 0) podcast_feed_table_->setCurrentIndex(podcast_feeds_->index(row, 0));
        else podcast_feed_table_->clearSelection();
    }
    applyPodcastFeedSelection(row);
    // The tree reads the whole catalogue, the dock's episode table one show.
    if (podcast_tree_) {
        podcast_tree_->replace(std::move(feeds));
        if (podcast_refresh_run_ != PodcastRefresh::none && !deferred_downloads_.empty())
            for (const auto& pending : resolvePodcastDownloads(deferred_downloads_))
                podcast_tree_->setTransferProgress(pending.feed, pending.episode, -3);
        restorePodcastTreeExpansion(expanded_now);
    }
    updatePodcastActions();
    // The settings strip follows the current show (podsyncHeader.py:249).
    updatePodcastFeedSettings();
    // The pane's subscription list follows the catalogue; the pick survives a refresh.
    refreshPodcastShowList();
    syncPodcastPageMode();
    // Downloads and removals can finish while the PC playlist page is open.
    // Republish the file inventory once at the end of the catalogue task.
    if (library_files_changed && podcast_local_ && !busy_ && currentPage() == kPageLibrary &&
        library_category_ == kPlaylistCategoryRow) {
        openLibraryCategory(kPlaylistCategoryRow);
    }
}


void Window::pollPodcasts() {
    if (!podcasts_) return;
    if (const auto finished = podcasts_->take_finished()) {
        podcast_poll_.stop();
        // The run is over: the button returns to its normal label and no fill.
        resetFeedPollProgress();
        podcast_progress_->hide();
        podcast_progress_->setRange(0, 0);
        const auto refresh_run = std::exchange(podcast_refresh_run_, PodcastRefresh::none);
        QString message;
        if (finished->task == PodcastTask::failed && finished->error == "Abgebrochen") {
            message = text("Abgebrochen.", "Cancelled.");
        } else if (finished->task == PodcastTask::failed) {
            message = QString::fromUtf8(finished->error.c_str());
            last_error_ = message;
        } else if (refresh_run == PodcastRefresh::all) {
            // "Refreshed {v0} feed{v1}" and, with failures, "Refreshed {v0}; {v1}
            // feed{v2} could not update" (podcastBrowser.py:2644-2666); refresh_all()
            // reports "<refreshed>/<total>".
            const auto reported = QString::fromStdString(finished->message);
            const int refreshed = reported.section(QLatin1Char('/'), 0, 0).toInt();
            const int total = reported.section(QLatin1Char('/'), 1, 1).toInt();
            const int failed = total - refreshed;
            message = text("Aktualisiert: ", "Refreshed: ") + QString::number(refreshed) +
                      (refreshed == 1 ? text(" Feed", " feed") : text(" Feeds", " feeds"));
            if (failed > 0)
                message += QStringLiteral("; ") + QString::number(failed) +
                           (failed == 1 ? text(" Feed konnte nicht aktualisiert werden",
                                               " feed could not be updated")
                                        : text(" Feeds konnten nicht aktualisiert werden",
                                               " feeds could not be updated"));
            // "Podcasts could not refresh" (:2674).
            if (refreshed == 0)
                message = text("Podcasts konnten nicht aktualisiert werden",
                               "Podcasts could not refresh");
        } else if (podcast_change_running_) {
            // "Download entfernt." / "Als gespielt markiert." come from the chain's step;
            // the catalogue reports no title for those tasks.
            message = podcast_change_message_;
        } else {
            message = text("Fertig: ", "Finished: ") + QString::fromStdString(finished->message);
        }
        setPodcastStatus(message);
        statusBar()->showMessage(message);
        // The chains below start their next task; the lists are rebuilt once when the
        // chain ends, not after every step (a rebuild copies the whole catalogue).
        // The import chain of "Podcast-Abos importieren…" continues after this run; a
        // failed feed does not abort the others (subscriptionImport.py:66-140 reports
        // one status per row for the same reason). Counted here, because only the
        // finished task says whether the subscription worked.
        if (podcast_import_running_) {
            if (finished->task == PodcastTask::failed) ++podcast_import_failed_;
            else ++podcast_import_added_;
            podcast_import_running_ = false;
            startNextPodcastImport();
            return;
        }
        if (podcast_download_running_) {
            download_completed_ += finished->completed;
            for (const auto& row : finished->failures) {
                const auto* feed = podcast_feeds_->feed(row.feed);
                if (!feed || row.episode < 0 || row.episode >= static_cast<int>(feed->episodes.size())) continue;
                const auto& ep = feed->episodes[row.episode];
                failed_downloads_.emplace(feed->feed_url, podcast_episode_id(ep));
            }
            // A click can arrive after the worker sealed its queue but before
            // this timer collected the result. Keep those rows in the same run.
            if (!download_cancelling_ && !finished->cancelled &&
                download_submitted_ < static_cast<int>(download_rows_.size())) {
                if (const auto directory = podcastDirectory()) {
                    download_offset_ = download_submitted_;
                    download_submitted_ = static_cast<int>(download_rows_.size());
                    podcasts_->download_many({download_rows_.begin() + download_offset_, download_rows_.end()}, *directory);
                    podcast_progress_->show();
                    podcast_poll_.start();
                    updatePodcastQueue(podcasts_->progress());
                    return;
                }
            }
            auto summary = text("%1 von %2 Folgen geladen.", "Downloaded %1 of %2 episodes.")
                               .arg(download_completed_).arg(download_rows_.size());
            clearPodcastQueue();
            refreshPodcastViews(true);
            if (finished->task == PodcastTask::failed) summary += " " + message;
            setPodcastStatus(summary);
            statusBar()->showMessage(summary, 8000);
            retry_downloads_->setVisible(!failed_downloads_.empty());
            return;
        }
        if (podcast_change_running_) {
            podcast_change_running_ = false;
            refreshPodcastViews(true);
            refreshPodcastDownloads();
            return;
        }
        // One list rebuild for the run: the template calls _refresh_feed_list() after
        // its single worker finished (podcastBrowser.py:2651).
        refreshPodcastViews();
        if (refresh_run != PodcastRefresh::none && !deferred_downloads_.empty()) {
            // Only now is the catalogue idle and the UI showing its final feed order.
            // A failed refresh leaves the previous, still usable catalogue in place.
            const auto requested = deferred_downloads_.size();
            auto rows = resolvePodcastDownloads(deferred_downloads_);
            clearPodcastQueue();
            const auto skipped = requested - rows.size();
            if (!rows.empty()) downloadPodcastRows(std::move(rows));
            if (skipped) {
                const auto notice = text("Nicht mehr verfügbare Folgen übersprungen: %1",
                                         "Unavailable episodes skipped: %1").arg(skipped);
                statusBar()->showMessage(notice, 8000);
                if (!podcast_download_running_) setPodcastStatus(notice);
            }
        }
        return;
    }
    const auto progress = podcasts_->progress();
    if (!progress.active()) return;
    podcast_progress_->show();
    if (podcast_download_running_) {
        updatePodcastQueue(progress);
    } else if (progress.task == PodcastTask::saving) {
        podcast_progress_->setRange(0, 0);
        setPodcastStatus(text("Podcasts werden gespeichert…", "Saving podcasts…"));
    } else {
        podcast_progress_->setRange(0, 0);
        // A running "refresh all" keeps its own status ("Refreshing {v0} feeds…",
        // podcastBrowser.py:2600); the 120 ms poll must not overwrite it per feed - it
        // feeds the button's progress bar instead, which names the share and the time.
        if (podcast_refresh_run_ == PodcastRefresh::all) {
            if (progress.total > 0) showFeedPollProgress(progress.received, progress.total);
        } else
            setPodcastStatus(text("Feed wird geladen…", "Loading the feed…"));
    }
}

std::filesystem::path Window::localLibraryDirectory() const {
    // settings_paths.default_data_dir() + "/library": the portable data directory
    // wins, otherwise the legacy ~/iOpenPod. main.cpp resolves the backup paths the
    // same way, so the PC podcasts land where the Python application keeps them.
    if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty())
        return path(portable + "/data/library");
    return path(QDir::homePath() + "/iOpenPod/library");
}

std::optional<std::filesystem::path> Window::podcastDirectory() {
    // local_store.py:39: new episodes belong under <library>/podcasts/downloads,
    // next to the subscriptions file the host store keeps there.
    const auto directory = local_podcast_directory(localLibraryDirectory()) / "downloads";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (error) {
        last_error_ = text("Der Podcast-Ordner konnte nicht angelegt werden.",
                           "The podcast folder could not be created.");
        statusBar()->showMessage(last_error_);
        return std::nullopt;
    }
    return directory;
}

void Window::subscribePodcast() {
    // podsyncHeader.py:187 "Podcast abonnieren…" opens the reference's search dialog
    // (podcastBrowser.py:2539-2546, podcastSearchDialog.py): a search by name over the
    // iTunes Search API. The address row keeps the direct route for feeds the search
    // does not know.
    if (!podcasts_ || !podcasts_->opened() || podcasts_->progress().active()) return;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("podcastSearchDialog"));
    dialog.setWindowTitle(text("Neuen Podcast abonnieren", "Subscribe to a new podcast"));
    dialog.resize(820, 480);
    auto* layout = new QVBoxLayout(&dialog);
    auto* search_row = new QHBoxLayout;
    auto* input = new SearchField;
    input->setObjectName(QStringLiteral("podcastSearchInput"));
    input->setPlaceholderText(text("Podcasts nach Namen suchen…", "Search podcasts by name…"));
    search_row->addWidget(input, 1);
    auto* search_button = new QPushButton(text("Suchen", "Search"));
    search_button->setObjectName(QStringLiteral("podcastSearchGo"));
    search_row->addWidget(search_button);
    layout->addLayout(search_row);
    auto* table = new QTableWidget(0, 3);
    constexpr int cover_edge = 40;
    table->setIconSize(QSize(cover_edge, cover_edge));
    table->verticalHeader()->hide();
    table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    table->verticalHeader()->setDefaultSectionSize(cover_edge + 10);
    table->setObjectName(QStringLiteral("podcastSearchTable"));
    table->setHorizontalHeaderLabels({text("Podcast", "Podcast"), text("Anbieter", "Provider"),
                                      text("Adresse", "Address")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    table->setColumnWidth(1, 180);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    table->setColumnWidth(2, 220);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(table, 1);
    auto* status = new QLabel;
    status->setObjectName(QStringLiteral("podcastSearchStatus"));
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    // The direct address row (the port's old subscribe prompt) stays available.
    auto* url_row = new QHBoxLayout;
    auto* url_input = new QLineEdit;
    url_input->setObjectName(QStringLiteral("podcastSearchUrl"));
    url_input->setPlaceholderText(text("Adresse des RSS-/Atom-Feeds:",
                                       "Address of the RSS/Atom feed:"));
    url_row->addWidget(url_input, 1);
    auto* url_button = new QPushButton(text("Abo von Adresse", "Subscribe to address"));
    url_button->setObjectName(QStringLiteral("podcastSearchUrlGo"));
    url_row->addWidget(url_button);
    layout->addLayout(url_row);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* subscribe = buttons->addButton(text("Abonnieren", "Subscribe"),
                                        QDialogButtonBox::ActionRole);
    subscribe->setObjectName(QStringLiteral("podcastSearchSubscribe"));
    subscribe->setEnabled(false);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, [&dialog] { dialog.reject(); });

    // The search runs in a worker; the dialog's event loop keeps the UI alive
    // (podcastSearchDialog.py:3-5 "Search runs in a background worker thread").
    struct SearchState {
        std::mutex mutex;
        std::atomic<bool> done{false};
        std::vector<PodcastSearchHit> hits;
        std::string error;
    };
    auto state = std::make_shared<SearchState>();
    QNetworkAccessManager* cover_requests = nullptr;
    auto* poll = new QTimer(&dialog);
    poll->setInterval(100);
    connect(poll, &QTimer::timeout, &dialog,
            [this, table, status, state, subscribe, poll, search_button, &cover_requests] {
                if (!state->done.load()) return;
                poll->stop();
                std::vector<PodcastSearchHit> hits;
                std::string error;
                {
                    std::lock_guard lock(state->mutex);
                    hits = state->hits;
                    error = state->error;
                }
                table->setRowCount(0);
                const auto placeholder = style::category_icon(kSidebarPodcastCategory);
                QHash<QString, QList<QPersistentModelIndex>> cover_rows;
                for (const auto& hit : hits) {
                    const auto row = table->rowCount();
                    table->insertRow(row);
                    auto* title = new QTableWidgetItem(hit.title.isEmpty() ? hit.feed_url
                                                                           : hit.title);
                    // The row keeps what subscribing needs (podcastSearchDialog.py:53
                    // emits feed URL and artwork URL).
                    title->setData(Qt::UserRole, hit.feed_url);
                    title->setData(Qt::UserRole + 1, hit.artwork_url);
                    title->setToolTip(hit.feed_url);
                    title->setIcon(placeholder);
                    table->setItem(row, 0, title);
                    table->setItem(row, 1, new QTableWidgetItem(hit.author));
                    auto* address = new QTableWidgetItem(hit.feed_url);
                    address->setToolTip(hit.feed_url);
                    table->setItem(row, 2, address);
                    if (!hit.thumbnail_url.isEmpty())
                        cover_rows[hit.thumbnail_url].append(table->model()->index(row, 0));
                }
                for (auto it = cover_rows.cbegin(); it != cover_rows.cend(); ++it) {
                    // Decode up to 2x the display size for high-DPI screens.
                    request_podcast_search_cover(*cover_requests, QUrl(it.key()), cover_edge * 2,
                        [table, rows = it.value()](const QImage& image) {
                            if (image.isNull()) return;
                            const QIcon icon(QPixmap::fromImage(image));
                            for (const auto& index : rows)
                                if (index.isValid()) table->model()->setData(index, icon, Qt::DecorationRole);
                        });
                }
                if (table->rowCount() > 0) {
                    table->selectRow(0);
                    status->setText(
                        text("%1 Treffer. Zeile wählen und „Abonnieren“ drücken.",
                             "%1 result(s). Pick a row and press \"Subscribe\".")
                            .arg(table->rowCount()));
                } else if (!error.empty()) {
                    status->setText(text("Suche fehlgeschlagen: ", "Search failed: ") +
                                    QString::fromStdString(error));
                } else {
                    status->setText(text("Keine Treffer.", "No results."));
                }
                subscribe->setEnabled(table->rowCount() > 0);
                search_button->setEnabled(true);
            });
    connect(search_button, &QPushButton::clicked, &dialog,
            [this, &dialog, input, table, status, state, poll, search_button, subscribe, &cover_requests] {
                const auto term = input->text().trimmed();
                if (term.isEmpty() || !search_button->isEnabled()) return;
                search_button->setEnabled(false);
                subscribe->setEnabled(false);
                delete cover_requests;
                cover_requests = new QNetworkAccessManager(&dialog);
                table->setRowCount(0);
                status->setText(text("Suche läuft…", "Searching…"));
                {
                    std::lock_guard lock(state->mutex);
                    state->hits.clear();
                    state->error.clear();
                    state->done = false;
                }
                // The request blocks its thread, so it waits outside the UI thread
                // (podcastSearchDialog.py:3-5).
                std::thread([state, term] {
                    std::vector<PodcastSearchHit> hits;
                    std::string error;
                    try {
                        hits = search_podcasts(term);
                    } catch (const std::exception& failure) {
                        error = failure.what();
                    }
                    std::lock_guard lock(state->mutex);
                    state->hits = std::move(hits);
                    state->error = std::move(error);
                    state->done = true;
                }).detach();
                poll->start();
            });
    QString chosen_feed, chosen_artwork;
    connect(subscribe, &QPushButton::clicked, &dialog,
            [&dialog, table, &chosen_feed, &chosen_artwork] {
                const auto row = table->currentRow();
                if (row < 0 || !table->item(row, 0)) return;
                chosen_feed = table->item(row, 0)->data(Qt::UserRole).toString();
                chosen_artwork = table->item(row, 0)->data(Qt::UserRole + 1).toString();
                dialog.accept();
            });
    connect(url_button, &QPushButton::clicked, &dialog,
            [&dialog, url_input, &chosen_feed] {
                const auto url = url_input->text().trimmed();
                if (url.isEmpty()) return;
                chosen_feed = url;
                dialog.accept();
            });
    input->setFocus();
    dialog.exec();
    if (chosen_feed.isEmpty()) return;
    subscribePodcastFromSearch(chosen_feed, chosen_artwork);
}

void Window::subscribePodcastFromSearch(const QString& feed_url, const QString& artwork_url) {
    if (!podcasts_ || !podcasts_->opened() || podcasts_->progress().active()) return;
    if (feed_url.trimmed().isEmpty()) return;
    podcasts_->subscribe(feed_url.trimmed().toUtf8().toStdString(),
                         artwork_url.toUtf8().toStdString());
    setPodcastStatus(text("Feed wird geladen…", "Loading the feed…"));
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    refreshPodcastViews();
    podcast_poll_.start();
}

void Window::importPodcastSubscriptions() {
    // podsyncHeader.py:188 "Podcast-Abos importieren…": the file is only read here
    // (subscription_import.py:39-55) and previewed before anything is subscribed
    // (subscriptionImport.py:14-53 row table with "Bereits abonniert" markers).
    if (!podcasts_ || !podcasts_->opened()) {
        statusBar()->showMessage(text("Kein Abo-Katalog geöffnet.",
                                      "No subscription catalogue is open."), 5000);
        return;
    }
    QString start = QDir::homePath();
    if (const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR"); !portable.isEmpty())
        start = portable + "/data/library";
    const auto selected = QFileDialog::getOpenFileName(
        this, text("Podcast-Abos importieren", "Import podcast subscriptions"), start,
        text("Podcast-Abos und iTunes-Mediatheken (*.opml *.xml *.itl);;iTunes-Bibliothek (*.itl);;"
             "Alle Dateien (*)",
             "Podcast subscriptions and iTunes libraries (*.opml *.xml *.itl);;iTunes library "
             "(*.itl);;All files (*)"));
    if (selected.isEmpty()) return;
    QString error;
    if (podcast_local_ && selected.endsWith(".itl",Qt::CaseInsensitive)) {
        if (QMessageBox::question(this,text("Podcast-Abos importieren","Import podcast subscriptions"),
                text("Abos und gespeicherte Folgen aus dieser iTunes-Mediathek auf diesen PC übernehmen?",
                     "Import the subscriptions and saved episodes from this iTunes library to this PC?")) == QMessageBox::Yes)
            importItunesLibrary(selected,true);
        return;
    }
    const auto references = read_subscriptions(fs_path(selected), error);
    if (!error.isEmpty()) {
        // The readers name the format they found (and, for a binary library that
        // cannot be read, the XML export as the way out) - the dialog shows that text
        // instead of guessing from the file suffix.
        QMessageBox::warning(this, text("Import nicht möglich", "Import failed"), error);
        return;
    }
    if (references.empty()) {
        statusBar()->showMessage(text("Die Datei enthält keine Abo-Adressen.",
                                      "The file has no subscription addresses."), 6000);
        return;
    }
    // Already subscribed addresses stay out of the import (:73-80).
    std::set<QString> known;
    for (const auto& feed : podcasts_->feeds()) {
        if (!feed.has_subscription()) continue;
        if (const auto key = feed_key(QString::fromStdString(feed.feed_url))) known.insert(*key);
    }
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("podcastImportDialog"));
    dialog.setWindowTitle(text("Podcast-Abos importieren", "Import podcast subscriptions"));
    dialog.resize(820, 460);
    auto* layout = new QVBoxLayout(&dialog);
    auto* message = new QLabel;
    message->setObjectName(QStringLiteral("podcastImportMessage"));
    message->setWordWrap(true);
    layout->addWidget(message);
    auto* table = new QTableWidget(0, 3);
    table->setObjectName(QStringLiteral("podcastImportTable"));
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setHorizontalHeaderLabels({text("Podcast", "Podcast"),
                                      text("Feed-Adresse", "Feed address"),
                                      text("Status", "Status")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    table->setColumnWidth(0, 220);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->setColumnWidth(2, 150);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setRowCount(static_cast<int>(references.size()));
    int fresh = 0;
    for (int row = 0; row < static_cast<int>(references.size()); ++row) {
        const auto& reference = references[static_cast<std::size_t>(row)];
        const bool present = known.count(reference.url) > 0;
        auto* title = new QTableWidgetItem(reference.title.isEmpty() ? text("Podcast", "Podcast")
                                                                    : reference.title);
        title->setToolTip(reference.title);
        if (present) title->setFlags(title->flags() & ~Qt::ItemIsUserCheckable);
        else title->setCheckState(Qt::Checked);
        table->setItem(row, 0, title);
        table->setItem(row, 1, new QTableWidgetItem(reference.url));
        table->setItem(row, 2,
                       new QTableWidgetItem(present ? text("Bereits abonniert", "Already subscribed")
                                                    : text("Neu", "New")));
        if (!present) ++fresh;
    }
    layout->addWidget(table);
    auto* progress = new QProgressBar;
    progress->setObjectName(QStringLiteral("podcastImportProgress"));
    progress->setRange(0, 0);
    progress->hide();
    layout->addWidget(progress);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* start_button = buttons->addButton(
        text("Ausgewählte Abos importieren", "Import selected subscriptions"),
        QDialogButtonBox::ActionRole);
    start_button->setObjectName(QStringLiteral("podcastImportStart"));
    start_button->setEnabled(fresh > 0);
    connect(table, &QTableWidget::itemChanged, &dialog, [table, start_button](QTableWidgetItem*) {
        for (int row = 0; row < table->rowCount(); ++row) {
            if (table->item(row, 0)->checkState() == Qt::Checked) {
                start_button->setEnabled(true);
                return;
            }
        }
        start_button->setEnabled(false);
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, [&dialog] { dialog.reject(); });
    connect(start_button, &QPushButton::clicked, &dialog, [&dialog] { dialog.accept(); });
    layout->addWidget(buttons);
    message->setText(text("%1 Abo-Adresse(n) gefunden, %2 neu.",
                          "%1 subscription address(es), %2 new.")
                         .arg(references.size())
                         .arg(fresh));
    if (dialog.exec() != QDialog::Accepted) return;
    podcast_import_queue_.clear();
    for (int row = 0; row < table->rowCount(); ++row)
        if (table->item(row, 0)->checkState() == Qt::Checked)
            podcast_import_queue_ << references[row].url;
    podcast_import_total_ = static_cast<int>(podcast_import_queue_.size());
    podcast_import_added_ = 0;
    podcast_import_failed_ = 0;
    podcast_import_running_ = false;
    statusBar()->showMessage(text("%1 Abo(s) werden importiert…", "Importing %1 subscription(s)…")
                                 .arg(podcast_import_total_));
    startNextPodcastImport();
}

void Window::startNextPodcastImport() {
    if (!podcasts_ || !podcasts_->opened()) return;
    // The catalogue runs one task at a time; pollPodcasts() continues the chain.
    if (podcasts_->progress().active()) return;
    if (podcast_import_queue_.isEmpty()) {
        const auto message = text("%1 Abo(s) importiert, %2 fehlgeschlagen.",
                                  "%1 subscription(s) imported, %2 failed.")
                                 .arg(podcast_import_added_)
                                 .arg(podcast_import_failed_);
        podcast_progress_->hide();
        setPodcastStatus(message);
        statusBar()->showMessage(message);
        // subscribe() already committed each successful entry on the worker.
        // Do not write the whole catalogue again on the UI thread.
        refreshPodcastViews();
        updatePodcastActions();
        return;
    }
    const auto url = podcast_import_queue_.takeFirst();
    podcast_import_running_ = true;
    setPodcastStatus(text("Abo wird geladen: ", "Loading subscription: ") + url);
    podcasts_->subscribe(url.toStdString());
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    // The per-subscription rebuild waited for the end of the chain: each one copied the
    // whole subscription vector and reset the episode tree.
    podcast_poll_.start();
}



void Window::refreshPodcast() {
    if (!podcasts_ || podcasts_->progress().active()) return;
    // A manual refresh must also work from the podcast page, where the dock's
    // feed table may have no current row yet: fall back to the first feed.
    if (podcast_feed_table_ && !podcast_feed_table_->currentIndex().isValid() &&
        podcast_feeds_ && podcast_feeds_->rowCount() > 0)
        podcast_feed_table_->setCurrentIndex(podcast_feeds_->index(0, 0));
    const auto row = podcast_feed_table_->currentIndex().row();
    if (row < 0) return;
    if (const auto* wanted = podcast_feeds_->feed(row); !wanted || !wanted->has_subscription()) {
        // A show the device carries without a subscription: there is nothing to fetch.
        setPodcastStatus(text("Für diesen Podcast gibt es kein aktives Abo.", "This podcast has no active subscription."));
        return;
    }
    podcasts_->refresh(row);
    podcast_refresh_run_ = PodcastRefresh::single;
    setPodcastStatus(text("Feed wird geladen…", "Loading the feed…"));
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    podcast_poll_.start();
    updatePodcastActions();
}

void Window::refreshAllPodcasts() {
    if (!podcasts_ || !podcasts_->opened() || podcasts_->progress().active()) return;
    // The template refreshes every feed inside one worker run (podcastBrowser.py:2612-2623
    // _refresh_all), reports one status for the run (:2600 "Refreshing {v0} feeds…") and
    // rebuilds the lists once afterwards (:2651 _refresh_feed_list). The port's per-feed
    // chain stored the complete subscription document and rebuilt the episode tree after
    // every single feed, which is what made the window crawl.
    // Archived podcasts and shows carried only on the iPod have no active subscription.
    int count = 0;
    for (int row = 0; row < podcast_feeds_->rowCount(); ++row)
        if (podcast_feeds_->feed(row)->has_subscription()) ++count;
    if (count == 0) {
        setPodcastStatus(text("Keine Abos zum Aktualisieren", "No subscriptions to refresh"));
        return;
    }
    podcasts_->refresh_all();
    podcast_refresh_run_ = PodcastRefresh::all;
    // The button becomes the run's progress bar: it names the share and the time so far.
    podcast_refresh_started_ = QDateTime::currentMSecsSinceEpoch();
    showFeedPollProgress(0, count);
    setPodcastStatus(text("Feeds werden aktualisiert: ", "Refreshing feeds: ") +
                     QString::number(count));
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    podcast_poll_.start();
    updatePodcastActions();
}

void Window::downloadPodcast() {
    if (!canQueuePodcastDownloads()) return;
    if (currentPage() == kPagePodcasts && podcast_local_) {
        auto selection = selectedPodcastEpisodes();
        if (!selection.empty()) { downloadPodcastRows(std::move(selection)); return; }
    }
    const auto feed_row = podcast_feed_table_->currentIndex().row();
    // The episode table is filtered, so the visible row maps back to the feed's
    // episode list before it reaches the catalogue.
    const auto episode_row = podcast_episode_filter_
                                 ? podcast_episode_filter_->mapToSource(podcast_episode_table_->currentIndex()).row()
                                 : -1;
    if (feed_row < 0 || episode_row < 0) return;
    downloadPodcastRows({{feed_row, episode_row}});
}

void Window::removePodcast() {
    if (!podcasts_ || podcasts_->progress().active()) return;
    const auto row = podcast_feed_table_->currentIndex().row();
    const auto feed = podcast_feeds_->feed(row);
    if (!feed) return;
    if (podcast_local_) {
        changeLocalPodcastMembership(feed->feed_url);
        return;
    }
    if (feed->device_only || feed->feed_url.empty()) {
        // Nothing to unsubscribe: the show is only on the device. Its episodes leave
        // through "Vom iPod entfernen…".
        QMessageBox::information(
            this, text("Kein Abo auf diesem PC", "No subscription on this PC"),
            text("„%1“ liegt nur auf dem iPod. Es gibt hier kein Abo zu beenden; die "
                 "Folgen entfernt „Vom iPod entfernen…“.",
                 "\"%1\" only lives on the iPod. There is no subscription to end here; "
                 "\"Remove from iPod…\" deletes the episodes.")
                .arg(QString::fromStdString(feed->title.empty() ? std::string("?")
                                                                : feed->title)));
        return;
    }
    QMessageBox confirm(this);
    confirm.setIcon(QMessageBox::Warning);
    confirm.setWindowTitle(text("Abo entfernen", "Remove subscription"));
    confirm.setText(text("Abo auf dem Gerät entfernen?", "Remove the subscription from the device?"));
    confirm.setInformativeText(QString::fromStdString(feed->title.empty() ? feed->feed_url : feed->title) +
                               text("\nBereits geladene Folgen bleiben erhalten.",
                                    "\nAlready downloaded episodes are kept."));
    confirm.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes) return;
    podcasts_->remove(row);
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    refreshPodcastViews();
    podcast_poll_.start();
}

void Window::addPodcastMembershipAction(QMenu* menu, int feed_row) {
    const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(feed_row) : nullptr;
    if (!feed || feed->device_only || feed->feed_url.empty()) return;
    menu->addSeparator();
    auto* action = menu->addAction(feed->subscribed ? text("Abo beenden…", "Unsubscribe…")
                                                   : text("Aus Mediathek entfernen…", "Remove from Library…"));
    action->setEnabled(podcasts_ && podcasts_->opened() && !podcast_poll_.isActive() &&
                       !podcasts_->progress().active() && !transfer_->progress().active());
    connect(action, &QAction::triggered, this, [this, url = feed->feed_url] { changeLocalPodcastMembership(url); });
}

void Window::changeLocalPodcastMembership(const std::string& feed_url) {
    const auto ready = [this] {
        return podcast_local_ && podcasts_ && podcasts_->opened() && !podcast_poll_.isActive() &&
               !podcasts_->progress().active() && !transfer_->progress().active();
    };
    if (!ready() || feed_url.empty()) return;
    const auto catalog_root = podcasts_->root();
    const auto find_row = [this, feed_url] {
        for (int row = 0; row < podcast_feeds_->rowCount(); ++row) {
            const auto* feed = podcast_feeds_->feed(row);
            if (feed && !feed->device_only && feed->feed_url == feed_url) return row;
        }
        return -1;
    };
    auto row = find_row();
    const auto* feed = podcast_feeds_->feed(row);
    if (!feed) return;

    const bool subscribed = feed->subscribed;
    const bool has_downloads = std::ranges::any_of(feed->episodes, podcast_episode_has_download);
    const auto title = QString::fromStdString(feed->title.empty() ? feed_url : feed->title);
    QMessageBox confirm(QMessageBox::Question,
        subscribed ? text("Podcast-Abo beenden", "Unsubscribe from podcast")
                   : text("Aus Mediathek entfernen", "Remove from Library"),
        (subscribed ? text("Abo für „%1“ beenden?", "Unsubscribe from “%1”?")
                    : text("„%1“ aus der Mediathek entfernen?", "Remove “%1” from the library?")).arg(title),
        QMessageBox::Cancel, this);
    confirm.setTextFormat(Qt::PlainText);
    QPushButton* keep = nullptr;
    QPushButton* remove = nullptr;
    const auto deletion_info = text("Beim Löschen werden die Dateien aus dem Download-Ordner von DeinTunes entfernt. "
                                    "Importierte Originale, gemeinsam genutzte Dateien und iPod-Kopien bleiben erhalten.",
                                    "Deleting removes the files from the DeinTunes download folder. "
                                    "Imported originals, shared files and iPod copies are kept.");
    if (subscribed && has_downloads) {
        confirm.setInformativeText(text("Möchtest du die geladenen Folgen in deiner Mediathek behalten?",
                                        "Keep the downloaded episodes in your library?") +
                                   QLatin1Char('\n') + deletion_info);
        keep = confirm.addButton(text("Downloads behalten", "Keep Downloads"), QMessageBox::AcceptRole);
        remove = confirm.addButton(text("Downloads löschen", "Delete Downloads"), QMessageBox::DestructiveRole);
    } else {
        if (has_downloads) confirm.setInformativeText(deletion_info);
        remove = confirm.addButton(subscribed ? text("Abo beenden", "Unsubscribe")
                                              : text("Aus Mediathek entfernen", "Remove from Library"),
                                   QMessageBox::DestructiveRole);
    }
    confirm.setDefaultButton(QMessageBox::Cancel);
    confirm.exec();
    const auto* choice = confirm.clickedButton();
    if (!choice || (choice != keep && choice != remove) || !ready() || podcasts_->root() != catalog_root) return;
    row = find_row();
    feed = podcast_feeds_->feed(row);
    if (!feed || feed->subscribed != subscribed) return;

    const auto removal = choice == keep ? PodcastRemoval::keep_downloads
                       : has_downloads ? PodcastRemoval::delete_downloads : PodcastRemoval::subscription;
    podcasts_->remove(row, removal);
    podcast_change_message_ = subscribed ? text("Podcast-Abo beendet.", "Unsubscribed from podcast.")
                                         : text("Podcast aus der Mediathek entfernt.", "Podcast removed from the library.");
    podcast_change_running_ = true;
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    podcast_poll_.start();
    updatePodcastActions();
}

void Window::deleteSelection() {
    // podsyncHeader.py:296-311: the open view decides. A device track goes
    // through the confirmed removal, a PC track leaves the library index; the
    // media files themselves stay where they are. The selection is read from the
    // view in front (the library page maps its proxy rows).
    if (!snapshot_ || selectedModelRows().empty()) return;
    if (snapshot_->host_index && library_category_ == kPlaylistCategoryRow &&
        library_playlists_ && library_playlists_->currentItem()) { removeFromPlaylist(); return; }
    if (snapshot_->host_index) removeFromIndex();
    else removeSelectedTracks();
}

void Window::rescanLibrary() {
    // localMusicBrowser.py:267: "Neu einlesen" re-reads the PC library. The port's
    // library is the open index, so the same file is read again with its configuration.
    if (!host_snapshot_) {
        statusBar()->showMessage(text("Keine PC-Mediathek geöffnet.", "No PC library is open."), 5000);
        return;
    }
    openHostIndex(path(host_snapshot_->source_path), host_snapshot_->configuration);
}

void Window::editLocalFileTags() {
    // localMusicBrowser.py:418-431: the dialog edits Titel, Interpret, Album and Genre
    // of one selected local file; the values go into the file's own tag.
    auto* table = findChild<QTableView*>(QStringLiteral("libraryTable"));
    const auto current = table ? table->currentIndex() : QModelIndex{};
    // The library page shows the proxy; its row is not the model row.
    const auto source = library_proxy_ && current.isValid() ? library_proxy_->mapToSource(current)
                                                            : current;
    const auto row = source.isValid() ? source.row() : -1;
    const auto* track = tracks_ ? tracks_->track(row) : nullptr;
    if (track == nullptr || !track->local_path) {
        QMessageBox::information(this, text("Tags bearbeiten", "Edit tags"),
                                 text("Bitte einen Titel in der Trackliste auswählen.",
                                      "Please select a track in the track list."));
        return;
    }
    const auto file_path = *track->local_path;
    const auto suffix = [&file_path] {
        auto text_value = file_path.extension().string();
        if (!text_value.empty() && text_value.front() == '.') text_value.erase(text_value.begin());
        std::transform(text_value.begin(), text_value.end(), text_value.begin(),
                       [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
        return text_value;
    }();
    const bool id3 = suffix == "mp3" || suffix == "wav" || suffix == "aiff";
    const bool mp4 = suffix == "m4a" || suffix == "mp4" || suffix == "m4v";
    if (!id3 && !mp4) {
        QMessageBox::information(this, text("Tags bearbeiten", "Edit tags"),
                                 text("Dieses Format schreibt der Port nicht.",
                                      "The port does not write this format."));
        return;
    }

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("localTagEditor"));
    dialog.setWindowTitle(text("Lokale Datei: Tags bearbeiten", "Local file: edit tags"));
    auto* form = new QFormLayout(&dialog);
    const auto field = [&](const char* name, const char* german, const char* english,
                           const std::optional<std::string>& value) {
        auto* line = new QLineEdit(QString::fromStdString(value.value_or(std::string{})));
        line->setObjectName(QString::fromLatin1(name));
        line->setMinimumWidth(280);
        form->addRow(text(german, english), line);
        return line;
    };
    auto* title_field = field("localTitle", "Titel", "Title", track->title);
    auto* artist_field = field("localArtist", "Interpret", "Artist", track->artist);
    auto* album_field = field("localAlbum", "Album", "Album", track->album);
    auto* genre_field = field("localGenre", "Genre", "Genre", track->genre);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted) return;

    try {
        QFile file(QString::fromStdWString(file_path.wstring()));
        if (!file.open(QIODevice::ReadOnly)) throw UserError("window/file-unreadable", "Die Datei ist nicht lesbar.");
        const auto bytes = file.readAll();
        file.close();
        const std::span<const std::uint8_t> input(
            reinterpret_cast<const std::uint8_t*>(bytes.constData()),
            static_cast<std::size_t>(bytes.size()));
        FileTagSet tags;
        tags.title = title_field->text();
        tags.artist = artist_field->text();
        tags.album = album_field->text();
        tags.genre = genre_field->text();
        std::vector<std::uint8_t> written;
        if (id3) {
            auto result = write_id3v2_tag(input, tags);
            if (!result.changed) {
                QMessageBox::information(this, text("Tags bearbeiten", "Edit tags"),
                                         text("Die Datei enthält keine schreibbaren Tags.",
                                              "The file has no tags the port can write."));
                return;
            }
            written = std::move(result.bytes);
        } else {
            auto result = write_mp4_tags(input, tags);
            if (!result.changed) {
                QMessageBox::information(this, text("Tags bearbeiten", "Edit tags"),
                                         QString::fromStdString(result.note));
                return;
            }
            written = std::move(result.bytes);
        }
        // A failed write keeps the original file: the temp file only replaces it last.
        QSaveFile output(QString::fromStdWString(file_path.wstring()));
        if (!output.open(QIODevice::WriteOnly) ||
            output.write(reinterpret_cast<const char*>(written.data()),
                         static_cast<qint64>(written.size())) != static_cast<qint64>(written.size()) ||
            !output.commit())
            throw std::runtime_error("Die Datei konnte nicht geschrieben werden.");
        statusBar()->showMessage(text("Tags gespeichert", "Tags saved"), 5000);
        rescanLibrary();
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Tags bearbeiten", "Edit tags"),
                             user_error_text(error, english_));
    }
}

void Window::rescanDevice() {
    // podsyncHeader.py:98 window.resyncDevice(): the open library is read again
    // from its source file; nothing on the device is written.
    if (deviceRootOf(device_snapshot_)) selectDeviceDatabase(path(device_snapshot_->source_path));
}

void Window::transferSelectedToDevice() {
    if (busy_ || transfer_->progress().active() || !snapshot_ || !snapshot_->host_index) return;
    const auto rows = selectedModelRows();
    std::vector<ipod::TransferSource> sources;
    std::set<std::filesystem::path> seen;
    std::size_t missing = 0;
    for (const auto row : rows) {
        const auto* track = tracks_->track(row);
        const auto kind = track ? transfer_kind(track->category) : std::nullopt;
        if (!kind || !track->local_path) { ++missing; continue; }
        if (!seen.insert(*track->local_path).second) continue;
        ipod::TransferSource source{*track->local_path, *kind, {}};
        source.metadata.kind = *kind;
        source.metadata.title = track->title.value_or("");
        source.metadata.artist = track->artist.value_or("");
        source.metadata.album = track->album.value_or("");
        if (*kind == ipod::MediaKind::podcast) source.metadata.show_name = source.metadata.album;
        sources.push_back(std::move(source));
    }
    if (sources.empty()) {
        statusBar()->showMessage(text("Die Auswahl enthält keine lokalen Dateien.",
                                      "The selection has no local files."), 5000);
        return;
    }
    transferSelection(std::move(sources), false, missing, rows.size() > 1);
}

void Window::chooseManualTransfer() {
    // podsyncHeader.py:100 window.startPCSync(): the user picks media files and
    // the transfer keeps its preview, confirmation and cancellation.
    if (!deviceRootOf(device_snapshot_)) return;
    const auto files = QFileDialog::getOpenFileNames(
        this, text("Medien auswählen", "Select media"), QDir::homePath(),
        text("Medien (*.mp3 *.m4a *.m4b *.mp4 *.m4v);;Alle Dateien (*)", "Media (*.mp3 *.m4a *.m4b *.mp4 *.m4v);;All files (*)"));
    if (files.isEmpty()) return;
    const QStringList targets{text("Musik", "Music"), text("Podcasts", "Podcasts"),
                              text("Hörbücher", "Audiobooks"), text("Serien", "TV Shows"), text("Filme", "Movies")};
    bool accepted = false;
    const auto target = QInputDialog::getItem(this, text("Medien übertragen", "Transfer media"),
                                              text("Ziel:", "Target:"), targets, 0, false, &accepted);
    if (!accepted) return;
    const auto index = targets.indexOf(target);
    const auto kind = index == 1 ? ipod::MediaKind::podcast
                      : index == 2 ? ipod::MediaKind::audiobook
                      : index == 3 ? ipod::MediaKind::tv_show
                      : index == 4 ? ipod::MediaKind::movie
                                   : ipod::MediaKind::music;
    startTransfer(files, kind);
}



void Window::removeSelectedTracks() {
    if (!snapshot_ || !snapshot_->database || snapshot_->host_index || !table_ || !tracks_ ||
        !table_->selectionModel()) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    // The list allows a multi-row selection (ExtendedSelection), so the removal takes
    // every selected row: trackContextMenu.py:261-272 removes "N Track(s) from iPod"
    // in one go.
    std::vector<std::uint32_t> ids;
    QString single;
    for (const auto& index : table_->selectionModel()->selectedRows(0)) {
        const auto* track = tracks_->track(index.row());
        if (track == nullptr || track->id == 0) continue;
        if (std::find(ids.begin(), ids.end(), track->id) == ids.end()) ids.push_back(track->id);
        if (single.isEmpty())
            single = track->title ? QString::fromStdString(*track->title)
                                  : QString::number(track->id);
    }
    if (ids.empty()) {
        statusBar()->showMessage(text("Keinen Titel gewählt", "No track selected"), 5000);
        return;
    }
    const auto what = ids.size() == 1
                          ? single
                          : QString::number(static_cast<qulonglong>(ids.size())) +
                                text(" ausgewählte Titel", " selected tracks");
    removeTracksFromDevice(ids, what);
}

void Window::removeTracksFromDevice(const std::vector<std::uint32_t>& track_ids,
                                    const QString& what) {
    const auto reviewed = device_snapshot_;
    const auto root = deviceRootOf(reviewed);
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    if (busy_ || transfer_->progress().active() || track_ids.empty() || !reviewed->database) return;
    const auto question = QString(text("%1 wird vom iPod entfernt.\n\nDie Datei wird gelöscht und die "
                                       "Datenbank neu geschrieben. Eine Sicherung bleibt auf dem Gerät.",
                                       "%1 will be removed from the iPod.\n\nThe file is deleted and the "
                                       "database is rewritten. A backup stays on the device.")).arg(what);
    QMessageBox confirm(QMessageBox::Question, text("Vom iPod entfernen", "Remove from iPod"),
                        question, QMessageBox::Yes | QMessageBox::No, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes)
        return;
    try {
        transfer_->start_reviewed(*root, {}, track_ids, reviewed->database);
        beginTransferProgress(path(reviewed->source_path), 0);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Vom iPod entfernen", "Remove from iPod"), user_error_text(error, english_));
    }
}
void Window::removeSelectedPodcastEpisodes() {
    // podcastTree.py:216-218: the device tree offers "Vom iPod entfernen…" for an
    // episode row and for a show row (then for all of its episodes on the device).
    if (!podcasts_ || !podcasts_->opened() || podcast_local_ || !podcast_tree_ ||
        !podcast_tree_view_ || !podcast_tree_view_->selectionModel())
        return;
    std::vector<std::uint32_t> ids;
    QString single;
    int episodes = 0;
    const auto feeds = podcasts_->feeds();
    const auto collect = [&](int feed, int episode) {
        if (feed < 0 || feed >= static_cast<int>(feeds.size())) return;
        const auto& show = feeds[static_cast<std::size_t>(feed)];
        const auto take = [&](const PodcastEpisode& row) {
            if (row.ipod_db_track_id == 0) return;
            if (std::find(ids.begin(), ids.end(), row.ipod_db_track_id) != ids.end()) return;
            ids.push_back(row.ipod_db_track_id);
            ++episodes;
            if (single.isEmpty()) single = QString::fromStdString(row.title);
        };
        if (episode >= 0) {
            if (episode < static_cast<int>(show.episodes.size()))
                take(show.episodes[static_cast<std::size_t>(episode)]);
            return;
        }
        for (const auto& row : show.episodes) take(row);
    };
    for (const auto& index : podcast_tree_view_->selectionModel()->selectedIndexes()) {
        if (index.column() != 0) continue;
        const auto place = podcast_tree_->location(index);
        if (place.feed < 0 || place.description) continue;
        collect(place.feed, place.episode);
    }
    if (ids.empty()) {
        statusBar()->showMessage(
            text("Keine der gewählten Folgen liegt auf dem iPod.",
                 "None of the selected episodes is on the iPod."),
            5000);
        return;
    }
    const auto what = episodes == 1 ? single
                                    : QString::number(episodes) + text(" Folgen", " episodes");
    removeTracksFromDevice(ids, what);
}

void Window::editSelectedTrack() {
    if (!snapshot_ || !snapshot_->database || snapshot_->host_index) return;
    const auto* track = tracks_ && table_ ? tracks_->track(table_->currentIndex().row()) : nullptr;
    if (!track) {
        statusBar()->showMessage(text("Keinen Titel gewählt", "No track selected"), 5000);
        return;
    }
    showTrackEditor(track->id);
}

bool Window::showTrackEditor(std::uint32_t track_id) {
    // trackEditorDialog.py: the fields of one track, grouped, with a filter and the
    // chapter timeline. A changed tag also reaches the media file (MP3/MP4,
    // file_tags.hpp), and the database receives the new size in the same draft.
    if (!snapshot_ || !snapshot_->database) return false;
    const auto row = find_track_row(*snapshot_->database, track_id);
    if (!row || *row >= snapshot_->database->tracks.size()) return false;
    const auto track_row = *row;
    const auto specs = track_field_specs(*snapshot_->database, track_row);
    const auto values = read_track_fields(*snapshot_->database, track_row);

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("trackEditorDialog"));
    dialog.setWindowTitle(text("Titel bearbeiten", "Edit track"));
    dialog.resize(560, 640);
    auto* layout = new QVBoxLayout(&dialog);
    auto* filter = new SearchField;
    filter->setObjectName(QStringLiteral("trackEditorFilter"));
    filter->setPlaceholderText(text("Feld suchen…", "Filter fields…"));
    layout->addWidget(filter);
    auto* area = new QScrollArea;
    area->setWidgetResizable(true);
    auto* body = new QWidget;
    auto* body_layout = new QVBoxLayout(body);
    body_layout->setContentsMargins(8, 8, 8, 8);
    body_layout->setSpacing(4);

    // A row keeps the editor whose value the dialog collects on accept. A
    // chapter row keeps the timeline widget and the list it started from.
    struct Row {
        QString key;
        QString initial;
        QWidget* editor = nullptr;
        QWidget* container = nullptr;
        ChapterTimelineEditor* chapters = nullptr;
        std::vector<ipod::Chapter> chapters_before;
    };
    std::vector<Row> rows;
    QString current_group;
    for (std::size_t index = 0; index < values.size() && index < specs.size(); ++index) {
        const auto& value = values[index];
        const auto& spec = specs[index];
        if (spec.group != current_group) {
            current_group = spec.group;
            auto* heading = new QLabel(current_group);
            QFont heading_font = heading->font();
            heading_font.setBold(true);
            heading->setFont(heading_font);
            body_layout->addWidget(heading);
        }
        auto* container = new QWidget;
        auto* row_layout = new QHBoxLayout(container);
        row_layout->setContentsMargins(0, 0, 0, 0);
        row_layout->setSpacing(8);
        auto* name = new QLabel(spec.label);
        name->setMinimumWidth(180);
        // The reference explains every field and, for a locked one, why it is
        // locked (trackEditorDialog.py:733-745) - in one tooltip.
        const auto tooltip = track_field_tooltip(value.key.toStdString(), spec.editable);
        name->setToolTip(tooltip);
        row_layout->addWidget(name);
        QWidget* editor = nullptr;
        ChapterTimelineEditor* timeline = nullptr;
        std::vector<ipod::Chapter> chapters_before;
        if (!spec.editable) {
            auto* locked = new QLabel(value.text.isEmpty() ? QStringLiteral("—") : value.text);
            locked->setEnabled(false);
            locked->setTextInteractionFlags(Qt::TextSelectableByMouse);
            editor = locked;
        } else if (spec.kind == TrackFieldKind::chapters) {
            // trackEditorDialog.py:1046-1360: the timeline is a table of its own.
            timeline = new ChapterTimelineEditor(
                [this](const char* german, const char* english) {
                    return text(german, english);
                });
            chapters_before = read_track_chapters(*snapshot_->database, track_row);
            timeline->set_chapters(chapters_before);
            editor = timeline;
        } else if (spec.kind == TrackFieldKind::flag) {
            auto* box = new QCheckBox;
            box->setChecked(value.text == QStringLiteral("1"));
            editor = box;
        } else {
            auto* line = new QLineEdit(value.text);
            if (spec.long_text) line->setMinimumWidth(320);
            editor = line;
        }
        row_layout->addWidget(editor, 1);
        editor->setToolTip(tooltip);
        body_layout->addWidget(container);
        rows.push_back({value.key, value.text, editor, container, timeline,
                        std::move(chapters_before)});
    }
    body_layout->addStretch(1);
    area->setWidget(body);
    layout->addWidget(area, 1);
    const auto apply_filter = [&rows](const QString& needle) {
        for (const auto& row : rows)
            row.container->setVisible(needle.isEmpty() ||
                                      row.key.contains(needle, Qt::CaseInsensitive));
    };
    connect(filter, &QLineEdit::textChanged, area,
            [apply_filter](const QString& text) { apply_filter(text.trimmed()); });
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return false;

    // Only what the user really changed reaches the draft.
    std::map<QString, QString> changes;
    for (const auto& row : rows) {
        QString text;
        if (const auto* box = qobject_cast<QCheckBox*>(row.editor))
            text = box->isChecked() ? QStringLiteral("1") : QStringLiteral("0");
        else if (const auto* line = qobject_cast<QLineEdit*>(row.editor))
            text = line->text();
        else
            continue;
        if (text != row.initial) changes[row.key] = text;
    }

    // A chapter timeline is a list, not a text value: it is collected here and
    // travels in the same draft as the text changes.
    std::optional<std::vector<ipod::Chapter>> chapters;
    for (const auto& row : rows) {
        if (row.chapters == nullptr) continue;
        QString error;
        auto edited = row.chapters->chapters(&error);
        if (!error.isEmpty()) {
            // The reference refuses the whole dialog instead of dropping a row.
            QMessageBox::warning(this, text("Kapitel nicht übernommen",
                                            "Chapters were not applied"),
                                 error);
            return false;
        }
        const auto same =
            edited.size() == row.chapters_before.size() &&
            std::equal(edited.begin(), edited.end(), row.chapters_before.begin(),
                       [](const ipod::Chapter& left, const ipod::Chapter& right) {
                           return left.start_ms == right.start_ms && left.title == right.title;
                       });
        if (!same) chapters = std::move(edited);
    }
    if (changes.empty() && !chapters) return false;

    // The reference writes the same values into the media file (jobs.py:1656-1760).
    // The port does that for MP3; a tag changes the file size, so the database
    // receives the new size in the same draft.
    QString tag_note;
    std::optional<std::uint64_t> media_size;
    {
        auto values_after = values;
        for (auto& value : values_after) {
            const auto changed = changes.find(value.key);
            if (changed != changes.end()) value.text = changed->second;
        }
        QString location;
        for (const auto& value : values_after)
            if (value.key == QLatin1String("Location")) location = value.text;
        const auto root = deviceRoot();
        const auto lower = location.toLower();
        const bool is_mp3 = lower.endsWith(QLatin1String(".mp3"));
        const bool is_mp4 = lower.endsWith(QLatin1String(".m4a")) ||
                            lower.endsWith(QLatin1String(".m4v")) ||
                            lower.endsWith(QLatin1String(".mp4")) ||
                            lower.endsWith(QLatin1String(".mov"));
        if (!root || location.isEmpty()) {
            tag_note = text("Kein Dateipfad; nur die Datenbank wurde geschrieben.",
                            "No file path; only the database was written.");
        } else if (!is_mp3 && !is_mp4) {
            tag_note = text("Datei-Tags schreibt der Port nur für MP3 und MP4.",
                            "The port writes file tags for MP3 and MP4 only.");
        } else {
            auto relative = location;
            relative.replace(QLatin1Char(':'), QLatin1Char('/'));
            while (relative.startsWith(QLatin1Char('/'))) relative.remove(0, 1);
            const auto file = *root / fs_path(relative);
            std::error_code exists_error;
            if (!std::filesystem::is_regular_file(file, exists_error) || exists_error) {
                tag_note = text("Die Musikdatei fehlt; nur die Datenbank wurde geschrieben.",
                                "The media file is missing; only the database was written.");
            } else {
                std::ifstream in(file, std::ios::binary);
                std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)),
                                                std::istreambuf_iterator<char>());
                const auto tags_for_file = file_tags_from_fields(values_after);
                std::vector<std::uint8_t> tagged_bytes;
                bool tagged_changed = false;
                if (is_mp3) {
                    const auto tagged = write_id3v2_tag(bytes, tags_for_file);
                    tagged_bytes = tagged.bytes;
                    tagged_changed = tagged.changed;
                } else {
                    const auto tagged = write_mp4_tags(bytes, tags_for_file);
                    tagged_bytes = tagged.bytes;
                    tagged_changed = tagged.changed;
                    if (!tagged_changed && !tagged.note.empty())
                        tag_note = QString::fromStdString(tagged.note);
                }
                if (!tagged_changed) {
                    if (tag_note.isEmpty())
                        tag_note = text("Keine Datei-Tags zu schreiben.",
                                        "No file tags to write.");
                } else {
                    auto temp = file;
                    temp += ".tags.tmp";
                    {
                        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                        out.write(reinterpret_cast<const char*>(tagged_bytes.data()),
                                  static_cast<std::streamsize>(tagged_bytes.size()));
                    }
                    std::error_code rename_error;
                    std::filesystem::rename(temp, file, rename_error);
                    if (rename_error) {
                        std::error_code cleanup;
                        std::filesystem::remove(temp, cleanup);
                        tag_note = text("Die Datei-Tags konnten nicht geschrieben werden.",
                                        "The file tags could not be written.");
                    } else {
                        media_size = static_cast<std::uint64_t>(tagged_bytes.size());
                    }
                }
            }
        }
    }

    TrackEditOptions options;
    options.media_size = media_size;
    options.chapters = chapters;
    const auto applied = apply_track_fields(*snapshot_->database, track_row, changes, options);
    if (!applied.warnings.empty()) {
        QStringList warnings;
        for (const auto& warning : applied.warnings) warnings << warning;
        QMessageBox::information(this, text("Titel bearbeiten", "Edit track"),
                                 warnings.join(QLatin1Char('\n')));
    }
    if (!applied.content_changed) return false;

    // One guarded database write, the same path the other editors use.
    const auto root = deviceRoot();
    if (!root) return false;
    setBusy(true);
    try {
        const auto device = ipod::inspect_device(*root);
        (void)ipod::commit_database_edit(device, snapshot_->database->bytes(), applied.bytes);
    } catch (const std::exception& failure) {
        setBusy(false);
        QMessageBox::warning(this, text("Titel bearbeiten", "Edit track"),
                             QString::fromUtf8(failure.what()));
        return false;
    }
    setBusy(false);
    auto message = text("%1 Feld(er) geschrieben.", "%1 field(s) written.")
                       .arg(static_cast<qulonglong>(applied.changed_fields));
    if (!tag_note.isEmpty()) message += QStringLiteral("  ") + tag_note;
    statusBar()->showMessage(message, 8000);
    openDatabase(path(snapshot_->source_path));
    return true;
}


void Window::closeDatabases() {
    // Port-only housekeeping, no menu entry: the reference has no "close" command
    // (podsyncHeader.py:36-48) and forgets a source when the device disappears. The port
    // needs the reset in one place because an ejected device leaves its files open
    // (ejectDevice) and because a vanished source path must fall back to the empty start.
    reader_.cancel(); poll_.stop(); debounce_.stop();
    snapshot_.reset(); candidate_.reset(); host_snapshot_.reset(); device_snapshot_.reset();
    host_filter_ = {}; device_filter_ = {};
    // The parsed ArtworkDB and its thumbnails belong to the device that just closed.
    artwork_catalog_.reset();
    artwork_catalog_key_.clear();
    artwork_cache_.clear();
    invalidateLocalArtwork();
    tracks_->replace({}, {}); sources_->replace({}); pc_sources_->replace({});
    pc_tree_->hide(); tree_->hide();
    // The device page returns to the empty start without its playlist pane.
    device_playlist_mode_ = false; updateDevicePlaylists();
    podcast_poll_.stop(); podcast_progress_->hide(); podcasts_->close(); podcast_root_.clear();
    // A closed catalogue has no show, episode or task left: refreshPodcastViews()
    // empties the lists and greys the podcast buttons and menu entries instead of
    // leaving them clickable.
    refreshPodcastViews();
    podcast_refresh_run_ = PodcastRefresh::none;
    podcast_feeds_->replace({}); podcast_episodes_->replace({}); setPodcastStatus(QString{});
    // A closed catalogue empties the pane's show list: the pane returns to the
    // "Auf diesem PC" categories instead of an empty subscription list.
    showLibraryCategoriesPane();
    podcast_show_row_ = -1;
    opening_ = false; committed_ = {}; requested_ = {}; setBusy(false);
    heading_->clear(); search_->clear(); retranslate(); statusBar()->clearMessage();
    // Closing a database shows no device: the card returns to its empty state
    // (app.py:1346 self.sidebar.clearDeviceInfo()).
    sidebar_snapshot_ = nullptr; sidebar_->clearDeviceInfo();
}

void Window::ejectDevice() {
    if (transfer_->progress().active()) {
        statusBar()->showMessage(text("Warte, bis die iPod-Übertragung abgeschlossen ist.",
                                      "Wait for the iPod transfer to finish."), 5000);
        return;
    }
    const auto root = deviceRootOf(device_snapshot_);
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    const auto label = device_label_.isEmpty() ? QString::fromStdString(root->string()) : device_label_;
    const auto question = text("%1 auswerfen? Danach kannst du das Gerät entfernen.",
                               "Eject %1? You can unplug the device afterwards.").arg(label);
    if (QMessageBox::question(this, text("iPod auswerfen", "Eject iPod"), question) != QMessageBox::Yes)
        return;
    setBusy(true);
    try {
        // Nothing may keep the volume busy: stop the reader first, then hand the
        // drive to the operating system.
        reader_.cancel(); poll_.stop();
        const auto result = ipod::eject_device(*root);
        setBusy(false);
        if (!result.ejected) {
            QMessageBox::warning(this, text("iPod auswerfen", "Eject iPod"), QString::fromStdString(result.message));
            return;
        }
        // A PC collection stays open when just the transfer destination goes away.
        if (snapshot_ && !snapshot_->host_index) closeDatabases();
        else publishBackgroundDevice({});
        statusBar()->showMessage(QString::fromStdString(result.message), 8000);
    } catch (const std::exception& error) {
        setBusy(false);
        QMessageBox::warning(this, text("iPod auswerfen", "Eject iPod"), user_error_text(error, english_));
    }
}
void Window::checkDeviceIntegrity() {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    if (integrity_running_) return;
    integrity_running_ = true;
    integrity_->setEnabled(false);
    setBusy(true);
    statusBar()->showMessage(text("Gerät wird geprüft…", "Checking the device…"));
    integrity_done_ = std::make_shared<std::atomic<bool>>(false);
    integrity_outcome_ = std::make_shared<IntegrityOutcome>();
    integrity_stop_ = std::make_shared<std::stop_source>();
    auto done = integrity_done_;
    auto outcome = integrity_outcome_;
    auto stop = integrity_stop_;
    auto mutex = &integrity_mutex_;
    const auto device_path = *root;
    integrity_thread_ = std::thread([done, outcome, stop, mutex, device_path] {
        IntegrityOutcome result;
        try {
            const auto report = ipod::check_device_integrity(device_path, {}, stop->get_token());
            result.ok = true;
            result.summary = report.summary();
            constexpr std::size_t limit = 12;
            for (const auto& missing : report.missing_files) {
                if (result.details.size() >= limit) break;
                result.details.push_back({IntegrityDetail::Kind::missing_file, missing.title,
                                          missing.location, 0});
            }
            for (const auto& orphan : report.orphan_files) {
                if (result.details.size() >= limit) break;
                result.details.push_back({IntegrityDetail::Kind::orphan_file,
                                          orphan.filename().string(), {}, 0});
            }
            for (const auto& stale : report.stale_mappings) {
                if (result.details.size() >= limit) break;
                result.details.push_back({IntegrityDetail::Kind::stale_mapping, stale.fingerprint,
                                          {}, stale.db_track_id});
            }
            if (report.mapping_rebuild_required && result.details.size() < limit)
                result.details.push_back({IntegrityDetail::Kind::rebuild_required, {}, {}, 0});
        } catch (const std::exception& error) {
            result.ok = false;
            result.error = error.what();
        }
        {
            std::lock_guard lock(*mutex);
            *outcome = std::move(result);
        }
        *done = true;
    });
    integrity_poll_.start();
}
void Window::pollIntegrity() {
    if (!integrity_running_ || !integrity_done_ || !integrity_done_->load()) return;
    integrity_poll_.stop();
    if (integrity_thread_.joinable()) integrity_thread_.join();
    IntegrityOutcome outcome;
    {
        std::lock_guard lock(integrity_mutex_);
        outcome = *integrity_outcome_;
    }
    integrity_running_ = false;
    integrity_done_.reset();
    integrity_outcome_.reset();
    integrity_stop_.reset();
    setBusy(false);
    updateDeviceActions();
    if (!outcome.ok) {
        QMessageBox::warning(this, text("Geräteprüfung", "Device check"), QString::fromStdString(outcome.error));
        return;
    }
    QString message = QString::fromStdString(outcome.summary);
    if (!outcome.details.empty()) {
        message += QStringLiteral("\n\n");
        for (const auto& detail : outcome.details) {
            switch (detail.kind) {
            case IntegrityDetail::Kind::missing_file:
                message += (detail.text.empty() ? text("(ohne Titel)", "(untitled)")
                                                : QString::fromStdString(detail.text)) +
                           QStringLiteral(" — ") + QString::fromStdString(detail.location) +
                           QLatin1Char('\n');
                break;
            case IntegrityDetail::Kind::orphan_file:
                message += QString::fromStdString(detail.text) + QLatin1Char('\n');
                break;
            case IntegrityDetail::Kind::stale_mapping:
                message += QStringLiteral("iOpenPod.json: ") +
                           QString::fromStdString(detail.text) + QStringLiteral(" → ") +
                           QString::number(detail.track_id) + QLatin1Char('\n');
                break;
            case IntegrityDetail::Kind::rebuild_required:
                message += text("iOpenPod.json: braucht einen kontrollierten Neuaufbau",
                                "iOpenPod.json: needs a guarded rebuild") +
                           QLatin1Char('\n');
                break;
            }
        }
        if (outcome.details.size() >= 12)
            message += text("… (gekürzt)", "… (shortened)");
    }
    QMessageBox box(QMessageBox::Information, text("Geräteprüfung", "Device check"), message,
                    QMessageBox::Ok, this);
    box.exec();
    statusBar()->showMessage(QString::fromStdString(outcome.summary), 8000);
}

QString Window::deviceSummary() const {
    const auto root = deviceRoot();
    if (!root) return text("Kein Gerät geöffnet.", "No device open.");
    const auto separator = QStringLiteral(" · ");
    const auto gib = [](std::uintmax_t bytes) {
        return QString::number(static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0), 'f', 1) +
               QStringLiteral(" GB");
    };
    QStringList lines;
    try {
        const auto info = ipod::inspect_device(*root);
        QString model = text("nicht in der Modelltabelle", "not in the model table");
        if (info.model) {
            model = QString::fromStdString(info.model->family);
            if (!info.model->generation.empty())
                model += QLatin1Char(' ') + QString::fromStdString(info.model->generation);
            if (!info.model->capacity.empty())
                model += separator + QString::fromStdString(info.model->capacity);
            if (!info.model->color.empty())
                model += separator + QString::fromStdString(info.model->color);
        }
        lines << text("Modell: ", "Model: ") + model;
        if (!info.identity.model_number.empty())
            lines << text("Modellnummer: ", "Model number: ") +
                         QString::fromStdString(info.identity.model_number);
        if (!info.identity.serial_number.empty())
            lines << text("Seriennummer: ", "Serial number: ") +
                         QString::fromStdString(info.identity.serial_number);
        if (!info.identity.firewire_guid_hex.empty())
            lines << QStringLiteral("FireWire: ") + QString::fromStdString(info.identity.firewire_guid_hex);
        const auto scheme = info.hashing_scheme == 1   ? QStringLiteral("HASH58")
                            : info.hashing_scheme == 2 ? QStringLiteral("HASH72")
                            : info.hashing_scheme == 3 ? QStringLiteral("HASHAB")
                                                       : text("keine", "none");
        lines << text("Signatur: ", "Checksum: ") + scheme;
        lines << text("Datenbank: ", "Database: ") + QString::number(info.database_version) +
                     (info.compressed ? text(" (komprimiert)", " (compressed)") : QString{});
    } catch (const std::exception& error) {
        lines << user_error_text(error, english_);
    }
    std::error_code error;
    const auto space = std::filesystem::space(*root, error);
    if (!error)
        lines << text("Speicher: ", "Storage: ") + gib(space.capacity - space.available) +
                     text(" belegt von ", " used of ") + gib(space.capacity) + text(", ", ", ") +
                     gib(space.available) + text(" frei", " free");
    if (snapshot_) {
        lines << text("Titel: ", "Tracks: ") + QString::number(snapshot_->tracks.size());
        lines << text("Playlists: ", "Playlists: ") + QString::number(snapshot_->playlists.size());
    }
    const auto photos = ipod::read_photo_database(*root);
    if (photos.present) {
        if (!photos.valid)
            lines << text("Fotos: Datenbank nicht lesbar", "Photos: database unreadable");
        else
            lines << text("Fotos: ", "Photos: ") + QString::number(photos.photos.size()) +
                         text(" in ", " in ") + QString::number(photos.albums.size()) +
                         text(" Alben", " albums");
    }
    // EstimatedDeviceTotals the device itself reports (itunes_prefs.py:65-102).
    if (const auto totals = ipod::read_device_totals(*root)) {
        lines << text("Gerätetotals: ", "Device totals: ") +
                     QString::number(totals->total_music_tracks) + text(" Musik, ", " music, ") +
                     QString::number(totals->total_video_tracks) + text(" Video, ", " video, ") +
                     QString::number(totals->total_podcast_tracks) + text(" Podcasts", " podcasts") +
                     text(" · laut iTunesPrefs.plist belegt: ", " · used per iTunesPrefs.plist: ") +
                     gib(static_cast<std::uintmax_t>(std::max<std::int64_t>(0, totals->used_bytes())));
    } else {
        lines << text("Gerätetotals: keine iTunesPrefs.plist", "Device totals: no iTunesPrefs.plist");
    }
    return lines.join(QLatin1Char('\n'));
}

void Window::showDeviceInfo() {
    if (!deviceRoot()) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    QMessageBox box(QMessageBox::Information, text("Geräteinformationen", "Device information"),
                    deviceSummary(), QMessageBox::Ok, this);
    box.exec();
}


ipod::DeviceTotalsInput Window::deviceTotals() const {
    // database_commit.py:215-237 buckets every track by its media type and sums
    // size, whole seconds and count; the port has the category and the duration.
    ipod::DeviceTotalsInput totals;
    if (!snapshot_) return totals;
    for (const auto& track : snapshot_->tracks) {
        const auto seconds = track.duration_ms ? static_cast<std::int64_t>(*track.duration_ms / 1000) : 0;
        switch (track.category) {
        case MediaCategory::podcasts: ++totals.podcast_tracks; totals.podcast_seconds += seconds; break;
        case MediaCategory::audiobooks: ++totals.audiobook_tracks; totals.audiobook_seconds += seconds; break;
        case MediaCategory::tv_shows: ++totals.tv_show_tracks; totals.tv_show_seconds += seconds; break;
        case MediaCategory::videos: ++totals.music_video_tracks; totals.music_video_seconds += seconds; break;
        case MediaCategory::movies: ++totals.video_tracks; totals.video_seconds += seconds; break;
        default: ++totals.track_count; totals.total_music_seconds += seconds; break;
        }
    }
    return totals;
}

void Window::refreshSyncPlan() {
    auto* label = findChild<QLabel*>(QStringLiteral("syncPlanText"));
    if (!label) return;
    const auto root = deviceRoot();
    if (!root || !podcasts_ || !podcasts_->opened() || !snapshot_ || !snapshot_->database) {
        label->setText(text("Kein Gerät geöffnet.", "No device open."));
        return;
    }
    // Same inputs as "Ablage anwenden…": the device tracks, the subscriptions and
    // the volume's free space. Nothing is written here.
    const auto time = read_device_time(*root, snapshot_->source_path);
    const auto tracks = read_device_podcast_tracks(*snapshot_->database, time);
    std::error_code error;
    const auto space = std::filesystem::space(*root, error);
    const auto free_bytes = error ? 0 : static_cast<std::uint64_t>(space.available);
    const auto plan = plan_podcast_sync(podcasts_->feeds(), tracks,
                                        static_cast<std::int64_t>(std::time(nullptr)), free_bytes);
    QStringList lines{QString::fromStdString(sync_plan_summary(plan, english_))};
    if (plan.empty()) lines << text("Die Ablage-Regeln ändern nichts.", "The storage rules change nothing.");
    for (const auto& line : sync_plan_lines(plan, english_)) lines << QString::fromStdString(line);
    label->setText(lines.join(QLatin1Char('\n')));
}
void Window::refreshLibrarySyncControls() {
    const auto root = deviceRoot();
    // The preview needs an opened device database, not a PC index.
    const bool usable = root && snapshot_ && snapshot_->database && !snapshot_->host_index &&
                        transfer_ && !transfer_->progress().active();
    if (library_sync_mode_) library_sync_mode_->setEnabled(usable);
    if (library_sync_button_) library_sync_button_->setEnabled(usable);
    auto* hint = findChild<QLabel*>(QStringLiteral("librarySyncHint"));
    if (!hint) return;
    if (!usable) {
        hint->setText(text("Die Bibliotheks-Vorschau braucht ein geöffnetes Gerät.",
                           "The library preview needs an open device."));
        return;
    }
    QString error;
    const auto key = device_policy_key(*root, error);
    if (key.isEmpty()) {
        hint->setText(error);
        return;
    }
    SyncPolicyStore store(sync_policy_database_path(settings_store_.directory()));
    if (!store.open(error)) {
        hint->setText(error);
        return;
    }
    const auto policy = store.get(key);
    // The combo shows the stored mode; the guard keeps the signal from writing
    // the value back while the row is being filled.
    if (library_sync_mode_) {
        const QSignalBlocker blocker(library_sync_mode_);
        const int index = policy.music == SyncMode::mirror ? 1
                          : (policy.music == SyncMode::session ? 2 : 0);
        library_sync_mode_->setCurrentIndex(index);
    }
    const auto mode = policy.music == SyncMode::mirror ? text("Spiegeln", "mirror")
                    : policy.music == SyncMode::session ? text("Sitzung", "session")
                    : text("Manuell", "manual");
    hint->setText(text("Gerät: %1 · Modus: %2 · Ordner: %3",
                       "Device: %1 · mode: %2 · folders: %3")
                      .arg(key, mode)
                      .arg(static_cast<qulonglong>(policy.folders.size())));
}

void Window::showLibrarySyncReview() {
    const auto reviewed = snapshot_;
    QString error;
    auto outcome = librarySyncPreview(&error);
    if (!outcome) {
        if (!error.isEmpty()) {
            const auto open = deviceRoot() && snapshot_ && snapshot_->database;
            if (open) QMessageBox::information(this, text("Bibliotheks-Sync", "Library sync"), error);
            else statusBar()->showMessage(error, 6000);
        }
        return;
    }
    if (!showLibrarySyncDialog(*outcome)) return;
    if (snapshot_ != reviewed) {
        QMessageBox::warning(this, text("Bibliotheks-Sync", "Library sync"),
            text("Die Ansicht hat sich geändert. Bitte den Sync erneut prüfen.",
                 "The view changed. Review the sync again."));
        return;
    }
    QString apply_error;
    if (!applyLibrarySync(plan_library_sync_actions(outcome->review), &apply_error) &&
        !apply_error.isEmpty()) {
        QMessageBox::warning(this, text("Bibliotheks-Sync", "Library sync"), apply_error);
    }
}

bool Window::applyLibrarySync(const LibrarySyncActions& actions, QString* error) {
    if (error) error->clear();
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return false;
    }
    if (actions.empty()) {
        if (error) *error = text("Der Plan ändert nichts.", "The plan changes nothing.");
        return false;
    }
    if (transfer_->progress().active() || busy_) {
        if (error) *error = text("Es läuft bereits eine Übertragung.",
                                 "A transfer is already running.");
        return false;
    }
    try {
        transfer_->start_reviewed(*root, actions, snapshot_->database);
    } catch (const std::exception& failure) {
        if (error) *error = user_error_text(failure, english_);
        return false;
    }
    beginTransferProgress(path(snapshot_->source_path), static_cast<int>(actions.add_files.size()));
    return true;
}

namespace {

// The playlist folder entries of the settings file (media_folders.py:20-32).
std::vector<MediaFolderEntry> playlist_folder_entries(const QJsonArray& stored) {
    std::vector<MediaFolderEntry> roots;
    for (const auto& entry : normalize_media_folder_entries(stored))
        if (entry.mediaTypes.contains(QStringLiteral("playlists"))) roots.push_back(entry);
    return roots;
}

// Maps the PC media paths of the discovered playlists to device track ids by
// file name: the device stores ":iPod_Control:Music:F00:Name.mp3", the playlist
// file names the PC file. A name that matches more than one device track is
// ambiguous and stays unmapped rather than guessing.
std::map<std::string, std::uint32_t> playlist_source_map(
    const ipod::DatabaseContent& database, const std::vector<std::string>& media_paths) {
    std::map<std::string, std::uint32_t> result;
    if (media_paths.empty()) return result;
    // Device file name -> track id; ambiguous names are dropped.
    std::map<std::string, std::uint32_t> by_name;
    std::set<std::string> ambiguous;
    // Discovery uses case-folded stable path keys. Device locations can retain
    // the original spelling, so both sides need the same filename identity.
    const auto name_key = [](const std::string& name) {
        return QString::fromStdString(name).toCaseFolded().toStdString();
    };
    for (const auto& track : database.tracks) {
        std::string location;
        for (const auto& object : track.metadata)
            if (object.type && *object.type == 2 && object.text) { location = *object.text; break; }
        if (location.empty()) continue;
        const auto colon = location.find_last_of(':');
        const auto name = name_key(colon == std::string::npos ? location : location.substr(colon + 1));
        if (name.empty()) continue;
        const auto value = database.field(track.chunk, "track_id");
        if (!value || !std::holds_alternative<std::uint64_t>(*value)) continue;
        const auto id = static_cast<std::uint32_t>(std::get<std::uint64_t>(*value));
        if (by_name.find(name) != by_name.end()) ambiguous.insert(name);
        by_name[name] = id;
    }
    std::map<std::string, const std::string*> pc_by_name;
    for (const auto& path : media_paths) {
        const auto slash = path.find_last_of("\\/");
        const auto name = name_key(slash == std::string::npos ? path : path.substr(slash + 1));
        if (!pc_by_name.emplace(name, &path).second) ambiguous.insert(name);
    }
    for (const auto& [name, path] : pc_by_name) {
        if (ambiguous.count(name)) continue;
        const auto found = by_name.find(name);
        if (found != by_name.end()) result[*path] = found->second;
    }
    return result;
}

} // namespace

void Window::refreshPlaylistSyncControls() {
    const auto root = deviceRoot();
    const bool usable = !busy_ && !playlist_scan_active_ && root && snapshot_ && snapshot_->database && !snapshot_->host_index &&
                        transfer_ && !transfer_->progress().active();
    if (playlist_sync_scope_) playlist_sync_scope_->setEnabled(usable);
    if (playlist_sync_button_) playlist_sync_button_->setEnabled(usable);
    // "Ausgewählte Playlist übertragen…" uses the same path (podsyncHeader.py:243).
    if (playlist_transfer_) playlist_transfer_->setEnabled(usable);
    auto* hint = findChild<QLabel*>(QStringLiteral("playlistSyncHint"));
    if (!hint) return;
    if (!usable) {
        hint->setText(text("Die Playlist-Vorschau braucht ein geöffnetes Gerät.",
                           "The playlist preview needs an open device."));
        return;
    }
    const auto roots = playlist_folder_entries(settings_store_.mediaFolders());
    if (roots.empty()) {
        hint->setText(text("Keine Ordner mit dem Medientyp „Playlists“ konfiguriert.",
                           "No folders with the \"playlists\" media type configured."));
        return;
    }
    if (playlist_sync_restrict_)
        hint->setText(text("%1 Ordner mit Playlists konfiguriert — Auswahl: %2 Playlist(s).",
                           "%1 folder(s) with playlists configured — selection: %2 playlist(s).")
                          .arg(static_cast<qulonglong>(roots.size()))
                          .arg(static_cast<qulonglong>(playlist_sync_selection_.size())));
    else
        hint->setText(text("%1 Ordner mit Playlists konfiguriert.",
                           "%1 folder(s) with playlists configured.")
                          .arg(static_cast<qulonglong>(roots.size())));
}

bool Window::showPlaylistSyncDialog(const SyncPlaylistPlan& plan) {
    const auto source = snapshot_;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("playlistSyncDialog"));
    dialog.setWindowTitle(text("Playlist-Vorschau", "Playlist preview"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(12);
    auto* changes = new QListWidget(&dialog);
    changes->setObjectName(QStringLiteral("playlistSyncChanges"));
    changes->setAccessibleName(text("Playlists", "Playlists"));
    auto* rows = new QPlainTextEdit(&dialog);
    rows->setObjectName(QStringLiteral("playlistSyncRows"));
    rows->setAccessibleName(text("Änderungen an der Playlist", "Playlist changes"));
    rows->setReadOnly(true);
    layout->addWidget(changes);
    layout->addWidget(rows, 1);
    dialog.resize(710, 390);

    QHash<quint32, const LibraryTrack*> tracks;
    tracks.reserve(static_cast<qsizetype>(source->tracks.size()));
    for (const auto& track : source->tracks) tracks.insert(track.id, &track);
    QHash<quint64, const LibraryPlaylist*> previous;
    for (const auto& playlist : source->playlists) previous.insert(playlist.id, &playlist);
    const auto trackName = [&](quint32 id) {
        const auto* track = tracks.value(id);
        if (track && track->title && !track->title->empty()) {
            const auto title = QString::fromStdString(*track->title);
            if (track->artist && !track->artist->empty())
                return title + QStringLiteral(" — ") + QString::fromStdString(*track->artist);
            return title;
        }
        return text("Titel #%1", "Track #%1").arg(id);
    };
    struct ReviewRow {
        const PlannedPlaylist* desired;
        const DevicePlaylistFacts* removed;
        bool held;
    };
    std::vector<ReviewRow> entries;
    const auto addRow = [&](const std::string& title, const QString& action, ReviewRow entry) {
        changes->addItem(action + QStringLiteral(" · ") + QString::fromStdString(title));
        entries.push_back(entry);
    };
    for (const auto& row : plan.toAdd) addRow(row.title, text("Hinzufügen", "Add"), {&row, nullptr, false});
    for (const auto& row : plan.toEdit) addRow(row.title, text("Ändern", "Edit"), {&row, nullptr, false});
    for (const auto& row : plan.toRemove)
        addRow(row.title, text("Playlist entfernen", "Remove playlist"), {nullptr, &row, false});
    for (const auto& row : plan.held)
        addRow(row.title, text("Zurückgestellt", "On hold"), {&row, nullptr, true});
    changes->setMaximumHeight(std::min(5, changes->count()) * std::max(28, changes->sizeHintForRow(0)));
    connect(changes, &QListWidget::currentRowChanged, &dialog, [&](int index) {
        if (index < 0 || static_cast<size_t>(index) >= entries.size()) return;
        const auto& [desired, removed, held] = entries[index];
        QStringList lines;
        if (removed) {
            lines << text("Diese Playlist wird vom iPod entfernt. Die Mediendateien bleiben erhalten.",
                          "This playlist will be removed from the iPod. Its media files will be kept.");
            for (const auto id : removed->trackIds) lines << trackName(id);
        } else if (held) {
            lines << (desired->isNew ? text("Diese Playlist wird nicht angelegt.", "This playlist will not be created.")
                                     : text("Die Playlist auf dem iPod bleibt erhalten.", "The playlist on the iPod will be kept."));
            if (desired->totalEntries == 0)
                lines << text("Die Quelldatei enthält keine lokalen Titel.", "The source file contains no local tracks.");
        } else {
            lines << text("Reihenfolge auf dem iPod (%1)", "Track order on the iPod (%1)").arg(desired->items.size());
            QHash<quint32, int> remaining;
            size_t position = 0;
            for (const auto& item : desired->items) {
                ++remaining[item.dbTrackId];
                const auto name = item.dbTrackId ? trackName(item.dbTrackId) : QString::fromStdString(item.sourcePath);
                lines << QStringLiteral("%1. %2").arg(++position).arg(name);
            }
            if (const auto* old = previous.value(desired->playlistId)) {
                QStringList removedTitles;
                for (const auto id : old->track_ids) {
                    if (remaining.value(id) > 0) --remaining[id];
                    else removedTitles << trackName(id);
                }
                if (!removedTitles.isEmpty())
                    lines << QString{} << text("Aus der Playlist entfernt", "Removed from the playlist") << removedTitles;
            }
        }
        if (desired && !desired->skippedPaths.empty()) {
            lines << QString{} << text("Nicht zugeordnete Einträge (%1)", "Unmatched entries (%1)").arg(desired->skippedPaths.size());
            for (const auto& path : desired->skippedPaths) lines << QString::fromStdString(path);
        }
        rows->setPlainText(lines.join(QLatin1Char('\n')));
    });
    changes->setCurrentRow(0);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    if (!plan.empty()) {
        auto* apply = buttons->addButton(text("Jetzt anwenden", "Apply now"), QDialogButtonBox::AcceptRole);
        apply->setObjectName(QStringLiteral("playlistSyncApply"));
        apply->setAutoDefault(false);
        connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
    }
    buttons->button(QDialogButtonBox::Close)->setDefault(true);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    return dialog.exec() == QDialog::Accepted && !plan.empty();
}

void Window::applyPlaylistSyncScope(SyncPlaylistPlannerInput* input) const {
    if (!input || !playlist_sync_restrict_) return;
    input->restrictToSelection = true;
    input->selectedPlaylistSourceKeys = playlist_sync_selection_;
}

bool Window::showPlaylistSelectionDialog(const SyncPlaylistDiscovery& discovery) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("playlistSyncSelectDialog"));
    dialog.setWindowTitle(text("Playlists auswählen", "Choose playlists"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(12, 8, 12, 8); layout->setSpacing(6);
    auto* list = new QListWidget;
    list->setObjectName(QStringLiteral("playlistSyncSelectList"));
    list->setMinimumSize(540, 300);
    // Without a remembered answer everything starts checked, like the reference
    // selective browser, which begins with the whole tree selected.
    const bool remembered = playlist_sync_restrict_;
    for (const auto& playlist : discovery.playlists) {
        const auto key = QString::fromStdString(playlist.source_path);
        // The path is a stable key: absolute, lower-cased, backslash-separated.
        // The last two components still name the file and its folder.
        const auto parts = key.split(QLatin1Char('\\'), Qt::SkipEmptyParts);
        const auto tail = parts.size() >= 2
                              ? parts.mid(parts.size() - 2).join(QLatin1Char('\\'))
                              : key;
        auto* item = new QListWidgetItem(QStringLiteral("%1  —  %2")
                                             .arg(QString::fromStdString(playlist.title), tail));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setData(Qt::UserRole, key);
        item->setToolTip(key);
        item->setCheckState(!remembered || playlist_sync_selection_.count(playlist.source_path)
                                ? Qt::Checked
                                : Qt::Unchecked);
        list->addItem(item);
    }
    layout->addWidget(list, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* all = new QPushButton(text("Alle", "All"));
    all->setObjectName(QStringLiteral("playlistSyncSelectAll"));
    buttons->addButton(all, QDialogButtonBox::ResetRole);
    auto* none = new QPushButton(text("Keine", "None"));
    none->setObjectName(QStringLiteral("playlistSyncSelectNone"));
    buttons->addButton(none, QDialogButtonBox::ResetRole);
    auto* accept = new QPushButton(text("Übernehmen", "Use selection"));
    accept->setObjectName(QStringLiteral("playlistSyncSelectAccept"));
    buttons->addButton(accept, QDialogButtonBox::AcceptRole);
    const auto set_all = [list](Qt::CheckState state) {
        for (int row = 0; row < list->count(); ++row) list->item(row)->setCheckState(state);
    };
    connect(all, &QPushButton::clicked, list, [set_all]() { set_all(Qt::Checked); });
    connect(none, &QPushButton::clicked, list, [set_all]() { set_all(Qt::Unchecked); });
    connect(accept, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return false;
    playlist_sync_selection_.clear();
    for (int row = 0; row < list->count(); ++row) {
        const auto* item = list->item(row);
        if (item->checkState() == Qt::Checked)
            playlist_sync_selection_.insert(item->data(Qt::UserRole).toString().toStdString());
    }
    playlist_sync_restrict_ = true;
    return true;
}

SyncPlaylistDiscovery Window::scanPlaylists(const std::vector<MediaFolderEntry>& roots) {
    playlist_scan_active_ = true;
    refreshPlaylistSyncControls();
    const auto reset = qScopeGuard([this] {
        playlist_scan_active_ = false;
        refreshPlaylistSyncControls();
    });
    std::stop_source stop;
    QProgressDialog dialog(text("Playlists werden gelesen…", "Reading playlist files…"),
                           text("Abbrechen", "Cancel"), 0, 0, this);
    dialog.setObjectName(QStringLiteral("playlistSyncProgress"));
    dialog.setWindowTitle(text("Playlist-Sync", "Playlist sync"));
    dialog.setWindowModality(Qt::WindowModal);
    dialog.setMinimumDuration(400);
    dialog.setAutoClose(false);
    dialog.setAutoReset(false);
    connect(&dialog, &QProgressDialog::canceled, &dialog, [&stop]() { stop.request_stop(); });
    struct Progress { bool entries = false; std::size_t done = 0, total = 0; };
    Progress latest;
    std::mutex mutex;
    auto task = std::async(std::launch::async, [&] {
        return discover_sync_playlist_files(roots, true, stop.get_token(),
            [&](std::string_view stage, std::size_t done, std::size_t total) {
                const std::lock_guard lock(mutex);
                latest = {stage == "entries", done, total};
            });
    });
    QEventLoop wait;
    QTimer poll;
    connect(&poll, &QTimer::timeout, &wait, [&] {
        if (task.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            wait.quit();
            return;
        }
        if (stop.stop_requested()) return;
        Progress current;
        { const std::lock_guard lock(mutex); current = latest; }
        if (!current.total) return;
        const auto label = current.entries ? text("Playlist-Einträge werden geprüft…", "Checking playlist entries…")
                                           : text("Playlists werden gelesen…", "Reading playlist files…");
        if (dialog.labelText() != label) dialog.setLabelText(label);
        const int percent = static_cast<int>(100.0 * current.done / current.total);
        if (dialog.maximum() != 100) dialog.setRange(0, 100);
        if (dialog.value() != percent) dialog.setValue(percent);
    });
    QTimer::singleShot(400, &dialog, [&] { if (!stop.stop_requested()) dialog.show(); });
    poll.start(30);
    wait.exec();
    poll.stop();
    auto discovery = task.get();
    if (stop.stop_requested()) {
        discovery.incomplete = true;
        discovery.unreadable_path.clear();
    }
    return discovery;
}

void Window::showPlaylistSyncReview() {
    if (playlist_scan_active_ || busy_ || transfer_->progress().active()) return;
    QString apply_error;
    try {
        applyPlaylistSync(&apply_error);
    } catch (const std::exception& failure) {
        apply_error = QString::fromUtf8(failure.what());
    }
    if (!apply_error.isEmpty())
        QMessageBox::warning(this, text("Playlist-Sync", "Playlist sync"), apply_error);
}

bool Window::applyPlaylistSync(QString* error) {
    if (error) error->clear();
    if (playlist_scan_active_) {
        if (error) *error = text("Der Ordner-Scan läuft noch.", "The folder scan is still running.");
        return false;
    }
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return false;
    }
    if (transfer_->progress().active() || busy_) {
        if (error) *error = text("Es läuft bereits eine Übertragung.",
                                 "A transfer is already running.");
        return false;
    }
    // Discover once, then confirm and commit this exact plan. Re-planning after
    // confirmation could introduce playlist removals the user never approved.
    const auto source = snapshot_;
    const auto roots = playlist_folder_entries(settings_store_.mediaFolders());
    if (roots.empty()) {
        if (error) *error = text("Keine Ordner mit dem Medientyp „Playlists“ konfiguriert.",
                                 "No folders with the \"playlists\" media type configured.");
        return false;
    }
    const bool selection_only = playlist_sync_scope_ && playlist_sync_scope_->currentIndex() == 1;
    const auto discovery = scanPlaylists(roots);
    if (discovery.incomplete) {
        if (error && !discovery.unreadable_path.empty())
            *error = text("Die Playlist-Quelle konnte nicht vollständig gelesen werden.\n%1",
                          "The playlist source could not be read completely.\n%1")
                         .arg(QString::fromStdString(discovery.unreadable_path));
        return false;
    }
    if (discovery.playlists.empty()) {
        if (error) *error = text("Keine Playlist-Dateien gefunden.", "No playlist files found.");
        return false;
    }
    if (selection_only) {
        if (!showPlaylistSelectionDialog(discovery) || playlist_sync_selection_.empty()) return false;
    } else {
        playlist_sync_restrict_ = false;
        playlist_sync_selection_.clear();
    }
    if (snapshot_ != source || busy_ || transfer_->progress().active()) {
        if (error) *error = text("Der iPod wurde geändert. Bitte die Playlist-Vorschau erneut öffnen.",
                                 "The iPod changed. Open the playlist preview again.");
        return false;
    }
    SyncPlaylistPlannerInput input;
    input.discovery = &discovery;
    input.existingPlaylists = read_device_playlists(*source->database);
    input.sourcePathToDbTrackId = playlist_source_map(*source->database, discovery.media_paths);
    for (const auto& path : discovery.media_paths) input.validSourcePaths.insert(path);
    applyPlaylistSyncScope(&input);
    const auto plan = build_sync_playlist_plan(input);
    if (plan.empty() && plan.held.empty()) {
        if (error) *error = text("Der Plan ändert nichts.", "The plan changes nothing.");
        return false;
    }
    if (!showPlaylistSyncDialog(plan)) return false;
    if (snapshot_ != source || busy_ || transfer_->progress().active()) {
        if (error) *error = text("Der iPod wurde geändert. Bitte die Playlist-Vorschau erneut öffnen.",
                                 "The iPod changed. Open the playlist preview again.");
        return false;
    }
    // Playlist-only edits use the database route: no media file is removed,
    // and the reviewed source must still match under the device writer lock.
    std::optional<SyncPlaylistCommitDraft> draft;
    try {
        setBusy(true);
        const auto reset = qScopeGuard([this] { setBusy(false); });
        draft = run_background_operation(this, text("Playlists werden gespeichert…", "Saving playlists…"),
            [source, root = *root, plan] {
                SyncPlaylistCommitInput commit_input;
                commit_input.database = source->database.get();
                commit_input.plan = &plan;
                commit_input.databaseId = static_cast<std::uint32_t>(source->database->index.database_id);
                commit_input.timestampUnix = static_cast<std::int64_t>(std::time(nullptr));
                commit_input.deviceTime = read_device_time(root, source->source_path);
                for (const auto& dataset : source->database->index.datasets)
                    if (dataset.type == 3) { commit_input.mirrorIntoDataset3 = true; break; }
                auto draft = build_sync_playlist_commit(commit_input);
                if (draft && draft->skipped == 0)
                    (void)ipod::commit_database_edit(ipod::inspect_device(root), source->database->bytes(), draft->database);
                return draft;
            });
    } catch (const std::exception& failure) {
        if (error) *error = QString::fromUtf8(failure.what());
        return false;
    }
    if (!draft) {
        if (error) *error = text("Der Datenbank-Entwurf konnte nicht gebaut werden.",
                                 "The database draft could not be built.");
        return false;
    }
    if (draft->skipped) {
        if (error) *error = text("Die Playlist-Änderungen konnten nicht vollständig vorbereitet werden. Es wurde nichts gespeichert.",
                                 "The playlist changes could not be prepared completely. Nothing was saved.");
        return false;
    }
    statusBar()->showMessage(text("%1 hinzugefügt, %2 bearbeitet, %3 entfernt.",
                                 "%1 added, %2 edited, %3 removed.")
                                .arg(static_cast<qulonglong>(draft->added.size()))
                                .arg(static_cast<qulonglong>(draft->edited.size()))
                                .arg(static_cast<qulonglong>(draft->removed.size())), 6000);
    openDatabase(path(source->source_path));
    return true;
}

TagProfile Window::ipodProfile() const {
    // The profile of the open device: family and generation come from SysInfo,
    // SQLite from the iTunes Library.itlp directory, shuffle from the family.
    const auto root = deviceRoot();
    if (!root) return ipod_tag_profile({}, {}, false, false);
    const auto device = ipod::inspect_device(*root);
    const auto family = device.model ? device.model->family : std::string{};
    const auto generation = device.model ? device.model->generation : std::string{};
    std::error_code directory_error;
    const bool uses_sqlite = std::filesystem::is_directory(
                                 *root / "iPod_Control" / "iTunes" / "iTunes Library.itlp",
                                 directory_error) && !directory_error;
    const bool is_shuffle = family.find("shuffle") != std::string::npos;
    return ipod_tag_profile(family, generation, uses_sqlite, is_shuffle);
}

void Window::showTagNormalization() {
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        statusBar()->showMessage(text("Kein Gerät geöffnet.", "No device open."), 6000);
        return;
    }
    const auto profile = ipodProfile();
    const auto scanned = read_tag_scan_tracks(*snapshot_->database);
    const auto suggestion = suggest_ipod_library_tag_fixes(scanned, profile);
    // The sidebar row shows the counts the reference would show.
    sidebar_->setTagFixesAvailable(!scanned.empty());
    sidebar_->setTagFixCount(static_cast<int>(suggestion.changed_field_count()),
                             static_cast<int>(suggestion.changed_track_count()));
    if (suggestion.changes_by_index.empty()) {
        QMessageBox::information(this, text("Tags normalisieren", "Normalize tags"),
                                 text("Keine iPod-spezifischen Tag-Korrekturen gefunden.",
                                      "No iPod-specific tag fixes were found."));
        return;
    }
    if (!showTagNormalizationDialog(suggestion)) return;
    // Apply the accepted changes as one database draft.
    const auto applied = apply_ipod_tag_fixes(*snapshot_->database, scanned, suggestion);
    if (!applied.draft.content_changed) {
        statusBar()->showMessage(text("Der Plan ändert nichts.", "The plan changes nothing."), 6000);
        return;
    }
    setBusy(true);
    try {
        const auto info = ipod::inspect_device(*root);
        (void)ipod::commit_database_edit(info, snapshot_->database->bytes(), applied.draft.bytes);
    } catch (const std::exception& failure) {
        setBusy(false);
        QMessageBox::warning(this, text("Tags normalisieren", "Normalize tags"),
                             QString::fromUtf8(failure.what()));
        return;
    }
    setBusy(false);
    statusBar()->showMessage(text("%1 Feld(er) in %2 Titel(n) normalisiert.",
                                 "%1 field(s) in %2 track(s) normalized.")
                                .arg(static_cast<qulonglong>(suggestion.changed_field_count()))
                                .arg(static_cast<qulonglong>(suggestion.changed_track_count())), 6000);
    openDatabase(path(snapshot_->source_path));
}

bool Window::showTagNormalizationDialog(const TagFixSuggestion& suggestion) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("tagNormalizeDialog"));
    dialog.setWindowTitle(text("Tags normalisieren", "Normalize iPod Tags"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(12, 8, 12, 8); layout->setSpacing(6);
    auto* summary = new QLabel(text("Profil: %1 — %2 Änderung(en) an %3 Titel(n).",
                                    "Profile: %1 — %2 edit(s) across %3 track(s).")
                                   .arg(QString::fromStdString(suggestion.profile.label))
                                   .arg(static_cast<qulonglong>(suggestion.changed_field_count()))
                                   .arg(static_cast<qulonglong>(suggestion.changed_track_count())));
    summary->setObjectName(QStringLiteral("tagNormalizeSummary"));
    summary->setTextFormat(Qt::PlainText); summary->setWordWrap(true);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(summary);
    // Every edit with track position, field key and the new value.
    QStringList lines;
    for (const auto& [index, changes] : suggestion.changes_by_index) {
        for (const auto& [field, value] : changes.text) {
            const auto key = tag_field_key(field);
            lines << QStringLiteral("#%1 %2 = %3")
                         .arg(static_cast<qulonglong>(index + 1))
                         .arg(QString::fromUtf8(key.data(), static_cast<int>(key.size())))
                         .arg(QString::fromStdString(value));
        }
        if (changes.compilation_flag.has_value())
            lines << QStringLiteral("#%1 compilation_flag = 1").arg(static_cast<qulonglong>(index + 1));
    }
    auto* rows = new QPlainTextEdit(lines.join(QLatin1Char('\n')));
    rows->setObjectName(QStringLiteral("tagNormalizeRows"));
    rows->setReadOnly(true); rows->setMinimumSize(520, 280);
    layout->addWidget(rows, 1);
    if (!suggestion.warnings.empty()) {
        QStringList warnings;
        for (const auto& warning : suggestion.warnings) warnings << QString::fromStdString(warning);
        auto* warning_label = new QLabel(warnings.join(QStringLiteral(" · ")));
        warning_label->setObjectName(QStringLiteral("tagNormalizeWarnings"));
        warning_label->setTextFormat(Qt::PlainText); warning_label->setWordWrap(true);
        warning_label->setEnabled(false);
        layout->addWidget(warning_label);
    }
    auto* note = new QLabel(text("Die Änderungen werden als eine Datenbank-Schreibung übernommen "
                                 "(Sicherung inklusive).",
                                 "The edits are written as one database commit (backup included)."));
    note->setObjectName(QStringLiteral("tagNormalizeNote"));
    note->setTextFormat(Qt::PlainText); note->setWordWrap(true); note->setEnabled(false);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* apply = new QPushButton(text("Jetzt anwenden", "Apply now"));
    apply->setObjectName(QStringLiteral("tagNormalizeApply"));
    buttons->addButton(apply, QDialogButtonBox::AcceptRole);
    bool confirmed = false;
    connect(apply, &QPushButton::clicked, &dialog, [&dialog, &confirmed]() {
        confirmed = true;
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog.exec();
    return confirmed;
}

std::optional<LibrarySyncOutcome> Window::librarySyncPreview(QString* error) {
    if (error) error->clear();
    const auto root = deviceRoot();
    if (!root || !snapshot_ || !snapshot_->database || snapshot_->host_index) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return std::nullopt;
    }
    QString key_error;
    const auto key = device_policy_key(*root, key_error);
    if (key.isEmpty()) {
        if (error) *error = key_error;
        return std::nullopt;
    }
    SyncPolicyStore store(sync_policy_database_path(settings_store_.directory()));
    if (!store.open(key_error)) {
        if (error) *error = key_error;
        return std::nullopt;
    }
    auto policy = store.get(key);
    if (policy.folders.empty())
        policy.folders = normalize_media_folder_entries(settings_store_.mediaFolders());
    if (library_sync_mode_) {
        policy.music = library_sync_mode_->currentIndex() == 1
                           ? SyncMode::mirror
                           : (library_sync_mode_->currentIndex() == 2 ? SyncMode::session
                                                                     : SyncMode::manual);
    }
    LibrarySyncRequest request;
    request.policy = policy;
    request.deviceKey = key;
    request.devicePath = QString::fromStdString(root->string());
    try {
        const auto database = snapshot_->database;
        auto session = library_session_;
        LibrarySyncOutcome outcome;
        if (policy.music == SyncMode::manual) {
            outcome = build_library_sync(request, *database, session);
        } else {
            QProgressDialog progress(text("Sync-Vorschau wird berechnet…", "Preparing sync preview…"),
                                    text("Abbrechen", "Cancel"), 0, 0, this);
            progress.setWindowModality(Qt::WindowModal);
            std::stop_source cancel;
            const auto stop = cancel.get_token();
            auto job = std::async(std::launch::async, [&] {
                LibrarySyncOutcome result;
                if (policy.music == SyncMode::session && !session.observe(policy.folders, true, result.error))
                    return result;
                return build_library_sync(request, *database, session, stop);
            });
            QTimer ready;
            connect(&ready, &QTimer::timeout, &progress, [&] {
                if (job.wait_for(std::chrono::seconds(0)) == std::future_status::ready) progress.accept();
            });
            ready.start(25);
            if (progress.exec() != QDialog::Accepted) cancel.request_stop();
            ready.stop();
            outcome = job.get();
            if (stop.stop_requested()) return std::nullopt;
            if (outcome.ok()) library_session_ = std::move(session);
        }
        if (!outcome.ok()) {
            if (error) *error = outcome.error;
            return std::nullopt;
        }
        return outcome;
    } catch (const std::exception& failure) {
        if (error) *error = QString::fromUtf8(failure.what());
        return std::nullopt;
    }
}

bool Window::showSyncSettingsDialog(QString* error) {
    if (error) error->clear();
    const auto device = device_snapshot_;
    const auto root = deviceRootOf(device);
    if (!root || !device || !device->database || busy_) {
        if (error) *error = text("Kein Gerät geöffnet.", "No device open.");
        return false;
    }
    QString key_error;
    const auto key = device_policy_key(*root, key_error);
    if (key.isEmpty()) {
        if (error) *error = key_error;
        return false;
    }
    SyncPolicyStore store(sync_policy_database_path(settings_store_.directory()));
    if (!store.open(key_error)) {
        if (error) *error = key_error;
        return false;
    }
    auto policy = store.get(key);
    if (policy.folders.empty())
        policy.folders = normalize_media_folder_entries(settings_store_.mediaFolders());
    SyncSettingsDialog dialog(policy, settings_store_.mediaFolders(), english_,
                              [this] {
                                  QString start = QDir::homePath();
                                  for (const auto& value : settings_store_.mediaFolders()) {
                                      const auto directory =
                                          value.toObject().value(QStringLiteral("directory")).toString();
                                      if (!directory.isEmpty() && QDir(directory).exists()) {
                                          start = directory;
                                          break;
                                      }
                                  }
                                  return QFileDialog::getExistingDirectory(this, text("Ordner hinzufügen…", "Add folder…"), start);
                              },
                              this);
    if (dialog.exec() != QDialog::Accepted) return false;
    const auto accepted = dialog.policy();
    QString save_error;
    if (!store.save(key, accepted, save_error)) {
        if (error) *error = save_error;
        return false;
    }
    settings_store_.setMediaFolders(dialog.folders());
    commitSettings();
    // A "session" policy observes its folders from the moment it is saved
    // (sync_policy.py:109-134); newly picked folders join the baseline now.
    QString session_error;
    const bool session_ok = library_session_.observe(
        normalize_media_folder_entries(settings_store_.mediaFolders()), true, session_error);
    if (!session_ok && (accepted.music == SyncMode::session || accepted.podcasts == PodcastMode::session)) {
        if (error) *error = session_error;
        return false;
    }
    refreshLibrarySyncControls();
    refreshSyncPlan();
    return true;
}

bool Window::showLibrarySyncDialog(const LibrarySyncOutcome& outcome) {
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("librarySyncDialog"));
    dialog.setWindowTitle(text("Sync-Vorschau", "Sync preview"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(12, 8, 12, 8); layout->setSpacing(6);
    auto* summary = new QLabel(review_summary(outcome.review, english_));
    summary->setObjectName(QStringLiteral("librarySyncSummary"));
    summary->setTextFormat(Qt::PlainText); summary->setWordWrap(true);
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(summary);
    const auto lines = review_lines(outcome.review, english_);
    auto* rows = new QPlainTextEdit(QStringList(lines.begin(), lines.end()).join(QLatin1Char('\n')));
    rows->setObjectName(QStringLiteral("librarySyncRows"));
    rows->setReadOnly(true); rows->setMinimumSize(520, 240);
    layout->addWidget(rows, 1);
    const auto destructive = review_destructive_actions(outcome.review, english_);
    if (!destructive.isEmpty()) {
        auto* warning = new QLabel(text("Bestehende Inhalte betroffen:", "Existing content affected:") +
                                   QLatin1Char(' ') + destructive.join(QStringLiteral(" · ")));
        warning->setObjectName(QStringLiteral("librarySyncDestructive"));
        warning->setTextFormat(Qt::PlainText); warning->setWordWrap(true);
        layout->addWidget(warning);
    }
    if (!outcome.unreadable.isEmpty()) {
        auto* unreadable = new QLabel(text("%1 Dateien ohne lesbare Tags wurden übersprungen.",
                                           "%1 files without readable tags were skipped.")
                                          .arg(static_cast<qulonglong>(outcome.unreadable.size())));
        unreadable->setObjectName(QStringLiteral("librarySyncUnreadable"));
        unreadable->setTextFormat(Qt::PlainText); unreadable->setWordWrap(true);
        unreadable->setEnabled(false);
        layout->addWidget(unreadable);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* apply = new QPushButton(text("Jetzt übertragen", "Transfer now"));
    apply->setObjectName(QStringLiteral("librarySyncApply"));
    // syncConfirmation.py:54-58 — a plan that touches existing content needs an
    // explicit consent before the action becomes available.
    const auto actions = plan_library_sync_actions(outcome.review);
    const bool incomplete = !outcome.unreadable.isEmpty() && !actions.remove_track_ids.empty();
    apply->setEnabled(!actions.empty() && destructive.isEmpty() && !incomplete);
    if (incomplete) {
        auto* blocked = new QLabel(text("Spiegelung gesperrt. Prüfe die unlesbaren Dateien und öffne die Vorschau erneut.",
                                        "Mirroring blocked. Check the unreadable files and reopen the preview."));
        blocked->setWordWrap(true);
        layout->addWidget(blocked);
    } else if (!destructive.isEmpty()) {
        auto* consent = new QCheckBox(text("Ich bestätige die oben aufgeführten Änderungen und "
                                           "Löschungen.",
                                           "I confirm the changes and deletions listed above."));
        consent->setObjectName(QStringLiteral("librarySyncConsent"));
        connect(consent, &QCheckBox::toggled, apply, &QPushButton::setEnabled);
        layout->addWidget(consent);
    }
    buttons->addButton(apply, QDialogButtonBox::ActionRole);
    connect(apply, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    return dialog.exec() == QDialog::Accepted;
}


void Window::refreshPhotoPage() {
    auto* albums = findChild<QComboBox*>(QStringLiteral("photoAlbums"));
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    if (!albums || !grid) return;
    auto* pages = findChild<QStackedWidget*>("photoPages");
    const auto root = deviceRoot();
    const auto source = root ? path(*root) : QString{};
    const bool same_device = root && source == albums->property("photoSource").toString();
    const auto previous_album = same_device ? albums->currentData() : QVariant{};
    const auto previous_photo = same_device && grid->currentItem() ? grid->currentItem()->data(Qt::UserRole) : QVariant{};
    const bool detail = pages->currentIndex() == 1;
    albums->setProperty("photoSource", source);
    const QSignalBlocker block(albums);
    albums->clear();
    grid->clear();
    albums->addItem(text("Alle Fotos", "All Photos"));
    const auto photos = root ? ipod::read_photo_database(*root) : ipod::PhotoDatabaseSummary{};
    // Importing needs a readable database that names its formats
    // (see Window::addPhotos); a new album needs the same writable database.
    const bool writable = photos.present && photos.valid && !photos.model.format_sizes.empty();
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAdd")))
        button->setEnabled(writable);
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoNewAlbum")))
        button->setEnabled(writable);
    for (const auto& album : photos.albums) {
        if (album.album_type == 1) continue; // the master album is "All Photos"
        albums->addItem(QString::fromStdString(album.name), album.album_id);
        albums->setItemData(albums->count() - 1,
            QVariant::fromValue(QSet<quint32>(album.members.begin(), album.members.end())), Qt::UserRole + 1);
    }
    for (const auto& photo : photos.photos) {
        auto* item = new QListWidgetItem(QString::number(photo.image_id));
        item->setData(Qt::UserRole, static_cast<qulonglong>(photo.image_id));
        item->setToolTip(text("Foto %1", "Photo %1").arg(photo.image_id));
        const auto format_id = photo_tile_format(photo);
        if (format_id != 0) {
            const auto pixmap = photo_tile(*root, photo, format_id);
            item->setIcon(style::cover_icon(pixmap));
        }
        grid->addItem(item);
        if (previous_photo.isValid() && previous_photo == item->data(Qt::UserRole)) grid->setCurrentItem(item);
    }
    if (previous_album.isValid()) albums->setCurrentIndex(std::max(0, albums->findData(previous_album)));
    filterPhotoGrid();
    if (detail && grid->currentItem() && grid->currentItem()->data(Qt::UserRole) == previous_photo) {
        pages->setCurrentIndex(1);
        updatePhotoSelection();
    }
}

void Window::filterPhotoGrid() {
    auto* albums = findChild<QComboBox*>("photoAlbums");
    auto* grid = findChild<QListWidget*>("photoGrid");
    const bool all = albums->currentIndex() <= 0;
    const auto members = albums->currentData(Qt::UserRole + 1).value<QSet<quint32>>();
    int visible = 0;
    for (int row = 0; row < grid->count(); ++row) {
        auto* item = grid->item(row);
        const bool show = all || members.contains(item->data(Qt::UserRole).toUInt());
        item->setHidden(!show);
        if (show) ++visible;
    }
    if (grid->currentItem() && grid->currentItem()->isHidden()) grid->setCurrentRow(-1);
    auto* empty = findChild<QLabel*>("photoEmpty");
    empty->setText(all ? text("Keine Fotos auf diesem iPod", "No photos on this iPod")
                       : text("Dieses Album ist leer", "This album is empty"));
    empty->setVisible(visible == 0);
    findChild<QStackedWidget*>("photoPages")->setCurrentIndex(0);
    resetPhotoSelection();
}

void Window::resetPhotoSelection() {
    if (auto* title = findChild<QLabel*>(QStringLiteral("photoViewerTitle")))
        title->setText(text("Kein Foto ausgewählt", "No photo selected"));
    if (auto* preview = findChild<QLabel*>(QStringLiteral("photoViewerPreview"))) {
        preview->clear();
        preview->setText(text("Foto auswählen", "Select a photo"));
    }
    if (auto* summary = findChild<QLabel*>(QStringLiteral("photoViewerSummary")))
        summary->setText(text("Wähle ein Foto, um Vorschau und Albumdetails zu sehen.",
                              "Select a photo to inspect its preview and album details."));
    // _update_action_states (photoBrowser.py:1528-1535): without a photo every
    // viewer action is disabled.
    for (const char* name : {"photoExport", "photoAddToAlbum", "photoRemoveFromAlbum", "photoDelete"})
        if (auto* button = findChild<QPushButton*>(QString::fromLatin1(name))) button->setEnabled(false);
}

void Window::updatePhotoSelection() {
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root || !grid->currentItem()) {
        resetPhotoSelection();
        return;
    }
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto photos = ipod::read_photo_database(*root);
    const auto photo = std::find_if(photos.photos.begin(), photos.photos.end(),
                                    [image_id](const ipod::PhotoEntry& entry) { return entry.image_id == image_id; });
    if (photo == photos.photos.end()) {
        resetPhotoSelection();
        return;
    }
    if (auto* title = findChild<QLabel*>(QStringLiteral("photoViewerTitle")))
        title->setText(text("Foto %1", "Photo %1").arg(image_id));
    if (auto* preview = findChild<QLabel*>(QStringLiteral("photoViewerPreview"))) {
        const auto pixmap = largest_photo_tile(*root, *photo);
        if (pixmap.isNull()) {
            // photoViewer.py:335: a photo without a usable thumbnail names the reason.
            preview->clear();
            preview->setText(text("Vorschau nicht verfügbar", "Preview unavailable"));
        } else {
            preview->setPixmap(pixmap);
        }
    }
    if (auto* summary = findChild<QLabel*>(QStringLiteral("photoViewerSummary")))
        summary->setText(text("%1 Byte · %2 Thumbnail-Formate", "%1 bytes · %2 thumbnail formats")
                             .arg(photo->original_size)
                             .arg(photo->thumbs.size()));
    // The reference enables these actions with a selection
    // (photoBrowser.py:1528-1535).
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoExport")))
        button->setEnabled(true);
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoDelete")))
        button->setEnabled(true);
    // _update_action_states: adding needs a photo, removing a photo *and* an album.
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoAddToAlbum")))
        button->setEnabled(true);
    if (auto* button = findChild<QPushButton*>(QStringLiteral("photoRemoveFromAlbum"))) {
        auto* albums = findChild<QComboBox*>(QStringLiteral("photoAlbums"));
        button->setEnabled(albums && albums->currentIndex() > 0);
    }
}

void Window::exportPhoto() {
    // photoBrowser.py:1787-1810: save dialog with the reference filters, then the
    // picture is written; nothing on the device changes.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root || !grid->currentItem()) return;
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto photos = ipod::read_photo_database(*root);
    const auto photo = std::find_if(photos.photos.begin(), photos.photos.end(),
                                    [image_id](const ipod::PhotoEntry& entry) { return entry.image_id == image_id; });
    if (photo == photos.photos.end()) return;
    // _default_export_filename: the picture's own name, else photo_<id>.jpg.
    QString stem;
    if (!photo->full_res_path.empty())
        stem = QFileInfo(QString::fromStdString(photo->full_res_path)).completeBaseName();
    if (stem.isEmpty()) stem = QStringLiteral("photo_%1").arg(image_id, 5, 10, QLatin1Char('0'));
    const auto target = QFileDialog::getSaveFileName(
        this, text("Foto exportieren", "Export Photo"), QDir::homePath() + "/" + stem + ".jpg",
        text("JPEG-Bild (*.jpg);;PNG-Bild (*.png);;Alle Dateien (*)",
             "JPEG Image (*.jpg);;PNG Image (*.png);;All Files (*)"));
    if (target.isEmpty()) return;
    const auto image = photo_export_image(*root, *photo);
    if (image.isNull() || !image.save(target)) {
        QMessageBox::warning(this, text("Foto exportieren", "Export Photo"),
                             text("Das Foto konnte nicht geschrieben werden.",
                                  "The photo could not be written."));
        return;
    }
    statusBar()->showMessage(text("Foto exportiert: ", "Photo exported: ") + target, 8000);
}

void Window::changePhotoModel(const QString& title,
                              const std::function<bool(ipod::PhotoDatabaseModel&)>& edit) {
    const auto root = deviceRoot();
    if (!root) return;
    auto model = ipod::read_photo_model(*root);
    if (!model) {
        QMessageBox::warning(this, title, text("Die Photo Database konnte nicht gelesen werden.",
                                              "The Photo Database could not be read."));
        return;
    }
    if (!edit(*model)) return; // the reference keeps the dialog open and changes nothing
    try {
        const auto result = ipod::commit_photo_model(*root, *model);
        statusBar()->showMessage(
            text("%1 gespeichert: %2 Bytes, Sicherung angelegt.", "%1 saved: %2 bytes, backup written.")
                .arg(title)
                .arg(static_cast<qulonglong>(result.bytes)),
            8000);
        refreshPhotoPage();
    } catch (const std::exception& error) {
        QMessageBox::warning(this, title,
                             text("Die Photo Database konnte nicht geschrieben werden: ",
                                  "The Photo Database could not be written: ") +
                                 user_error_text(error, english_));
    }
}

void Window::createPhotoAlbum() {
    // photoBrowser.py:1836-1839.
    bool accepted = false;
    const auto name = QInputDialog::getText(this, text("Neues Album", "New Album"),
                                            text("Albumname:", "Album name:"), QLineEdit::Normal,
                                            QString{}, &accepted);
    if (!accepted || name.trimmed().isEmpty()) return;
    const auto album = name.trimmed().toStdString();
    changePhotoModel(text("Neues Album", "New Album"),
                     [album](ipod::PhotoDatabaseModel& model) { return ipod::create_photo_album(model, album); });
}

void Window::addPhotoToAlbum() {
    // photoBrowser.py:1841-1858.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root || !grid->currentItem()) return;
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto model = ipod::read_photo_model(*root);
    if (!model) return;
    const auto targets = ipod::available_album_targets(*model, image_id);
    if (targets.empty()) {
        QMessageBox::information(
            this, text("Keine Alben verfügbar", "No Available Albums"),
            text("Lege zuerst ein weiteres Album an, oder wähle ein Foto, das nicht schon in allen Alben ist.",
                 "Create another album first, or choose a photo that is not already in every album."));
        return;
    }
    QStringList names;
    for (const auto& target : targets) names << QString::fromStdString(target);
    bool accepted = false;
    const auto album = QInputDialog::getItem(this, text("Foto zu Album hinzufügen", "Add Photo to Album"),
                                             text("Album:", "Album:"), names, 0, false, &accepted);
    if (!accepted || album.isEmpty()) return;
    const auto chosen = album.toStdString();
    changePhotoModel(text("Foto zu Album hinzufügen", "Add Photo to Album"),
                     [image_id, chosen](ipod::PhotoDatabaseModel& model) {
                         return ipod::add_photo_to_album(model, image_id, chosen);
                     });
}

void Window::removePhotoFromAlbum() {
    // photoBrowser.py:1883-1892: only the membership goes, the picture stays.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    auto* albums = findChild<QComboBox*>(QStringLiteral("photoAlbums"));
    if (!grid || !albums || !grid->currentItem() || albums->currentIndex() <= 0) return;
    const auto album = albums->currentText();
    if (QMessageBox::question(this, text("Albumzuordnung entfernen", "Remove album membership"),
                              text("Dieses Foto aus dem iPod-Album ‚%1‘ entfernen? Die Fotodatei bleibt erhalten.",
                                   "Remove this photo from the iPod album '%1'? The photo file stays on the device.")
                                  .arg(album)) != QMessageBox::Yes)
        return;
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto name = album.toStdString();
    changePhotoModel(text("Albumzuordnung entfernen", "Remove album membership"),
                     [image_id, name](ipod::PhotoDatabaseModel& model) {
                         return ipod::remove_photo_from_album(model, image_id, name);
                     });
}

void Window::addPhotos() {
    // "Fotos hinzufügen" (translations.json). The reference imports photos
    // through its PC-photo sync; the port imports the chosen files directly with
    // the same building blocks: full-resolution JPEG, one frame per device
    // format and the guarded database commit.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root) return;
    auto model = ipod::read_photo_model(*root);
    if (!model) {
        QMessageBox::warning(this, text("Keine Fotodatenbank", "No Photo Database"),
                             text("Die Fotodatenbank des iPods wurde noch nicht geladen.",
                                  "The iPod photo database is not loaded yet."));
        return;
    }
    if (model->format_sizes.empty()) {
        QMessageBox::warning(this, text("Fotos hinzufügen", "Add photos"),
                             text("Die Fotodatenbank nennt keine Thumbnail-Formate; der Import würde raten.",
                                  "The photo database lists no thumbnail formats; the import would guess."));
        return;
    }
    const auto files = QFileDialog::getOpenFileNames(
        this, text("Fotos hinzufügen", "Add photos"), QDir::homePath(),
        text("Bilder (*.jpg *.jpeg *.png *.bmp *.gif *.tif *.tiff);;Alle Dateien (*)",
             "Images (*.jpg *.jpeg *.png *.bmp *.gif *.tif *.tiff);;All files (*)"));
    if (files.isEmpty()) return;
    // photos.py:1202: the next free id is one above the highest stored one.
    std::uint32_t next = 100;
    for (const auto& photo : model->photos) next = std::max(next, photo.image_id + 1);
    int imported = 0;
    QStringList failures;
    for (const auto& file : files) {
        const auto outcome = import_photo_to_device(*root, file, *model, next,
                                                    QFileInfo(file).completeBaseName());
        if (!outcome.ok) {
            failures << QFileInfo(file).fileName() + QStringLiteral(": ") +
                            QString::fromStdString(outcome.error);
            continue;
        }
        auto record = outcome.record;
        if (!ipod::add_photo(*model, std::move(record))) {
            failures << QFileInfo(file).fileName() +
                            text(": die Bild-ID ist bereits vergeben.",
                                 ": the image id is already taken.");
            continue;
        }
        ++next;
        ++imported;
    }
    if (imported == 0) {
        QMessageBox::warning(this, text("Fotos nicht gespeichert", "Photo Save Failed"),
                             text("Fotoänderungen konnten nicht auf dem iPod gespeichert werden:\n",
                                  "Could not save photo changes to the iPod:\n") +
                                 failures.join(QLatin1Char('\n')));
        return;
    }
    model->next_image_id = next;
    try {
        ipod::commit_photo_model(*root, *model);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Fotos nicht gespeichert", "Photo Save Failed"),
                             text("Fotoänderungen konnten nicht auf dem iPod gespeichert werden:\n",
                                  "Could not save photo changes to the iPod:\n") +
                                 user_error_text(error, english_));
        return;
    }
    refreshPhotoPage();
    QString message = text("%1 Fotos hinzugefügt.", "%1 photos added.").arg(imported);
    if (!failures.isEmpty())
        message += QLatin1Char(' ') + text("Nicht übernommen: ", "Skipped: ") +
                   failures.join(QStringLiteral("; "));
    statusBar()->showMessage(message, 12000);
}


void Window::deletePhoto() {
    // photoBrowser.py:1894-1905 asks first, then :287-303 removes the record and
    // its memberships, unlinks the full-resolution copy and commits the
    // database. Thumbnail shards keep their bytes, exactly like the reference.
    auto* grid = findChild<QListWidget*>(QStringLiteral("photoGrid"));
    const auto root = deviceRoot();
    if (!grid || !root || !grid->currentItem()) return;
    const auto image_id = static_cast<std::uint32_t>(grid->currentItem()->data(Qt::UserRole).toULongLong());
    const auto model = ipod::read_photo_model(*root);
    if (!model) return;
    const auto photo = std::find_if(model->photos.begin(), model->photos.end(),
                                    [image_id](const ipod::PhotoRecord& entry) {
                                        return entry.image_id == image_id;
                                    });
    if (photo == model->photos.end()) return;
    // _device_photo_title: the stored display name, else the photo number.
    const auto title = photo->display_name.empty()
                           ? text("Foto %1", "Photo %1").arg(image_id)
                           : QString::fromStdString(photo->display_name);
    if (QMessageBox::question(this, text("Foto löschen", "Delete Photo"),
                              text("„%1“ jetzt vom iPod löschen?", "Delete '%1' from the iPod now?").arg(title),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    // Only a record that names its own full-resolution file has a payload to
    // delete; the derived name is never invented for a removal.
    const auto relative = photo->full_res_path;
    changePhotoModel(text("Foto löschen", "Delete Photo"),
                     [image_id, root = *root, relative](ipod::PhotoDatabaseModel& editable) {
                         if (!ipod::remove_photo(editable, image_id)) return false;
                         if (!relative.empty()) {
                             // _unlink_device_path(..., missing_ok=True): a file that
                             // is already gone is not an error.
                             std::error_code error;
                             std::filesystem::remove(root / "Photos" / fs_path(QString::fromStdString(relative)),
                                                     error);
                         }
                         return true;
                     });
}

void Window::protectITunes() {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    const auto describe = [this](const ipod::ITunesPrefs& prefs) {
        if (!prefs.valid) return text("Keine iTunesPrefs-Datei vorhanden.", "No iTunesPrefs file present.");
        return QString(text("Sync: %1\nAuto-Start: %2", "Sync: %1\nAuto-open: %2"))
            .arg(prefs.sync_mode_auto ? text("automatisch", "automatic") : text("manuell", "manual"))
            .arg(prefs.auto_open ? text("ja", "yes") : text("nein", "no"));
    };
    const auto current = ipod::read_itunes_prefs(*root);
    const auto question = QString(text(
        "Der iPod wird auf manuellen Sync gestellt und der iTunes-Auto-Start abgeschaltet, "
        "damit iTunes die Datenbank nicht überschreibt.\n\nAktuell:\n%1",
        "The iPod is switched to manual sync and iTunes auto-open is disabled so iTunes cannot "
        "overwrite the database.\n\nCurrently:\n%1")).arg(describe(current));
    if (QMessageBox::question(this, text("iTunes-Schutz", "iTunes protection"), question) != QMessageBox::Yes)
        return;
    setBusy(true);
    try {
        ipod::ProtectOptions options;
        const auto user = qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER", "iOpenPod"));
        options.username = user.toStdString();
        options.hostname = QSysInfo::machineHostName().toStdString();
        options.totals = deviceTotals();
        // The reference sums per-track file sizes (database_commit.py:234). The
        // device library carries no sizes yet, so a category keeps the byte value
        // the device reported while its track count is unchanged; a changed or
        // empty category reports zero instead of an invented number.
        if (const auto previous = ipod::read_device_totals(*root)) {
            if (options.totals.total_music_bytes == 0 && options.totals.track_count > 0 &&
                options.totals.track_count == previous->total_music_tracks)
                options.totals.total_music_bytes = previous->total_music_bytes;
            if (options.totals.podcast_bytes == 0 && options.totals.podcast_tracks > 0 &&
                options.totals.podcast_tracks == previous->total_podcast_tracks)
                options.totals.podcast_bytes = previous->total_podcast_bytes;
            if (options.totals.total_photo_bytes == 0 && options.totals.total_photos > 0 &&
                options.totals.total_photos == previous->total_photos)
                options.totals.total_photo_bytes = previous->total_photo_bytes;
        }
        const auto prefs = ipod::protect_from_itunes(*root, options);
        setBusy(false);
        statusBar()->showMessage(text("iTunes-Schutz gesetzt.", "iTunes protection applied."), 8000);
        QMessageBox::information(this, text("iTunes-Schutz", "iTunes protection"), describe(prefs));
    } catch (const std::exception& error) {
        setBusy(false);
        QMessageBox::warning(this, text("iTunes-Schutz", "iTunes protection"), user_error_text(error, english_));
    }
}

void Window::commitPlayCounts() {
    const auto root = deviceRoot();
    if (!root) {
        statusBar()->showMessage(text("Kein Gerät geöffnet", "No device open"), 5000);
        return;
    }
    // Read-only preview first: nothing is written before the confirmation, and a
    // device without a delta is not touched at all.
    const auto counts = ipod::read_play_counts(*root);
    if (!counts || counts->empty()) {
        statusBar()->showMessage(text("Keine Play-Counts-Datei vorhanden", "No Play Counts file present"), 5000);
        return;
    }
    std::size_t active = 0;
    for (const auto& entry : *counts) if (entry.has_data()) ++active;
    if (!active) {
        statusBar()->showMessage(text("Keine neuen Wiedergaben auf dem Gerät", "No new plays on the device"), 5000);
        return;
    }
    if (!snapshot_ || !snapshot_->database) return;
    const auto time = read_device_time(*root, snapshot_->source_path);
    std::size_t affected = 0;
    try {
        affected = ipod::plan_play_count_commit(*snapshot_->database, *counts, time).replacements.size();
    } catch (const std::exception&) {
        affected = 0; // a database this viewer cannot fold into is reported below
    }
    const auto question = QString(text("%1 Einträge betreffen %2 Tracks.\n\nDie Werte werden in die "
                                       "Datenbank gefaltet; danach löscht DeinTunes die Play-Counts-Datei.",
        "%1 entries affect %2 tracks.\n\nThe values are folded into the database and DeinTunes then "
        "deletes the Play Counts file."))
        .arg(static_cast<qulonglong>(active)).arg(static_cast<qulonglong>(affected));
    if (QMessageBox::question(this, text("Play Counts übernehmen", "Commit play counts"), question) != QMessageBox::Yes)
        return;
    try {
        const auto device = ipod::inspect_device(*root);
        const auto result = ipod::commit_play_counts(device, time);
        if (!result.committed) {
            statusBar()->showMessage(text("Nichts zu übernehmen", "Nothing to commit"), 5000);
            return;
        }
        statusBar()->showMessage(QString(text("%1 Tracks gefaltet, %2 Sync-Dateien bereinigt.",
            "%1 tracks folded, %2 sync files cleared."))
            .arg(static_cast<qulonglong>(result.changed_tracks)).arg(static_cast<qulonglong>(result.cleared.size())), 8000);
        openDatabase(path(snapshot_->source_path));
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Play Counts übernehmen", "Commit play counts"), user_error_text(error, english_));
    }
}
bool Window::reconcilePodcasts() {
    if (!podcasts_ || !podcasts_->opened()) return false;
    // The device's podcast tracks come from the device database, not from whatever the
    // list shows: with a PC collection on screen (§94) the podcast page still belongs to
    // the iPod. Without a device database there is nothing to reconcile.
    const auto source = (snapshot_ && !snapshot_->host_index && snapshot_->database)
                            ? snapshot_
                            : device_snapshot_;
    if (!source || !source->database) return false;
    // Never fight a running task: it owns the stored state until it reports.
    if (podcasts_->progress().active()) return false;
    try {
        // The root of the database that carries the tracks, not the one on screen: the
        // device keeps its own file even while a PC collection is shown.
        const auto root = deviceRootOf(source);
        // Device timestamps are device-local: use the zone the device writes in
        // instead of assuming UTC, otherwise every played time is shifted.
        const auto time = root ? read_device_time(*root, source->source_path)
                               : ipod::DeviceTimeContext::utc();
        auto tracks = read_device_podcast_tracks(*source->database, time);
        // Fold in what the device played since the last sync. The file is only
        // read: the database is not rewritten here, so merging it again later
        // yields the same numbers instead of counting twice.
        if (root) {
            if (const auto counts = ipod::read_play_counts(*root))
                apply_play_counts(tracks, *counts, time);
        }
        return podcasts_->reconcile(tracks);
    } catch (const std::exception&) {
        return false; // a broken database leaves the stored subscriptions alone
    }
}

void Window::updatePlaybackActions() {
    const bool local = snapshot_ && snapshot_->host_index && !busy_;
    const auto row = visibleRow();
    const auto* track = local && row >= 0 ? tracks_->track(row) : nullptr;
    const bool has_file = track && track->local_path.has_value();
    const bool supported = LocalPlayer::supported();
    if (album_header_) album_header_->playButton()->setEnabled(local && supported);
    const bool active = player_ && player_->active();
    if (playback_play_) playback_play_->setEnabled(active || (supported && (has_file || !playback_queue_.empty())));
    auto* library = findChild<QTableView*>(QStringLiteral("libraryTable"));
    const bool can_enqueue = local && supported && library && library->isVisible() && library->selectionModel() &&
                             library->selectionModel()->hasSelection();
    enqueue_next_->setEnabled(can_enqueue);
    enqueue_last_->setEnabled(can_enqueue);
    if (playback_pause_) playback_pause_->setEnabled(active);
    if (playback_stop_) playback_stop_->setEnabled(active);
    // app.py:966-972 refreshes the queue controls: one step back or forward is
    // only offered inside the queue.
    const auto count = static_cast<int>(playback_queue_.size());
    if (previous_track_) previous_track_->setEnabled(playback_index_ > 0);
    if (next_track_) next_track_->setEnabled(playback_index_ >= 0 && playback_index_ + 1 < count);
    if (playback_next_) {
        QString next_title;
        if (playback_index_ >= 0 && playback_index_ + 1 < count) {
            const auto& next = playback_queue_[playback_index_ + 1];
            next_title = next->title ? QString::fromStdString(*next->title) : path(next->local_path->filename());
        }
        playback_next_->setAccessibleDescription(next_title);
        playback_next_->setToolTip(next_title.isEmpty() ? text("Nächster Titel", "Next track")
            : text("Als Nächstes · %1", "Up next · %1").arg(next_title));
    }
    refreshPlaybackBar();
}

namespace {

QString playback_time_label(std::int64_t ms) {
    if (ms < 0) return QStringLiteral("–:––");
    const auto total = ms / 1000;
    if (total >= 3600)
        return QStringLiteral("%1:%2:%3").arg(total / 3600).arg((total / 60) % 60, 2, 10, QLatin1Char('0')).arg(total % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QLatin1Char('0'));
}

} // namespace

void Window::refreshPlaybackBar() {
    if (!playback_bar_) return;
    const bool active = player_ && player_->active();
    const bool ready = !active && playback_index_ < 0 && !playback_queue_.empty();
    playback_bar_->setVisible(active || ready);
    if (playback_volume_) {
        QSignalBlocker block(playback_volume_);
        const bool available = active && player_->volume_supported();
        playback_volume_->setEnabled(available);
        playback_volume_->setValue(active ? player_->volume() / 10 : settings_store_.playbackVolume());
        playback_volume_->setAccessibleName(text("Lautstärke", "Volume"));
        playback_volume_->setToolTip(available
            ? text("Lautstärke: %1 %", "Volume: %1 %").arg(playback_volume_->value())
            : text("Dieser Audiotreiber unterstützt keine Lautstärkeregelung.",
                   "This audio driver does not support volume control."));
    }
    const bool playing = active && player_->playing() && !playback_paused_;
    if (playback_toggle_) {
        playback_toggle_->setIcon(style::symbol_icon(playing ? style::Symbol::pause : style::Symbol::play));
        playback_toggle_->setToolTip(playing ? text("Pause", "Pause") : text("Wiedergabe", "Play"));
        playback_toggle_->setAccessibleName(playing ? text("Pause", "Pause") : text("Wiedergabe", "Play"));
        playback_toggle_->setEnabled(active || (playback_play_ && playback_play_->isEnabled()));
    }
    if (playback_previous_) {
        playback_previous_->setEnabled(playback_index_ > 0);
        playback_previous_->setAccessibleName(text("Vorheriger Titel", "Previous track"));
    }
    if (playback_next_)
        playback_next_->setEnabled(playback_index_ >= 0 &&
                                   playback_index_ + 1 < static_cast<int>(playback_queue_.size()));
    if (playback_next_) playback_next_->setAccessibleName(text("Nächster Titel", "Next track"));
    // Keep the current title independent of a filtered/replaced library model.
    const LibraryTrack* current = active ? playback_current_.get() : ready ? playback_queue_.front().get() : nullptr;
    const auto label_text = [](QLabel* label, const QString& value) {
        if (!label) return;
        label->setAccessibleName(value);
        label->setText(label->fontMetrics().elidedText(value, Qt::ElideRight, std::max(1, label->contentsRect().width())));
    };
    label_text(playback_title_, current && current->title ? QString::fromStdString(*current->title) : text("Bereit", "Ready"));
    if (playback_artist_) {
        QString artist = current && current->artist ? QString::fromStdString(*current->artist) : QString{};
        if (current && current->album) {
            if (!artist.isEmpty()) artist += QStringLiteral(" — ");
            artist += QString::fromStdString(*current->album);
        }
        label_text(playback_artist_, artist);
        playback_artist_->setVisible(!artist.isEmpty());
    }
    std::int64_t position = -1, duration = -1;
    if (active) {
        position = player_->position_ms();
        duration = player_->duration_ms();
    }
    if (playback_position_ && (!playback_timeline_ || !playback_timeline_->isSliderDown()))
        playback_position_->setText(active ? playback_time_label(position) : QStringLiteral("–:––"));
    if (playback_duration_) playback_duration_->setText(active && duration > 0 ? playback_time_label(duration) : QStringLiteral("–:––"));
    if (playback_timeline_) {
        QSignalBlocker block(playback_timeline_);
        if (active && duration > 0) {
            playback_timeline_->setEnabled(true);
            if (!playback_timeline_->isSliderDown())
                playback_timeline_->setValue(static_cast<int>(std::clamp<std::int64_t>(position * 1000 / duration, 0, 1000)));
        } else {
            playback_timeline_->setEnabled(false);
            playback_timeline_->setValue(0);
        }
    }
    if (playback_artwork_) {
        if (!active) playback_cover_ = {};
        else if (playback_cover_.isNull() && current && current->local_path)
            playback_cover_ = localArtworkIcon(*current->local_path);
        if (!playback_cover_.isNull()) {
            const auto size = playback_artwork_->contentsRect().size();
            playback_artwork_->setPixmap(playback_cover_.pixmap(size, playback_artwork_->devicePixelRatioF()));
        } else {
            playback_artwork_->setText(QStringLiteral("♪"));
        }
    }
}
int Window::visibleRow() const {
    // The row the user is looking at, mapped into the model (-1 when none).
    if (currentPage() == kPageLibrary) {
        auto* library = findChild<QTableView*>(QStringLiteral("libraryTable"));
        return library && library_proxy_ && library->isVisible()
            ? library_proxy_->mapToSource(library->currentIndex()).row() : -1;
    }
    return table_ && table_->isVisible() ? table_->currentIndex().row() : -1;
}

std::vector<int> Window::selectedModelRows() const {
    // podsyncHeader.py:169-311 acts on the selection of the view in front. The library
    // page shows the proxy, so its rows are mapped back before they address a track;
    // reading only the device table made every command a no-op on the PC page.
    std::vector<int> rows;
    if (currentPage() == kPageLibrary && (!snapshot_ || !snapshot_->host_index))
        return rows;
    auto* library_table = findChild<QTableView*>(QStringLiteral("libraryTable"));
    if (library_table && library_table->isVisible() && library_proxy_ &&
        library_table->selectionModel()) {
        const auto selected = library_table->selectionModel()->selectedRows();
        rows.reserve(selected.size());
        for (const auto& index : selected) {
            const auto source = library_proxy_->mapToSource(index);
            if (source.isValid()) rows.push_back(source.row());
        }
        return rows;
    }
    if (currentPage() == kPageLibrary) return rows;
    if (table_ && table_->selectionModel()) {
        const auto selected = table_->selectionModel()->selectedRows();
        rows.reserve(rows.size() + selected.size());
        for (const auto& index : selected) rows.push_back(index.row());
    }
    return rows;
}

void Window::playSelected() {
    if (busy_) return;
    if (!snapshot_ || !snapshot_->host_index) {
        statusBar()->showMessage(text("Wiedergabe ist nur für PC-Titel möglich.",
                                      "Playback needs a PC title."), 5000);
        return;
    }
    const auto selected = visibleRow();
    const auto* chosen = tracks_->track(selected);
    if (!chosen || !chosen->local_path) return;
    const bool library = currentPage() == kPageLibrary;
    const int count = library ? library_proxy_->rowCount() : tracks_->rowCount();
    std::vector<std::shared_ptr<const LibraryTrack>> queue;
    queue.reserve(count);
    int index = 0;
    for (int row = 0; row < count; ++row) {
        const int source = library ? library_proxy_->mapToSource(library_proxy_->index(row, 0)).row() : row;
        auto track = tracks_->retainTrack(source);
        if (!track || !track->local_path) continue;
        if (source == selected) index = static_cast<int>(queue.size());
        queue.push_back(std::move(track));
    }
    playback_queue_ = std::move(queue);
    playAtIndex(index);
}

void Window::playSelectedAlbum() {
    if (busy_ || !snapshot_ || !snapshot_->host_index || !album_header_->isVisible() ||
        !LocalPlayer::supported()) return;
    const int group = library_group_model_->groupId(library_groups_->currentIndex());
    if (group < 0 || library_group_model_->mode() != LibraryGroupModel::albums) return;
    // An album has a running order independent of the current search and table sort.
    // Keep the library order for ties and put unnumbered titles last on each disc.
    std::vector<std::tuple<std::uint64_t, std::uint64_t, int>> positions;
    for (int row = 0; row < tracks_->rowCount(); ++row) {
        if (!library_group_model_->contains(group, row)) continue;
        const auto* track = tracks_->track(row);
        if (!track || !track->local_path) continue;
        const auto number = [&](std::uint32_t field, std::uint64_t fallback) {
            const auto* value = track->smart_metadata ? track->smart_metadata->get(field) : nullptr;
            const auto* index = std::get_if<std::uint64_t>(value);
            return index && *index ? *index : fallback;
        };
        positions.emplace_back(number(0x18, 1), number(0x0B, std::numeric_limits<std::uint64_t>::max()), row);
    }
    if (positions.empty()) return;
    if (!std::is_sorted(positions.begin(), positions.end())) std::sort(positions.begin(), positions.end());
    std::vector<std::shared_ptr<const LibraryTrack>> album;
    album.reserve(positions.size());
    for (const auto& entry : positions) album.push_back(tracks_->retainTrack(std::get<2>(entry)));
    playback_queue_ = std::move(album);
    playAtIndex(0);
}

void Window::enqueueSelected(bool play_next) {
    auto* library = findChild<QTableView*>(QStringLiteral("libraryTable"));
    if (busy_ || !snapshot_ || !snapshot_->host_index || !LocalPlayer::supported() ||
        !library || !library->isVisible()) return;
    auto rows = library->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end(), [](const QModelIndex& a, const QModelIndex& b) {
        return a.row() < b.row();
    });
    std::vector<std::shared_ptr<const LibraryTrack>> entries;
    entries.reserve(rows.size());
    for (const auto& row : rows) {
        auto track = tracks_->retainTrack(library_proxy_->mapToSource(row).row());
        if (track && track->local_path) entries.push_back(std::move(track));
    }
    if (entries.empty()) return;
    if (playback_queue_.empty()) {
        playback_queue_ = std::move(entries);
        playAtIndex(0);
        return;
    }
    const auto where = play_next ? playback_queue_.begin() + (playback_index_ + 1) : playback_queue_.end();
    playback_queue_.insert(where, entries.begin(), entries.end());
    updateQueuePanel();
    updatePlaybackActions();
    statusBar()->showMessage(entries.size() == 1 ? text("Titel eingereiht", "Track queued")
        : text("%1 Titel eingereiht", "%1 tracks queued").arg(entries.size()), 4000);
}

void Window::playPrevious() {
    // app.py:966-968: one step back inside the queue, never across its ends.
    if (playback_index_ > 0) playAtIndex(playback_index_ - 1, {}, -1);
}

void Window::playNext() {
    // app.py:970-972.
    if (playback_index_ >= 0 && playback_index_ + 1 < static_cast<int>(playback_queue_.size()))
        playAtIndex(playback_index_ + 1);
}

bool Window::playAtIndex(int index, QIcon cover, int direction) {
    if (index < 0 || index >= static_cast<int>(playback_queue_.size())) return false;
    const int requested = index;
    if (!LocalPlayer::supported()) {
        statusBar()->showMessage(text("Wiedergabe wird auf dieser Plattform nicht unterstützt.",
                                      "Playback is not supported on this platform."), 5000);
        return false;
    }
    if (!player_) {
        player_ = std::make_unique<LocalPlayer>();
        player_->set_volume(settings_store_.playbackVolume() * 10);
    }
    try {
        if (!playback_store_) playback_store_ = std::make_unique<PlaybackStore>();
        if (!playback_journal_) playback_journal_ = std::make_unique<PlaybackJournal>(*playback_store_);
        if (player_->active()) playback_journal_->stop();
        while (index >= 0 && index < static_cast<int>(playback_queue_.size())) {
            const auto& file = *playback_queue_[index]->local_path;
            std::error_code error;
            if (std::filesystem::is_regular_file(file, error)) {
                const auto position = playback_journal_->start(file, true);
                if (player_->start(file, position)) break;
                playback_journal_->stop();
            }
            index += direction;
        }
        if (index < 0 || index >= static_cast<int>(playback_queue_.size())) {
            player_->stop();
            playback_poll_.stop();
            playback_paused_ = false;
            playback_current_.reset();
            playback_index_ = -1;
            updateQueuePanel();
            updatePlaybackActions();
            statusBar()->showMessage(text("Kein weiterer abspielbarer Titel. Warteschlange bleibt erhalten.",
                                          "No more playable tracks. The queue is still available."), 8000);
            return false;
        }
    } catch (const std::exception& error) {
        playback_journal_.reset();
        player_->stop();
        playback_poll_.stop();
        playback_paused_ = false;
        playback_current_.reset(); playback_index_ = -1;
        updateQueuePanel();
        updatePlaybackActions();
        QMessageBox::warning(this, text("Wiedergabe", "Playback"), user_error_text(error, english_));
        return false;
    }
    playback_paused_ = false;
    playback_pause_->setText(text("Pause", "Pause"));
    playback_index_ = index;
    const auto& track = playback_queue_[index];
    playback_current_ = track;
    playback_cover_ = requested == index ? std::move(cover) : QIcon{};
    updateQueuePanel();
    if (requested != index)
        statusBar()->showMessage(text("%1 nicht abspielbare Titel übersprungen.", "Skipped %1 unavailable tracks.")
                                     .arg(std::abs(requested - index)), 8000);
    else if (track->title)
        statusBar()->showMessage(QString(text("Wiedergabe: %1", "Playing: %1"))
                                     .arg(QString::fromStdString(*track->title)), 5000);
    playback_poll_.start();
    updatePlaybackActions();
    return true;
}
void Window::togglePlaybackPause() {
    if (!player_ || !player_->active()) return;
    playback_paused_ = !playback_paused_;
    player_->pause(playback_paused_);
    playback_pause_->setText(playback_paused_ ? text("Fortsetzen", "Resume") : text("Pause", "Pause"));
    updatePlaybackActions();
}
void Window::closePlaybackTrack(bool completed) {
    playback_poll_.stop();
    QString failure;
    try {
        if (playback_journal_ && player_ && player_->active()) {
            if (completed) playback_journal_->finish();
            else playback_journal_->update(player_->position_ms(), player_->duration_ms(), player_->playing());
            playback_journal_->stop();
        }
    } catch (const std::exception& error) {
        // A failed checkpoint must not escape a Qt callback or prevent saving
        // the independent queue file on shutdown.
        playback_journal_.reset();
        failure = user_error_text(error, english_);
    }
    if (player_) player_->stop();
    playback_paused_ = false;
    playback_pause_->setText(text("Pause", "Pause"));
    if (!failure.isEmpty())
        QMessageBox::warning(this, text("Wiedergabeposition nicht gespeichert", "Playback position could not be saved"), failure);
}
void Window::stopPlayback() {
    closePlaybackTrack(false);
    playback_current_.reset(); playback_queue_.clear(); playback_index_ = -1;
    updateQueuePanel();
    updatePlaybackActions();
    statusBar()->showMessage(text("Wiedergabe gestoppt", "Playback stopped"), 4000);
}
void Window::finishPlayback() {
    closePlaybackTrack(true);
    // app.py:1015-1018: the end of a title continues with the next one; the last
    // title ends the queue.
    if (playback_index_ >= 0 && playback_index_ + 1 < static_cast<int>(playback_queue_.size())) {
        const auto next = playback_index_ + 1;
        playAtIndex(next);
        return;
    }
    playback_current_.reset(); playback_queue_.clear(); playback_index_ = -1;
    updateQueuePanel();
    updatePlaybackActions();
    statusBar()->showMessage(text("Wiedergabe beendet", "Playback finished"), 4000);
}
void Window::pollPlayback() {
    if (!player_ || !player_->active() || !playback_journal_) {
        playback_poll_.stop();
        updatePlaybackActions();
        return;
    }
    const auto position = player_->position_ms();
    const auto duration = player_->duration_ms();
    const bool playing = player_->playing();
    try {
        playback_journal_->update(position, duration, playing);
    } catch (const std::exception& error) {
        statusBar()->showMessage(text("Wiedergabeposition nicht gespeichert: ", "Could not save playback position: ") +
                                 user_error_text(error, english_), 8000);
    }
    refreshPlaybackBar();
    // The device reports "stopped" once the file reached its end.
    if (!playing && !playback_paused_ && duration > 0 && position + 750 >= duration) finishPlayback();
}

void Window::seekPlayback(int per_mille) {
    if (!player_ || !player_->active() || !playback_current_ || !playback_current_->local_path) return;
    const auto duration = player_->duration_ms();
    if (duration <= 0) return;
    const auto target = std::min(duration - 1, std::clamp<std::int64_t>(per_mille, 0, 1000) * duration / 1000);
    const bool paused = playback_paused_;
    if (!player_->start(*playback_current_->local_path, target)) {
        stopPlayback();
        statusBar()->showMessage(text("Die Datei konnte nicht geöffnet werden.", "The file could not be opened."), 5000);
        return;
    }
    if (paused) player_->pause(true);
    if (playback_journal_) playback_journal_->seek(target);
    playback_poll_.start();
    refreshPlaybackBar();
}
void Window::updatePlaylistActions() {
    const bool device_selected = !busy_ && !transfer_->progress().active() && currentPage() == kPageDevice && device_playlist_mode_ &&
        device_playlists_ && device_playlists_->currentItem() && device_playlists_->currentItem()->data(Qt::UserRole).isValid();
    for (const char* name : {"devicePlaylistInspect", "devicePlaylistEdit"})
        if (auto* action = findChild<QAction*>(name)) action->setEnabled(device_selected);
    const bool local = snapshot_ && snapshot_->host_index && !busy_;
    const bool indexed = local && !snapshot_->host_playlist_projection;
    // The selection of the view in front counts, not only the device table
    // (podsyncHeader.py:244 gates on the library rows being selected).
    const bool selection = !selectedModelRows().empty();
    if (playlist_add_) playlist_add_->setEnabled(local && selection);
    if (playlist_remove_) playlist_remove_->setEnabled(local && selection);
    if (index_remove_) index_remove_->setEnabled(indexed && selection);
    // The whole "Lokale Titel für intelligente Playlists" menu needs local rows
    // (podsyncHeader.py:244).
    if (marked_menu_) marked_menu_->menuAction()->setEnabled(indexed && selection);
    if (marked_check_) marked_check_->setEnabled(indexed && selection);
    if (marked_uncheck_) marked_uncheck_->setEnabled(indexed && selection);
}

void Window::setLocalChecked(bool checked) {
    // podsyncHeader.py:169-178: the check box state of the *local* library lives in
    // the PC index; the device database is not touched.
    if (!snapshot_ || !snapshot_->host_index || snapshot_->host_playlist_projection) return;
    const auto rows = selectedModelRows();
    std::vector<std::filesystem::path> files;
    files.reserve(static_cast<std::size_t>(rows.size()));
    for (const auto row : rows) {
        const auto* track = tracks_->track(row);
        if (!track || !track->local_path) continue;
        files.push_back(*track->local_path);
    }
    if (files.empty()) {
        statusBar()->showMessage(text("Die Auswahl enthält keine lokalen Dateien.",
                                      "The selection has no local files."), 5000);
        return;
    }
    try {
        set_index_checked(fs_path(path(snapshot_->source_path)), files, checked);
    } catch (const std::exception& failure) {
        QMessageBox::warning(this, text("Markierung nicht geändert",
                                        "The check state was not changed"),
                             QString::fromUtf8(failure.what()));
        return;
    }
    statusBar()->showMessage(
        text("%1 lokale Titel ", "%1 local track(s) ")
                .arg(static_cast<qulonglong>(files.size())) +
            (checked ? text("markiert", "checked") : text("nicht mehr markiert", "unchecked")),
        5000);
    // Re-read the same collection so the view and the index agree.
    openHostIndex(path(snapshot_->source_path), snapshot_->configuration);
}
void Window::addToPlaylist() {
    const auto rows = selectedModelRows();
    std::vector<std::filesystem::path> files;
    QString start = QDir::homePath();
    for (const auto row : rows) {
        const auto* track = tracks_->track(row);
        if (!track || !track->local_path) continue;
        if (files.empty()) start = QFileInfo(path(*track->local_path)).absolutePath();
        files.push_back(*track->local_path);
    }
    if (files.empty()) {
        statusBar()->showMessage(text("Die Auswahl enthält keine lokalen Dateien.",
                                      "The selection has no local files."), 5000);
        return;
    }
    QFileDialog dialog(this, text("Playlist wählen", "Choose playlist"), start,
                       text("Playlists (*.m3u *.m3u8)", "Playlists (*.m3u *.m3u8)"));
    // Appending must never replace an existing playlist, so the save mode only
    // supplies a name; the text itself is left to the editor.
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setOption(QFileDialog::DontConfirmOverwrite, true);
    dialog.setDefaultSuffix(QStringLiteral("m3u"));
    if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
    const auto file = fs_path(dialog.selectedFiles().front());
    try {
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error)) {
            std::ofstream playlist(file, std::ios::binary | std::ios::trunc);
            if (!playlist) throw std::runtime_error("Die Playlist konnte nicht angelegt werden.");
            playlist << "#EXTM3U\n";
        }
        const auto entries = edit_m3u(file, files, {});
        statusBar()->showMessage(QString(text("%1 Titel zur Playlist hinzugefügt (%2 Einträge).",
            "%1 tracks added to the playlist (%2 entries)."))
            .arg(static_cast<qulonglong>(files.size()))
            .arg(static_cast<qulonglong>(entries.size())), 8000);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Playlist bearbeiten", "Edit playlist"), user_error_text(error, english_));
    }
}
void Window::removeFromPlaylist() {
    const auto rows = selectedModelRows();
    if (rows.empty()) return;
    const auto* selected = library_playlists_ && library_playlists_->isVisible()
                               ? library_playlists_->currentItem() : nullptr;
    // A stored local playlist is edited directly; the file chooser below is
    // reserved for an external M3U. Never redirect a local edit to another list.
    if (selected) {
        if (selected->data(Qt::UserRole + 2).toBool()) {
            editPlaylistRules(); return;
        }
        // The proxy has already mapped the filtered selection to source rows.
        // Keep positions rather than identities so another play of the same
        // track or episode stays in its original place.
        QSet<qsizetype> files, members;
        for (const auto row : rows) {
            const auto [file, member] = tracks_->localPlaylistPosition(row);
            if (file < 0 && member < 0) return;
            if (file >= 0) files.insert(file);
            if (member >= 0) members.insert(member);
        }
        const auto id = selected->data(Qt::UserRole).toLongLong();
        const auto expected = selected->data(Qt::UserRole + 3).toJsonObject();
        if (QMessageBox::question(this, text("Playlist", "Playlist"),
                text("Ausgewählte Titel aus „%1“ entfernen?", "Remove selected tracks from “%1”?").arg(selected->text()),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        PlaylistStore store; std::string error;
        if (!store.open(error)) { QMessageBox::warning(this, text("Playlist", "Playlist"), QString::fromStdString(error)); return; }
        for (const auto& playlist : store.all()) if (playlist.id == id) {
            auto document = QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload)).object();
            if (document.value("local_paths") != expected.value("local_paths") ||
                document.value("itunes_members") != expected.value("itunes_members") ||
                document.contains("smart_playlist_rules")) {
                refreshLocalPlaylists();
                statusBar()->showMessage(text("Die Playlist wurde geändert. Bitte erneut auswählen.",
                                              "The playlist changed. Please select the entries again."), 5000);
                return;
            }
            const auto erase = [&](const QString& field, const QSet<qsizetype>& removed) {
                if (removed.isEmpty()) return;
                const auto entries = document.value(field).toArray();
                QJsonArray kept;
                for (qsizetype i = 0; i < entries.size(); ++i)
                    if (!removed.contains(i)) kept.append(entries.at(i));
                document.insert(field, kept);
            };
            erase(QStringLiteral("local_paths"), files);
            erase(QStringLiteral("itunes_members"), members);
            document.insert(QStringLiteral("playlist_id"), static_cast<qint64>(id));
            if (!store.save(QJsonDocument(document).toJson(QJsonDocument::Compact).toStdString(), error))
                QMessageBox::warning(this, text("Playlist", "Playlist"), QString::fromStdString(error));
            refreshLocalPlaylists(); return;
        }
        return;
    }
    std::vector<std::filesystem::path> files;
    QString start = QDir::homePath();
    for (const auto row : rows) {
        const auto* track = tracks_->track(row);
        if (!track || !track->local_path) continue;
        if (files.empty()) start = QFileInfo(path(*track->local_path)).absolutePath();
        files.push_back(*track->local_path);
    }
    if (files.empty()) {
        statusBar()->showMessage(text("Die Auswahl enthält keine lokalen Dateien.",
                                      "The selection has no local files."), 5000);
        return;
    }
    const auto chosen = QFileDialog::getOpenFileName(this, text("Playlist wählen", "Choose playlist"), start,
                                                     text("Playlists (*.m3u *.m3u8)", "Playlists (*.m3u *.m3u8)"));
    if (chosen.isEmpty()) return;
    try {
        const auto entries = edit_m3u(fs_path(chosen), {}, files);
        statusBar()->showMessage(QString(text("%1 Titel aus der Playlist entfernt (%2 Einträge).",
            "%1 tracks removed from the playlist (%2 entries)."))
            .arg(static_cast<qulonglong>(files.size()))
            .arg(static_cast<qulonglong>(entries.size())), 8000);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Playlist bearbeiten", "Edit playlist"), user_error_text(error, english_));
    }
}
void Window::removeFromIndex() {
    if (!snapshot_ || !snapshot_->host_index || snapshot_->host_playlist_projection) {
        statusBar()->showMessage(text("Nur PC-Index-Einträge können entfernt werden.",
                                      "Only PC index entries can be removed."), 5000);
        return;
    }
    const auto rows = selectedModelRows();
    std::vector<std::filesystem::path> files;
    for (const auto row : rows) {
        const auto* track = tracks_->track(row);
        if (track && track->local_path) files.push_back(*track->local_path);
    }
    removeIndexEntries(snapshot_, files);
}

void Window::removeIndexEntries(const std::shared_ptr<const LibrarySnapshot>& source,
                                const std::vector<std::filesystem::path>& files) {
    if (!source || !source->host_index || source->host_playlist_projection) return;
    if (files.empty()) {
        statusBar()->showMessage(text("Die Auswahl enthält keine lokalen Dateien.",
                                      "The selection has no local files."), 5000);
        return;
    }
    const auto question = QString(text("%1 Einträge werden aus dem PC-Index entfernt.\n\n"
                                       "Die Dateien auf dem PC bleiben unverändert.",
                                       "%1 entries are removed from the PC index.\n\n"
                                       "The files on the PC stay untouched."))
                              .arg(static_cast<qulonglong>(files.size()));
    if (QMessageBox::question(this, text("PC-Index bearbeiten", "Edit PC index"), question,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    try {
        const auto removed = remove_index_entries(source->source_path, files);
        statusBar()->showMessage(QString(text("%1 Einträge entfernt", "%1 entries removed"))
                                     .arg(static_cast<qulonglong>(removed)), 6000);
        // Re-read the same collection so the view matches the index again.
        openHostIndex(path(source->source_path), source->configuration);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("PC-Index bearbeiten", "Edit PC index"), user_error_text(error, english_));
    }
}

void Window::showDuplicateTracks() {
    const auto source = snapshot_;
    if (!source || busy_) return;
    const auto root = deviceRootOf(source);
    if (!source->host_index && !root) return;
    struct Candidate {
        const LibraryTrack* track;
        std::filesystem::path file;
        QByteArray hash;
    };
    using Groups = std::map<std::pair<QString, QString>, std::vector<Candidate>>;
    std::stop_source cancel;
    const auto stop = cancel.get_token();
    auto scan = std::async(std::launch::async, [source, root, stop] {
        const auto normalize = [](const std::optional<std::string>& value) {
            return value ? QString::fromStdString(*value).normalized(QString::NormalizationForm_C)
                               .simplified().toCaseFolded() : QString{};
        };
        Groups groups;
        for (const auto& track : source->tracks) {
            if (stop.stop_requested()) return Groups{};
            if (track.category != MediaCategory::music) continue;
            auto name = normalize(track.title);
            if (!name.isEmpty())
                groups[{std::move(name), normalize(track.artist)}].push_back({&track, {}, {}});
        }
        std::erase_if(groups, [](const auto& group) { return group.second.size() < 2; });
        QHash<std::uint32_t, std::filesystem::path> locations;
        if (root && source->database) {
            const auto& db = *source->database;
            for (const auto& track : db.tracks) {
                if (stop.stop_requested()) return Groups{};
                const auto id = db.field(track.chunk, "track_id");
                if (!id || !std::holds_alternative<std::uint64_t>(*id)) continue;
                for (const auto& item : track.metadata) {
                    if (item.type != 2 || !item.text) continue;
                    if (const auto file = ipod::resolve_device_track_path(*root, *item.text))
                        locations.insert(static_cast<std::uint32_t>(std::get<std::uint64_t>(*id)), *file);
                    break;
                }
            }
        }
        QHash<QString, QByteArray> cached_hashes;
        for (auto& [key, rows] : groups) {
            (void)key;
            QHash<qint64, int> sizes;
            for (auto& row : rows) {
                row.file = row.track->local_path.value_or(locations.value(row.track->id));
                if (!row.file.empty()) ++sizes[QFileInfo(path(row.file)).size()];
            }
            for (auto& row : rows) {
                if (stop.stop_requested()) return Groups{};
                if (row.file.empty()) continue;
                const auto filename = path(row.file);
                const QFileInfo info(filename);
                if (!info.isFile() || sizes.value(info.size()) < 2) continue;
                if (!cached_hashes.contains(filename)) {
                    QFile file(filename);
                    QCryptographicHash digest(QCryptographicHash::Sha256);
                    if (!file.open(QIODevice::ReadOnly)) continue;
                    while (!file.atEnd() && !stop.stop_requested()) {
                        const auto bytes = file.read(256 * 1024);
                        if (bytes.isEmpty()) break;
                        digest.addData(bytes);
                    }
                    if (file.error() == QFile::NoError && file.pos() == info.size() &&
                        !stop.stop_requested() && QFileInfo(filename).lastModified() == info.lastModified())
                        cached_hashes.insert(filename, digest.result());
                }
                row.hash = cached_hashes.value(filename);
            }
        }
        return groups;
    });
    QProgressDialog progress(text("Doppelte Titel werden gesucht…", "Finding duplicate tracks…"),
        text("Abbrechen", "Cancel"), 0, 0, this);
    progress.setWindowModality(Qt::WindowModal);
    QTimer ready;
    connect(&ready, &QTimer::timeout, &progress, [&] {
        if (scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) progress.accept();
    });
    connect(&progress, &QProgressDialog::canceled, this, [&] { cancel.request_stop(); });
    ready.start(40);
    progress.exec();
    ready.stop();
    cancel.request_stop();
    Groups groups;
    try { groups = scan.get(); }
    catch (const std::exception& error) {
        QMessageBox::warning(this, text("Doppelte Titel", "Duplicate tracks"), user_error_text(error, english_));
        return;
    }
    if (progress.wasCanceled() || snapshot_ != source) return;
    QHash<std::uint32_t, QStringList> memberships;
    if (source->host_index) {
        QHash<QString, QStringList> by_file;
        PlaylistStore store;
        std::string error;
        if (store.open(error)) for (const auto& list : store.all()) {
            const auto payload = QJsonDocument::fromJson(QByteArray::fromStdString(list.payload)).object();
            if (payload.contains("smart_playlist_rules")) continue;
            for (const auto& file : payload.value("local_paths").toArray())
                by_file[file.toString()] << string(list.title);
        }
        for (const auto& [key, rows] : groups) {
            (void)key;
            for (const auto& row : rows)
                if (!row.file.empty()) memberships.insert(row.track->id, by_file.value(path(row.file)));
        }
    } else {
        for (const auto& list : source->playlists) {
            if (list.master || !list.title) continue;
            for (const auto id : list.track_ids) memberships[id] << string(*list.title);
        }
    }
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("duplicateTracksDialog"));
    dialog.setWindowTitle(text("Doppelte Titel", "Duplicate tracks"));
    dialog.resize(860, 460);
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QTreeWidget(&dialog);
    list->setHeaderLabels({text("Titel", "Title"), text("Album", "Album"), text("Datei", "File"),
                           text("Übereinstimmung", "Match"), text("Playlists", "Playlists")});
    list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    list->setAlternatingRowColors(false);
    list->setUniformRowHeights(true);
    layout->addWidget(list, 1);
    for (const auto& [key, rows] : groups) {
        (void)key;
        const auto& first = *rows.front().track;
        auto* group = new QTreeWidgetItem(list, {optional(first.title) + QStringLiteral(" · ") + optional(first.artist)});
        group->setFlags(group->flags() & ~Qt::ItemIsSelectable);
        group->setFirstColumnSpanned(true);
        QHash<QByteArray, int> matches;
        for (const auto& row : rows) if (!row.hash.isEmpty()) ++matches[row.hash];
        for (const auto& row : rows) {
            const auto& track = *row.track;
            auto* item = new QTreeWidgetItem(group, {optional(track.title), optional(track.album), path(row.file),
                matches.value(row.hash) > 1 ? text("Identische Datei", "Identical file") : text("Ähnlicher Titel", "Similar track"),
                memberships.value(track.id).join(QStringLiteral(", "))});
            item->setToolTip(2, item->text(2));
            item->setToolTip(4, item->text(4));
            item->setData(0, Qt::UserRole, track.id);
            item->setData(2, Qt::UserRole, path(row.file));
        }
    }
    list->expandAll();
    list->header()->resizeSection(0, 190);
    list->header()->resizeSection(1, 140);
    list->header()->resizeSection(2, 210);
    list->header()->resizeSection(3, 130);
    if (groups.empty()) layout->addWidget(new QLabel(text("Keine doppelten Titel gefunden.", "No duplicate tracks found.")));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto* remove = buttons->addButton(text("Auswahl entfernen…", "Remove selection…"), QDialogButtonBox::ActionRole);
    remove->setEnabled(false);
    connect(list, &QTreeWidget::itemSelectionChanged, &dialog, [list, remove] {
        remove->setEnabled(!list->selectedItems().isEmpty());
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(remove, &QPushButton::clicked, &dialog, &QDialog::accept);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted || source != snapshot_) return;
    const auto selected = list->selectedItems();
    if (source->host_index) {
        std::vector<std::filesystem::path> files;
        for (const auto* row : selected) {
            const auto file = row->data(2, Qt::UserRole).toString();
            if (!file.isEmpty()) files.push_back(fs_path(file));
        }
        removeIndexEntries(source, files);
    } else {
        std::vector<std::uint32_t> ids;
        for (const auto* row : selected) ids.push_back(row->data(0, Qt::UserRole).toUInt());
        if (!ids.empty()) removeTracksFromDevice(ids,
            ids.size() == 1 ? selected.front()->text(0) :
                text("%L1 ausgewählte Titel", "%L1 selected tracks").arg(ids.size()));
    }
}
void Window::editPodcastSettings() {
    // The device browser owns its own strip; the reference has no dialog for these
    // values (podsyncHeader.py:198-199, podcastBrowser.py:2012-2017).
    if (!dock_feed_settings_) return;
    const auto shown = dock_feed_settings_->isHidden();
    dock_feed_settings_->setVisible(shown);
    if (shown) dock_feed_settings_->reload();
}

void Window::updatePodcastFeedSettings() {
    // Both strips follow the show the browser has selected; without one they stay
    // disabled (podsyncHeader.py:249).
    if (page_feed_settings_) page_feed_settings_->reload();
    if (dock_feed_settings_) dock_feed_settings_->reload();
    const auto row = podcast_feed_table_ ? podcast_feed_table_->currentIndex().row() : -1;
    if (podcast_row_settings_)
        podcast_row_settings_->setEnabled(podcast_feeds_ && podcast_feeds_->feed(row));
}

void Window::applyPodcastSlots() {
    const auto reviewed = snapshot_;
    if (busy_ || !podcasts_ || !podcasts_->opened() || !reviewed || !reviewed->database) return;
    if (podcasts_->progress().active() || transfer_->progress().active()) return;
    const auto root = deviceRoot();
    if (!root) return;
    const auto feeds = podcasts_->feeds();
    const auto time = read_device_time(*root, snapshot_->source_path);
    const auto tracks = read_device_podcast_tracks(*snapshot_->database, time);
    const auto now = static_cast<std::int64_t>(std::time(nullptr));
    const auto plan = plan_podcast_slots(feeds, tracks, now);
    if (plan.empty()) {
        statusBar()->showMessage(text("Die Ablage-Regeln ändern nichts.", "The storage rules change nothing."), 6000);
        return;
    }
    // Removals are the reconciled device links; additions only count when the
    // episode really exists on disk, otherwise it stays off the device for now.
    std::set<std::uint32_t> ids;
    QStringList changes;
    for (const auto& entry : plan.remove) {
        if (entry.feed >= feeds.size() || entry.episode >= feeds[entry.feed].episodes.size()) continue;
        const auto& feed = feeds[entry.feed];
        const auto& episode = feed.episodes[entry.episode];
        if (const auto id = episode.ipod_db_track_id; id && ids.insert(id).second)
            changes << QStringLiteral("− ") + string(feed.title) + QStringLiteral(" · ") + string(episode.title);
    }
    std::vector<ipod::TransferSource> sources;
    std::size_t pending = 0;
    for (const auto& entry : plan.add) {
        if (entry.feed >= feeds.size() || entry.episode >= feeds[entry.feed].episodes.size()) continue;
        const auto& feed = feeds[entry.feed];
        const auto& episode = feed.episodes[entry.episode];
        std::error_code ignored;
        const auto file = fs_path(QString::fromStdString(episode.downloaded_path));
        if (episode.downloaded_path.empty() || !std::filesystem::is_regular_file(file, ignored)) {
            ++pending;
            continue;
        }
        ipod::TransferSource source;
        source.file = file;
        source.kind = ipod::MediaKind::podcast;
        auto& metadata = source.metadata;
        metadata.kind = ipod::MediaKind::podcast;
        metadata.title = episode.title.empty() ? episode.guid : episode.title;
        metadata.album = feed.title;
        metadata.artist = feed.author;
        metadata.album_artist = feed.author;
        metadata.show_name = feed.title;
        metadata.episode_id = episode.guid;
        metadata.description = episode.description;
        metadata.comment = episode.description;
        metadata.category = feed.category;
        metadata.genre = feed.category;
        metadata.podcast_enclosure_url = episode.audio_url;
        metadata.podcast_rss_url = feed.feed_url;
        changes << QStringLiteral("+ ") + string(feed.title) + QStringLiteral(" · ") + string(metadata.title);
        sources.push_back(std::move(source));
    }
    if (ids.empty() && sources.empty()) {
        statusBar()->showMessage(text("Die Ablage-Regeln ändern nichts.", "The storage rules change nothing."), 6000);
        return;
    }
    const auto transferred = sources.size();
    if (pending && !ids.empty()) {
        QMessageBox::information(this, text("Ablage anwenden", "Apply storage rules"),
            text("Lade zuerst die %L1 fehlenden Folgen, damit alle geplanten Änderungen zusammen ausgeführt werden können.",
                 "Download the %L1 missing episodes first so all planned changes can be applied together.").arg(pending));
        return;
    }
    const auto question = QString(text("%L1 Folgen entfernen, %L2 übertragen?",
                                       "Remove %L1 episodes and transfer %L2?"))
        .arg(static_cast<qulonglong>(ids.size()))
        .arg(static_cast<qulonglong>(transferred));
    QMessageBox confirm(QMessageBox::Question, text("Ablage anwenden", "Apply storage rules"), question,
                        QMessageBox::Yes | QMessageBox::No, this);
    confirm.setTextFormat(Qt::PlainText);
    if (pending) confirm.setInformativeText(text("%L1 Folgen sind noch nicht heruntergeladen.",
                                               "%L1 episodes have yet to be downloaded.").arg(pending));
    confirm.setDetailedText(changes.join(QLatin1Char('\n')));
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes || reviewed != snapshot_) return;
    try {
        transfer_->start_reviewed(*root, std::move(sources), {ids.begin(), ids.end()}, reviewed->database);
        beginTransferProgress(path(reviewed->source_path), static_cast<int>(transferred));
    } catch (const std::exception& error) {
        QMessageBox::warning(this, text("Ablage anwenden", "Apply storage rules"), user_error_text(error, english_));
    }
}
std::vector<Window::PodcastRow> Window::podcastRowsOfFeed(int feed_row) const {
    std::vector<PodcastRow> rows;
    const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(feed_row) : nullptr;
    if (!feed) return rows;
    // A show row expands to its episodes (podcastTree.py:240-250 selected_rows); the
    // episode commands then work on the whole show.
    rows.reserve(feed->episodes.size());
    for (int episode = 0; episode < static_cast<int>(feed->episodes.size()); ++episode)
        rows.push_back(PodcastRow{feed_row, episode});
    return rows;
}

std::vector<Window::PodcastRow> Window::selectedPodcastEpisodes() const {
    std::vector<PodcastRow> rows;
    for (const auto& index : podcast_tree_view_->selectionModel()->selectedRows(0)) {
        const auto place = podcast_tree_->location(index);
        if (place.feed >= 0 && place.episode >= 0) rows.push_back({place.feed, place.episode});
    }
    return rows;
}

bool Window::canQueuePodcastDownloads() const {
    if (!podcasts_ || !podcasts_->opened() || download_cancelling_) return false;
    return podcast_download_running_ || podcast_refresh_run_ != PodcastRefresh::none ||
           (!podcast_poll_.isActive() && !podcasts_->progress().active());
}

std::vector<Window::PodcastRow> Window::resolvePodcastDownloads(const std::vector<PodcastKey>& keys) const {
    // Index only the requests. Scan each relevant feed once, keeping the user's
    // submission order even if the server reordered the episodes or rotated URLs.
    std::map<std::string_view, std::map<std::string_view, std::size_t>> wanted;
    for (std::size_t i = 0; i < keys.size(); ++i)
        wanted[keys[i].first].emplace(keys[i].second, i);
    std::vector<PodcastRow> rows(keys.size());
    for (int i = 0; i < podcast_feeds_->rowCount(); ++i) {
        const auto* feed = podcast_feeds_->feed(i);
        if (!feed || !feed->subscribed) continue;
        const auto show = wanted.find(feed->feed_url);
        if (show == wanted.end()) continue;
        for (int j = 0; j < static_cast<int>(feed->episodes.size()); ++j) {
            const auto& ep = feed->episodes[j];
            const auto match = show->second.find(podcast_episode_id(ep));
            if (match == show->second.end()) continue;
            auto& row = rows[match->second];
            // A repeated GUID is ambiguous. Never substitute a different episode.
            if (row.feed != -1 || !podcast_episode_can_download(ep)) row = {-2, -1};
            else row = {i, j};
        }
    }
    std::erase_if(rows, [](PodcastRow row) { return row.feed < 0; });
    return rows;
}

void Window::clearPodcastQueue() {
    deferred_downloads_.clear();
    download_rows_.clear();
    download_keys_.clear();
    download_submitted_ = download_offset_ = download_completed_ = 0;
    podcast_download_running_ = download_cancelling_ = false;
    sidebar_->setDownloadCounts(0, 0);
    podcast_tree_->setTransferProgress(-1, -1, -1);
}

void Window::updatePodcastQueue(const PodcastProgress& progress) {
    auto* list = sidebar_->downloadList();
    // Only the active prefix needs work on each tick, even for thousands of
    // pending episodes. Submission numbers survive filtering and navigation.
    for (int i = 0; i < list->count();) {
        auto* item = list->item(i);
        const int id = item->data(Qt::UserRole).toInt();
        const int local = id - download_offset_;
        if (local >= progress.current) break;
        const auto row = download_rows_.at(id);
        const auto it = progress.transfers.find(local);
        if (it == progress.transfers.end()) {
            const auto result = podcasts_->episode(row);
            if (result) podcast_feeds_->updateEpisode(row.feed, row.episode, *result);
            podcast_tree_->setTransferProgress(row.feed, row.episode, -1, result ? &*result : nullptr);
            delete list->takeItem(i);
            continue;
        }
        const auto [received, total] = it->second;
        const int value = total > 0 ? static_cast<int>(1000.0 * received / total) : -2;
        item->setData(Qt::UserRole + 1, total > 0 ? QStringLiteral("%1 %").arg(value / 10)
            : received ? QStringLiteral("%1 KB").arg(received / 1024) : text("Lädt…", "Loading…"));
        item->setData(Qt::UserRole + 2, value);
        podcast_tree_->setTransferProgress(row.feed, row.episode, value);
        ++i;
    }
    const int active = static_cast<int>(progress.transfers.size());
    const int waiting = list->count() - active;
    const int total = static_cast<int>(download_rows_.size());
    sidebar_->setDownloadCounts(active, waiting);
    podcast_progress_->setRange(0, total);
    podcast_progress_->setValue(total - list->count());
    if (download_cancelling_)
        setPodcastStatus(text("Downloads werden abgebrochen…", "Cancelling downloads…"));
    else if (!list->count())
        setPodcastStatus(text("Podcasts werden gespeichert…", "Saving podcasts…"));
    else
        setPodcastStatus(text("%1 von %2 geladen · %3 aktiv · %4 warten",
                              "%1 of %2 downloaded · %3 active · %4 queued")
                             .arg(download_completed_ + progress.completed).arg(total).arg(active).arg(waiting));
}

void Window::downloadPodcastRows(std::vector<PodcastRow> rows) {
    if (!canQueuePodcastDownloads()) {
        setPodcastStatus(text("Ein Vorgang läuft noch. Bitte gleich erneut versuchen.",
                              "A task is still running. Please try again shortly."));
        return;
    }
    const bool defer = podcast_refresh_run_ != PodcastRefresh::none;
    const auto directory = defer ? std::nullopt : podcastDirectory();
    if (!defer && !directory) return;
    auto* list = sidebar_->downloadList();
    std::vector<PodcastRow> downloads;
    for (const auto& row : rows) {
        const auto* feed = podcast_feeds_->feed(row.feed);
        if (!feed || row.episode < 0 || row.episode >= static_cast<int>(feed->episodes.size())) continue;
        const auto& episode = feed->episodes[row.episode];
        if (!feed->subscribed || !podcast_episode_can_download(episode) ||
            !download_keys_.insert(podcast_download_identity(episode)).second) continue;
        const auto title = QString::fromStdString(episode.title.empty() ? feed->title : episode.title);
        auto* item = new QListWidgetItem(title, list);
        item->setToolTip(QString::fromStdString(feed->title) + QLatin1Char('\n') + title);
        item->setData(Qt::UserRole, static_cast<int>(defer ? deferred_downloads_.size() : download_rows_.size()));
        item->setData(Qt::UserRole + 1, text("Wartet", "Queued"));
        item->setData(Qt::UserRole + 2, -3);
        podcast_tree_->setTransferProgress(row.feed, row.episode, -3);
        if (defer) {
            deferred_downloads_.emplace_back(feed->feed_url, podcast_episode_id(episode));
        } else {
            downloads.push_back(row);
            download_rows_.push_back(row);
        }
    }
    if (defer) {
        // The refresh keeps its own progress indicator until the catalogue is saved.
        sidebar_->setDownloadCounts(0, list->count());
        podcast_tree_view_->viewport()->update();
        return;
    }
    if (downloads.empty()) {
        if (!podcast_download_running_)
            setPodcastStatus(text("Keine der ausgewählten Folgen steht zum Download bereit.",
                                  "None of the selected episodes are available to download."));
        return;
    }
    if (!podcast_download_running_) {
        failed_downloads_.clear();
        retry_downloads_->hide();
        last_error_.clear();
        podcasts_->download_many(std::move(downloads), *directory);
        podcast_download_running_ = true;
        download_submitted_ = static_cast<int>(download_rows_.size());
        podcast_progress_->show();
        podcast_poll_.start();
        updatePodcastActions();
    } else if (podcasts_->append_downloads(downloads)) {
        download_submitted_ += static_cast<int>(downloads.size());
    }
    podcast_tree_view_->viewport()->update();
    updatePodcastQueue(podcasts_->progress());
}

void Window::addPodcastEpisodeActions(QMenu* menu, const std::vector<PodcastRow>& rows,
                                      int feed_row, bool whole_show) {
    // podcastTree.py:207-215 / localPodcastBrowser.py:313-320 plus the episode menu of
    // the unplayed view: the commands act on the row under the cursor, a show row
    // expands to its episodes. Every entry stays in the menu and is only greyed out
    // (`setEnabled(false)`) when it cannot act, so the menu looks the same everywhere
    // and no entry pretends to work.
    std::vector<PodcastKey> downloadable;
    bool has_download = false;
    const bool single = rows.size() == 1 && rows.front().episode >= 0;
    if (feed_row < 0 && !rows.empty()) feed_row = rows.front().feed;
    const auto* feed =
        (podcast_feeds_ && feed_row >= 0) ? podcast_feeds_->feed(feed_row) : nullptr;
    const bool active = podcasts_ && podcasts_->progress().active();
    for (const auto& row : rows) {
        const auto* entry = podcast_feeds_ ? podcast_feeds_->feed(row.feed) : nullptr;
        if (!entry || row.episode < 0 ||
            row.episode >= static_cast<int>(entry->episodes.size()))
            continue;
        const auto& episode = entry->episodes[static_cast<std::size_t>(row.episode)];
        if (entry->subscribed && podcast_episode_can_download(episode))
            downloadable.emplace_back(entry->feed_url, podcast_episode_id(episode));
        if (podcast_episode_has_download(episode)) has_download = true;
    }
    const PodcastEpisode* single_episode = nullptr;
    if (single && feed && rows.front().episode < static_cast<int>(feed->episodes.size()))
        single_episode = &feed->episodes[static_cast<std::size_t>(rows.front().episode)];
    const bool single_row = single_episode != nullptr;

    auto* play = menu->addAction(text("Wiedergeben", "Play"));
    play->setEnabled(single_row && has_download);
    if (single_row) {
        const auto row = rows.front();
        connect(play, &QAction::triggered, this, [this, row] { playPodcastEpisode(row); });
    }
    auto* download = menu->addAction(
        single ? text("Folge laden", "Load episode") : text("Folgen laden", "Load episodes"));
    download->setEnabled(!downloadable.empty() && canQueuePodcastDownloads());
    // A modal menu can outlive the refresh that was active when it opened.
    connect(download, &QAction::triggered, this,
            [this, keys = std::move(downloadable), root = displayed_podcast_root_] {
        if (root == displayed_podcast_root_) downloadPodcastRows(resolvePodcastDownloads(keys));
    });
    auto* send = menu->addAction(whole_show ? text("Geladene Folgen auf den iPod…", "Send downloads to the iPod…")
        : rows.size() > 1 ? text("%L1 Folgen auf den iPod…", "Send %L1 episodes to the iPod…").arg(rows.size())
                          : text("Auf den iPod", "To the iPod"));
    send->setEnabled(!rows.empty() && deviceRootOf(device_snapshot_).has_value() &&
                     !active && !busy_ && !transfer_->progress().active());
    connect(send, &QAction::triggered, this, [this, rows, whole_show] { transferPodcastRows(rows, whole_show); });
    auto* remove_download = menu->addAction(text("Download entfernen…", "Remove download…"));
    remove_download->setEnabled(!active && has_download);
    connect(remove_download, &QAction::triggered, this,
            [this, rows] { queuePodcastChanges(rows, 0); });
    menu->addSeparator();
    auto* listened = menu->addAction(text("Als gespielt markieren", "Mark as played"));
    listened->setEnabled(!active && !rows.empty());
    connect(listened, &QAction::triggered, this,
            [this, rows] { queuePodcastChanges(rows, 1); });
    auto* unlistened = menu->addAction(text("Als ungehört markieren", "Mark as unplayed"));
    unlistened->setEnabled(!active && !rows.empty());
    connect(unlistened, &QAction::triggered, this,
            [this, rows] { queuePodcastChanges(rows, 2); });
    // The show entries of the reference's episode menu. "Im iTunes Store anzeigen" has
    // no counterpart in this application, so it is left out instead of being a dead
    // entry.
    menu->addSeparator();
    auto* info = menu->addAction(text("Podcastinformationen…", "Podcast Info…"));
    info->setEnabled(feed != nullptr);
    connect(info, &QAction::triggered, this,
            [this, feed_row] { showPodcastInformation(feed_row); });
    auto* favorite = menu->addAction(text("Zu Favoriten hinzufügen", "Add to Favorites"));
    favorite->setCheckable(true);
    favorite->setChecked(feed != nullptr && feed->favorite);
    favorite->setEnabled(feed != nullptr && !active);
    connect(favorite, &QAction::triggered, this, [this, feed_row](bool checked) {
        queuePodcastChanges(std::vector<PodcastRow>{{feed_row, -1}}, 3, checked);
    });
    auto* dislike = menu->addAction(text("Gefällt mir nicht", "Dislike"));
    dislike->setCheckable(true);
    dislike->setChecked(single_row && single_episode->disliked);
    dislike->setEnabled(single_row && !active);
    if (single_row) {
        const auto row = rows.front();
        connect(dislike, &QAction::triggered, this, [this, row](bool checked) {
            queuePodcastChanges(std::vector<PodcastRow>{row}, 4, checked);
        });
    }
    menu->addSeparator();
    auto* save = menu->addAction(text("Folge speichern…", "Save episode…"));
    save->setEnabled(single_row && has_download);
    auto* copy = menu->addAction(text("Kopieren", "Copy"));
    copy->setEnabled(single_row);
    if (single_row) {
        const auto row = rows.front();
        connect(save, &QAction::triggered, this, [this, row] { savePodcastEpisode(row); });
        connect(copy, &QAction::triggered, this,
                [this, row] { copyPodcastEpisodeTitle(row); });
    }
    auto* copy_url = menu->addAction(text("Podcast-URL kopieren", "Copy Podcast URL"));
    copy_url->setEnabled(feed != nullptr);
    connect(copy_url, &QAction::triggered, this,
            [this, feed_row] { copyPodcastFeedUrl(feed_row); });
    if (whole_show) addPodcastMembershipAction(menu, feed_row);
}
void Window::showPodcastInformation(int feed_row) {
    const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(feed_row) : nullptr;
    if (!feed) return;
    const auto title =
        QString::fromStdString(feed->title.empty() ? feed->feed_url : feed->title);
    QStringList lines;
    if (!feed->author.empty())
        lines << text("Anbieter: ", "Author: ") + QString::fromStdString(feed->author);
    if (!feed->category.empty())
        lines << text("Kategorie: ", "Category: ") + QString::fromStdString(feed->category);
    if (!feed->language.empty())
        lines << text("Sprache: ", "Language: ") + QString::fromStdString(feed->language);
    if (feed->favorite) lines << text("Favorit", "Favorite");
    lines << text("Folgen: ", "Episodes: ") +
                 QString::number(static_cast<qulonglong>(feed->episodes.size()));
    lines << text("Adresse: ", "Feed URL: ") + QString::fromStdString(feed->feed_url);
    QMessageBox box(this);
    box.setObjectName(QStringLiteral("podcastInformation"));
    box.setWindowTitle(text("Podcastinformationen", "Podcast Information"));
    box.setIcon(QMessageBox::Information);
    box.setText(title);
    box.setInformativeText(lines.join(QLatin1Char('\n')));
    box.setStandardButtons(QMessageBox::Ok);
    box.exec();
}

void Window::savePodcastEpisode(const PodcastRow& row) {
    const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(row.feed) : nullptr;
    if (!feed || row.episode < 0 || row.episode >= static_cast<int>(feed->episodes.size()))
        return;
    const auto& episode = feed->episodes[static_cast<std::size_t>(row.episode)];
    if (!podcast_episode_has_download(episode)) {
        statusBar()->showMessage(text("Die Folge ist noch nicht heruntergeladen.",
                                      "The episode is not downloaded yet."),
                                 5000);
        return;
    }
    const auto source = path_from_utf8(episode.downloaded_path);
    const auto suggested = path(source.filename());
    const auto target = QFileDialog::getSaveFileName(
        this, text("Folge speichern", "Save episode"), QDir::home().filePath(suggested),
        text("Audiodateien (*.mp3 *.m4a *.aac *.ogg *.oga *.opus);;Alle Dateien (*)",
             "Audio files (*.mp3 *.m4a *.aac *.ogg *.oga *.opus);;All files (*)"));
    if (target.isEmpty()) return;
    std::error_code error;
    std::filesystem::copy_file(source, fs_path(target),
                               std::filesystem::copy_options::overwrite_existing, error);
    if (error) {
        QMessageBox::warning(this, text("Folge speichern", "Save episode"),
                             QString::fromStdString(error.message()));
        return;
    }
    statusBar()->showMessage(text("Folge gespeichert: ", "Episode saved: ") + target, 5000);
}

void Window::copyPodcastEpisodeTitle(const PodcastRow& row) {
    const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(row.feed) : nullptr;
    if (!feed || row.episode < 0 || row.episode >= static_cast<int>(feed->episodes.size()))
        return;
    const auto& episode = feed->episodes[static_cast<std::size_t>(row.episode)];
    const auto title =
        QString::fromStdString(episode.title.empty() ? episode.guid : episode.title);
    QApplication::clipboard()->setText(title);
    statusBar()->showMessage(text("Kopiert: ", "Copied: ") + title, 3000);
}

void Window::copyPodcastFeedUrl(int feed_row) {
    const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(feed_row) : nullptr;
    if (!feed) return;
    QApplication::clipboard()->setText(QString::fromStdString(feed->feed_url));
    statusBar()->showMessage(text("Podcast-URL kopiert.", "Podcast URL copied."), 3000);
}

void Window::playPodcastEpisode(const PodcastRow& row) {
    const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(row.feed) : nullptr;
    if (!feed || row.episode < 0 || row.episode >= static_cast<int>(feed->episodes.size()))
        return;
    const auto& episode = feed->episodes[static_cast<std::size_t>(row.episode)];
    if (!podcast_episode_has_download(episode)) {
        statusBar()->showMessage(text("Die Folge ist noch nicht heruntergeladen.",
                                      "The episode is not downloaded yet."), 5000);
        return;
    }
    if (!LocalPlayer::supported()) {
        statusBar()->showMessage(text("Wiedergabe wird auf dieser Plattform nicht unterstützt.",
                                      "Playback is not supported on this platform."), 5000);
        return;
    }
    const auto title = QString::fromStdString(episode.title.empty() ? episode.guid : episode.title);
    auto current = std::make_shared<LibraryTrack>();
    current->category = MediaCategory::podcasts;
    current->title = title.toStdString();
    current->artist = feed->author;
    current->album = feed->title;
    current->local_path = path_from_utf8(episode.downloaded_path);
    playback_queue_ = {std::move(current)};
    if (playAtIndex(0, podcastIcon(*feed)))
        setPodcastStatus(text("Wiedergabe: ", "Playing: ") + title);
}

void Window::queuePodcastChanges(const std::vector<PodcastRow>& rows, int action,
                                 bool value) {
    if (rows.empty() || !podcasts_ || !podcasts_->opened() || podcast_poll_.isActive() ||
        podcasts_->progress().active()) return;
    if (action == 3) {
        podcast_change_message_ = value ? text("Zu Favoriten hinzugefügt.", "Added to favorites.")
                                        : text("Aus Favoriten entfernt.", "Removed from favorites.");
        podcasts_->set_favorite(rows.front().feed, value);
    } else if (action == 4) {
        podcast_change_message_ = value ? text("Als „Gefällt mir nicht“ markiert.", "Marked as disliked.")
                                        : text("Markierung entfernt.", "Mark removed.");
        podcasts_->set_disliked(rows.front().feed, rows.front().episode, value);
    } else {
        std::vector<PodcastRow> changes;
        for (const auto& row : rows) {
            const auto* feed = podcast_feeds_->feed(row.feed);
            if (!feed || row.episode < 0 || row.episode >= static_cast<int>(feed->episodes.size())) continue;
            if (action == 0 && !podcast_episode_has_download(feed->episodes[row.episode])) continue;
            changes.push_back(row);
        }
        if (changes.empty()) return;
        const auto change = action == 0 ? EpisodeChange::remove_download :
                            action == 1 ? EpisodeChange::played : EpisodeChange::unplayed;
        if (action == 0)
            podcast_change_message_ = text("Download entfernt.", "Download removed.");
        else
            podcast_change_message_ = action == 1 ? text("Als gespielt markiert.", "Marked as played.")
                                                  : text("Als ungehört markiert.", "Marked as unplayed.");
        podcasts_->change_episodes(std::move(changes), change);
    }
    podcast_change_running_ = true;
    podcast_progress_->setRange(0, 0);
    podcast_progress_->show();
    podcast_poll_.start();
}

void Window::fillPodcastDownloadsTable(QTableWidget* table) {
    if (!table || !podcast_feeds_) return;
    // Every episode with a readable file, the same state "Download entfernen…" tests
    // (podcastTree.py:212). The row keeps feed and episode so the removal can address them.
    QSignalBlocker block(table);
    table->setRowCount(0);
    for (int feed_row = 0; feed_row < podcast_feeds_->rowCount(); ++feed_row) {
        const auto* feed = podcast_feeds_->feed(feed_row);
        if (!feed) continue;
        for (int episode_row = 0; episode_row < static_cast<int>(feed->episodes.size());
             ++episode_row) {
            const auto& episode = feed->episodes[static_cast<std::size_t>(episode_row)];
            if (!podcast_episode_has_download(episode)) continue;
            const auto row = table->rowCount();
            table->insertRow(row);
            auto* show = new QTableWidgetItem(QString::fromStdString(feed->title));
            show->setData(Qt::UserRole, feed_row);
            show->setData(Qt::UserRole + 1, episode_row);
            table->setItem(row, 0, show);
            auto* title = new QTableWidgetItem(
                QString::fromStdString(episode.title.empty() ? episode.guid : episode.title));
            title->setToolTip(QString::fromStdString(episode.downloaded_path));
            table->setItem(row, 1, title);
            QString size;
            std::error_code ignored;
            const auto bytes =
                std::filesystem::file_size(path_from_utf8(episode.downloaded_path), ignored);
            if (!ignored) size = QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
            table->setItem(row, 2, new QTableWidgetItem(size));
        }
    }
    if (table->rowCount() > 0) table->selectRow(0);
}

void Window::refreshPodcastDownloads() {
    if (podcast_downloads_table_) fillPodcastDownloadsTable(podcast_downloads_table_);
}

void Window::showPodcastDownloads() {
    if (!podcasts_ || !podcasts_->opened()) return;
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("podcastDownloadsDialog"));
    dialog.setWindowTitle(text("Podcast-Downloads", "Podcast downloads"));
    dialog.resize(760, 420);
    auto* layout = new QVBoxLayout(&dialog);
    auto* hint = new QLabel;
    hint->setObjectName(QStringLiteral("podcastDownloadsHint"));
    hint->setWordWrap(true);
    hint->setText(text("„Download entfernen“ löscht nur Dateien aus dem Download-Ordner von DeinTunes. "
                       "Importierte Originale, gemeinsam genutzte Dateien und iPod-Kopien bleiben erhalten.",
                       "“Remove download” only deletes files from the DeinTunes download folder. "
                       "Imported originals, shared files and iPod copies are kept."));
    layout->addWidget(hint);
    auto* table = new QTableWidget(0, 3);
    table->setObjectName(QStringLiteral("podcastDownloadsTable"));
    table->setHorizontalHeaderLabels({text("Sendung", "Show"), text("Folge", "Episode"),
                                      text("Größe", "Size")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    table->setColumnWidth(0, 220);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(table, 1);
    podcast_downloads_table_ = table;
    fillPodcastDownloadsTable(table);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* remove = buttons->addButton(text("Download entfernen…", "Remove download…"),
                                      QDialogButtonBox::ActionRole);
    remove->setObjectName(QStringLiteral("podcastDownloadsRemove"));
    remove->setEnabled(table->rowCount() > 0);
    connect(remove, &QPushButton::clicked, &dialog, [this, table, remove] {
        const auto row = table->currentRow();
        if (row < 0 || !table->item(row, 0)) return;
        const auto feed_row = table->item(row, 0)->data(Qt::UserRole).toInt();
        const auto episode_row = table->item(row, 0)->data(Qt::UserRole + 1).toInt();
        queuePodcastChanges(std::vector<PodcastRow>{{feed_row, episode_row}}, 0);
        remove->setEnabled(table->rowCount() > 1);
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, [&dialog] { dialog.reject(); });
    layout->addWidget(buttons);
    dialog.exec();
    podcast_downloads_table_ = nullptr;
}


void Window::openPodcastDownloadFolder() {
    // podsyncHeader.py:197 browser.download_folder: the PC catalogue's download directory
    // (local_store.py:39), or the device catalogue's own folder on the iPod.
    const auto directory = podcastDirectory();
    if (!directory) return;
    std::error_code ignored;
    std::filesystem::create_directories(*directory, ignored);
    QDesktopServices::openUrl(QUrl::fromLocalFile(path(*directory)));
}





void Window::sendPodcastToDevice() {
    if (currentPage() == kPagePodcasts && podcast_local_) {
        auto selection = selectedPodcastEpisodes();
        if (!selection.empty()) {
            transferPodcastRows(std::move(selection));
            return;
        }
    }
    if (!podcasts_ || !podcast_feeds_ || !podcast_episodes_ || !podcast_episode_filter_) return;
    const int feed_row = podcast_feed_table_->currentIndex().row() >= 0
                             ? podcast_feed_table_->currentIndex().row()
                             : podcastSelectedFeedRow();
    const int episode_row =
        podcast_episode_filter_->mapToSource(podcast_episode_table_->currentIndex()).row();
    transferPodcastRows(std::vector<PodcastRow>{{feed_row, episode_row}});
}

void Window::transferPodcastRows(std::vector<PodcastRow> rows, bool whole_show) {
    if (busy_ || !podcasts_ || podcasts_->progress().active() || transfer_->progress().active()) return;
    std::vector<ipod::TransferSource> sources;
    std::set<std::filesystem::path> seen;
    std::size_t missing = 0;
    for (const auto& row : rows) {
        const auto* feed = podcast_feeds_ ? podcast_feeds_->feed(row.feed) : nullptr;
        if (!feed || row.episode < 0 || row.episode >= static_cast<int>(feed->episodes.size()))
            continue;
        const auto& episode = feed->episodes[static_cast<std::size_t>(row.episode)];
        std::error_code ignored;
        const auto file = fs_path(QString::fromStdString(episode.downloaded_path));
        if (episode.downloaded_path.empty() || !std::filesystem::is_regular_file(file, ignored)) {
            ++missing;
            continue;
        }
        if (!seen.insert(file).second) continue;
        // Everything the feed knows about the episode travels with the file, so the
        // device track carries the show, the enclosure URL and the episode GUID.
        // The file's own tags still fill whatever is left empty here.
        ipod::TransferSource source;
        source.file = file;
        source.kind = ipod::MediaKind::podcast;
        auto& metadata = source.metadata;
        metadata.kind = ipod::MediaKind::podcast;
        metadata.title = episode.title.empty() ? episode.guid : episode.title;
        metadata.album = feed->title;
        metadata.artist = feed->author;
        metadata.album_artist = feed->author;
        metadata.show_name = feed->title;
        metadata.episode_id = episode.guid;
        metadata.description = episode.description;
        metadata.comment = episode.description;
        metadata.category = feed->category;
        metadata.genre = feed->category;
        metadata.podcast_enclosure_url = episode.audio_url;
        metadata.podcast_rss_url = feed->feed_url;
        sources.push_back(std::move(source));
    }
    if (sources.empty()) {
        // "Selected episodes cannot be added yet" (podcastBrowser.py:3028). The reference
        // puts pending episodes into a sync plan and downloads them during the sync; the
        // port transfers the files it already has.
        const auto message = text("Die Folgen sind noch nicht heruntergeladen.",
                                  "The episodes are not downloaded yet.");
        setPodcastStatus(message);
        statusBar()->showMessage(message);
        return;
    }

    transferSelection(std::move(sources), true, missing, whole_show || rows.size() > 1);
}

void Window::transferSelection(std::vector<ipod::TransferSource> sources, bool episodes,
                               std::size_t missing, bool ask) {
    const auto device = device_snapshot_;
    const auto root = deviceRootOf(device);
    if (!root || !device->database) {
        const auto message = text("Kein iPod verbunden.", "No iPod connected.");
        if (episodes) setPodcastStatus(message);
        statusBar()->showMessage(message);
        return;
    }
    if (ask) {
        QStringList titles;
        for (const auto& source : sources) {
            auto title = QString::fromStdString(source.metadata.title).simplified();
            if (title.isEmpty()) title = path(source.file.stem());
            const auto context = QString::fromStdString(source.kind == ipod::MediaKind::podcast
                ? source.metadata.show_name : source.metadata.artist).simplified();
            if (!context.isEmpty() && context != title) title += QStringLiteral(" · ") + context;
            titles << title;
        }
        const auto question = episodes
            ? (sources.size() == 1 ? text("Eine Folge auf den iPod übertragen?", "Transfer one episode to the iPod?")
                                   : text("%L1 Folgen auf den iPod übertragen?", "Transfer %L1 episodes to the iPod?").arg(sources.size()))
            : text("%L1 Titel auf den iPod übertragen?", "Transfer %L1 tracks to the iPod?").arg(sources.size());
        QMessageBox confirm(QMessageBox::Question, text("Übertragung bestätigen", "Confirm transfer"),
                            question, QMessageBox::Yes | QMessageBox::No, this);
        confirm.setTextFormat(Qt::PlainText);
        if (missing)
            confirm.setInformativeText(text("Nicht lokal verfügbar oder nicht unterstützt: %L1. Diese werden übersprungen.",
                                            "Unavailable or unsupported items skipped: %L1.").arg(missing));
        confirm.setDetailedText(titles.join(QLatin1Char('\n')));
        confirm.setDefaultButton(QMessageBox::No);
        if (confirm.exec() != QMessageBox::Yes || device != device_snapshot_) return;
    }

    const auto files = static_cast<int>(sources.size());
    try {
        transfer_->start_reviewed(*root, std::move(sources), {}, device->database);
    } catch (const std::exception& error) {
        statusBar()->showMessage(user_error_text(error, english_));
        return;
    }
    beginTransferProgress(path(device->source_path), files);
}

} // namespace deintunes::desktop::qt
