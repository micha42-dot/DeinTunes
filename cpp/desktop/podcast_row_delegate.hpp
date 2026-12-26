// SPDX-License-Identifier: MIT
// Podcast series, episode rows and previews for the flat podcast lists.
#pragma once
#include "design.hpp"
#include "item_delegate.hpp"
#include <QApplication>
#include <QEvent>
#include <QFont>
#include <QFontMetrics>
#include <QIcon>
#include <QModelIndex>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPolygonF>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QString>
#include <QTextLayout>
#include <QTreeView>
#include <algorithm>
#include <functional>
#include <map>

namespace deintunes::desktop::qt {

class PodcastRowDelegate final : public TrackRowDelegate {
public:
    // The reference's DESCRIPTION_ROLE (podcastShowDelegate.py:12).
    static constexpr int DescriptionRole = Qt::UserRole + 32;
    // Card data of the flat rows ("Ungespielt", "Geladene", "Neueste Podcasts"):
    // the show's own name above the episode, its publication date and its
    // length (PodcastTreeModel roles).
    static constexpr int ShowTitleRole = Qt::UserRole + 33;
    static constexpr int DateTextRole = Qt::UserRole + 34;
    static constexpr int DurationTextRole = Qt::UserRole + 35;
    // Interaction of the card: the notes are expanded ("mehr"/"weniger") and the
    // episode has a local copy the play glyph can start.
    static constexpr int ExpandedRole = Qt::UserRole + 36;
    static constexpr int PlayableRole = Qt::UserRole + 37;
    // Download progress of one episode: -1 = none, -2 = running with an unknown size,
    // otherwise 0…1000 per mille (PodcastTreeModel::ProgressRole). The row paints a
    // filling ring instead of the play glyph while the episode loads.
    static constexpr int ProgressRole = Qt::UserRole + 38;
    // True on the row below an expanded episode: the full show notes (podcastTree.py:149-167).
    // Mirrors PodcastTreeModel::DetailRole.
    static constexpr int DetailRole = Qt::UserRole + 39;
    static constexpr int DownloadableRole = Qt::UserRole + 42;

    explicit PodcastRowDelegate(QObject* parent = nullptr) : TrackRowDelegate(parent) {}

    // The window owns the actions: the glyph plays or downloads, the link toggles the
    // notes. The delegate only reports the click.
    std::function<void(const QModelIndex&)> play_requested;
    std::function<void(const QModelIndex&)> toggle_notes;
    std::function<void(const QPoint&)> menu_requested;
    bool latest_list = false;
    // gui/widgets/podcastBrowser.py:676-678: the compact row shows its quick button
    // ("Schnell-Buttons in Zeilen", settings key `podsync_quick_actions`) only while
    // the switch is on; "mehr"/"weniger" belongs to the card and stays.
    bool quick_actions = true;
    // The card writes the link and the glyph hint itself, so it needs the language the
    // window currently shows (retranslate() pushes both flags).
    bool english = false;
    bool single_series = false;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        // Date, duration and status use ResizeToContents. Measuring those
        // columns must not fetch the episode description again.
        if (index.column() != 0) {
            if (latest_list || index.data(ShowTitleRole).isValid()) return QSize(0, 0);
            return QStyledItemDelegate::sizeHint(option, index);
        }
        // The description row below an episode grows with its wrapped text.
        if (index.data(DetailRole).toBool())
            return QSize(0, detailHeight(option, index));
        // A flat row carries the show's name; it gets the card layout below.
        if (latest_list || index.data(ShowTitleRole).isValid())
            return QSize(0, cardHeight(option, index));
        // The title column stretches to the viewport. Only its height
        // matters here, so measuring it need not request or decode artwork.
        const auto line = option.fontMetrics.height();
        const int minimum = single_series ? 30 : style::design::PODCAST_ROW_ICON + 4;
        const int content = plain(index).isEmpty() ? line + 8 : line + QFontMetrics(detailFont(option.font)).height() + 11;
        return QSize(0, std::max(minimum, content));
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        if (index.column() != 0) {
            TrackRowDelegate::paint(painter, option, index);
            if (single_series && index.row() > 0) paintDivider(painter, option.rect);
            return;
        }
        // The description row below an expanded episode: the full show notes, wrapped
        // (podcastTree.py:15-57: the reference's read-only box fits 48 px up to 220 px and
        // scrolls the rest; the row offers "mehr" for that part instead).
        if (index.data(DetailRole).toBool()) {
            paintDetail(painter, option, index);
            return;
        }
        // "Ungespielt"/"Neueste Podcasts": a card with the show above the episode.
        if (latest_list || index.data(ShowTitleRole).isValid()) {
            paintCard(painter, option, index);
            return;
        }
        const auto description = plain(index);
        // -1 = no download running, -2 = running without a known size, else per mille.
        const auto progress_role = index.data(ProgressRole);
        const bool transferring = progress_role.isValid() && progress_role.toInt() != -1;
        if (!single_series && description.isEmpty()) {
            QStyleOptionViewItem row(option);
            initStyleOption(&row, index);
            if (row.icon.isNull()) row.icon = fallbackArtwork();
            row.features.setFlag(QStyleOptionViewItem::HasDecoration, true);
            row.decorationSize = QSize(style::design::PODCAST_ROW_ICON, style::design::PODCAST_ROW_ICON);
            row.state.setFlag(QStyle::State_HasFocus, false);
            row.state.setFlag(QStyle::State_KeyboardFocusChange, false);
            const auto* widget = option.widget;
            (widget ? widget->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &row, painter, widget);
            if (option.state & QStyle::State_Selected)
                painter->fillRect(QRect(option.rect.left(), option.rect.top(), 2, option.rect.height()), QColor(style::accent()));
            // The default delegate paints the title across the row; the ring sits on top
            // of its right end with its own little disc.
            if (transferring) {
                constexpr int kRing = 18;
                const auto area = option.rect.adjusted(6, 0, -6, 0);
                paintTransferRing(painter, option,
                                  QRect(area.right() - kRing + 1,
                                        area.center().y() - kRing / 2, kRing, kRing),
                                  progress_role.toInt());
            }
            return;
        }
        // In the series view the cover already identifies the show in the heading.
        QIcon icon;
        if (!single_series) {
            QStyleOptionViewItem background(option);
            initStyleOption(&background, index);
            icon = take_item_decoration(background);
            if (icon.isNull()) icon = fallbackArtwork();
        }
        paint_item_background(painter, option, index);
        if (single_series && index.row() > 0) paintDivider(painter, option.rect);

        const auto area = option.rect.adjusted(6, 0, -6, 0);
        const QColor primary(style::text_primary());
        const QColor muted(style::text_secondary());

        // podcastShowDelegate.py:49: the show's artwork sits left of the two lines, so
        // the text starts behind it.
        int left = area.left();
        if (!icon.isNull()) {
            constexpr int kIconSize = style::design::PODCAST_ROW_ICON;
            const auto icon_rect = QRect(left, area.center().y() - kIconSize / 2, kIconSize, kIconSize);
            icon.paint(painter, icon_rect, Qt::AlignCenter);
            left = icon_rect.right() + 8;
        }
        constexpr int kRing = 18;
        const auto text_width =
            std::max(0, area.right() - left + 1 - (transferring ? kRing + 8 : 0));

        painter->save();
        painter->setFont(option.font);
        painter->setPen(primary);
        // Geraeteliste: Playcount des iPods steht direkt am Folgentitel
        // ("Folge · 2x gehoert"); reines DisplayRole bleibt plain.
        const auto play_suffix =
            index.data(Qt::UserRole + 41).toString(); // PlayCountRole
        const auto title_text =
            option.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString() + play_suffix,
                                          Qt::ElideRight, text_width);
        const auto small = detailFont(option.font);
        const QFontMetrics notes(small);
        const bool preview = !description.isEmpty() && !(single_series && (option.state & QStyle::State_Open));
        const int title_height = option.fontMetrics.height();
        const int block = title_height + (preview ? 2 + notes.height() : 0);
        const int top = area.top() + (area.height() - block) / 2;
        painter->drawText(QRect(left, top, text_width, title_height), Qt::AlignLeft | Qt::AlignVCenter, title_text);
        if (preview) {
            painter->setFont(small);
            painter->setPen(muted);
            painter->drawText(QRect(left, top + title_height + 2, text_width, notes.height()),
                              Qt::AlignLeft | Qt::AlignVCenter,
                              notes.elidedText(description.left(preview_limit), Qt::ElideRight, text_width));
        }
        painter->restore();
        if (transferring)
            paintTransferRing(painter, option,
                              QRect(area.right() - kRing + 1, area.center().y() - kRing / 2,
                                    kRing, kRing),
                              progress_role.toInt());
    }

    bool editorEvent(QEvent* event, QAbstractItemModel* model,
                     const QStyleOptionViewItem& option, const QModelIndex& index) override {
        if (index.column() == 0 && event->type() == QEvent::MouseButtonRelease) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton) {
                const auto position = mouse->position().toPoint();
                // The description row: the "mehr"/"weniger" link reveals the rest of the
                // notes (the reference scrolls its box instead, podcastTree.py:36-57).
                if (index.data(DetailRole).toBool()) {
                    if (detailShowsLink(option, index) &&
                        detailLink(option).contains(position) && toggle_notes) {
                        toggle_notes(index);
                        return true;
                    }
                    return QStyledItemDelegate::editorEvent(event, model, option, index);
                }
                if (latest_list || index.data(ShowTitleRole).isValid()) {
                    const auto geometry = cardGeometry(option, index);
                    if (geometry.menu.contains(position) && menu_requested) {
                        menu_requested(position);
                        return true;
                    }
                    if (geometry.play.contains(position) && play_requested && !transferring(index)) {
                        play_requested(index);
                        return true;
                    }
                    if (geometry.more.contains(position) && toggle_notes) {
                        toggle_notes(index);
                        return true;
                    }
                }
            }
        }
        // Kein Hover-Popup auf der Geraeteseite: Qt fragt Tooltips ueber
        // helpEvent(); false lassen heisst, nichts einzublenden. Der Katalog
        // liefert ohnehin keine Tooltip-Texte mehr (siehe PodcastTreeModel).
        if (event->type() == QEvent::ToolTip) return false;
        if (event->type() == QEvent::WhatsThis) return false;
        return QStyledItemDelegate::editorEvent(event, model, option, index);
    }

    bool helpEvent(QHelpEvent*, QAbstractItemView*, const QStyleOptionViewItem&,
                   const QModelIndex&) override {
        // Kein Hover-Popup: Die Neueste-Karte klappt per Klick auf, nicht per
        // Mausberuehrung. False unterdrueckt Tooltip/WhatsThis vollstaendig.
        return false;
    }

    // Missing artwork retains the same cover gutter as a fetched image. This is
    // a neutral podcast symbol, never a substitute show image or content state.
    static QIcon fallbackArtwork() {
        static std::map<style::Theme, QIcon> cache;
        if (const auto found = cache.find(style::active_theme); found != cache.end()) return found->second;
        QPixmap tile(160, 160); tile.setDevicePixelRatio(2); tile.fill(Qt::transparent);
        QPainter painter(&tile); painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(QRect(0, 0, 80, 80), QColor(style::surface_raised()));
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawPixmap(QRect(24, 24, 32, 32),
                           style::symbol_icon(style::Symbol::podcast).pixmap(QSize(16, 16), 2.0));
        painter.end();
        const auto icon = style::cover_icon(tile);
        cache.emplace(style::active_theme, icon);
        return icon;
    }
private:
    static void paintDivider(QPainter* painter, const QRect& row) {
        // A top rule keeps expanded notes attached to the preceding episode.
        painter->fillRect(row.left(), row.top(), row.width(), 1, QColor(style::border_subtle()));
    }
    // The wrapped height of a row's notes is asked for by paintCard(), the "mehr" test
    // and sizeHint() alike; wrapping the whole text for each of them is what made a
    // long episode list slow. Text content and font metrics belong in the key:
    // two descriptions of equal length can wrap to different heights.
    struct NotesKey {
        int width = 0;
        int font_height = 0;
        int font_width = 0;
        QString text;
        bool operator<(const NotesKey& other) const {
            if (width != other.width) return width < other.width;
            if (font_height != other.font_height) return font_height < other.font_height;
            if (font_width != other.font_width) return font_width < other.font_width;
            return text < other.text;
        }
    };
    int notesHeight(const QFontMetrics& metrics, const QModelIndex& index, const QString& notes,
                    int width) const {
        if (notes.isEmpty() || width <= 0) return 0;
        (void)index;
        const NotesKey key{width, metrics.height(), metrics.averageCharWidth(), notes};
        if (const auto found = notes_height_.find(key); found != notes_height_.end())
            return found->second;
        const auto height =
            metrics.boundingRect(QRect(0, 0, width, 100000), Qt::AlignLeft | Qt::TextWordWrap, notes)
                .height();
        if (notes_height_.size() >= 256 || cached_characters_ + notes.size() > 1000000) {
            notes_height_.clear(); cached_characters_ = 0;
        }
        notes_height_.emplace(key, height);
        cached_characters_ += notes.size();
        return height;
    }

    mutable std::map<NotesKey, int> notes_height_;
    mutable qsizetype cached_characters_ = 0;

    // The link of the card. Geometry, click area and painter read the same label, so
    // the reserved width matches the word the active language shows.
    QString more_label(bool expanded) const {
        if (english) return expanded ? QStringLiteral("less") : QStringLiteral("more");
        return expanded ? QStringLiteral("weniger") : QStringLiteral("mehr");
    }

    // ── the description row below an expanded episode ────────────────────────
    // podcastTree.py:15-57: the reference puts a read-only box under the episode that fits
    // its wrapped text between 48 px and 220 px and scrolls anything longer. A painted row
    // cannot scroll, so it shows the same 48..220 px and offers "mehr" for the rest.
    static constexpr int detail_min_height = 48;
    static constexpr int detail_max_height = 220;
    static constexpr int detail_link_height = 18;
    QRect detailArea(const QStyleOptionViewItem& option) const {
        return option.rect.adjusted(10, 6, -10, -6);
    }
    QFont detailFont(const QFont& base) const {
        auto font = base;
        font.setPointSizeF(std::max(7.0, base.pointSizeF() - 1.0));
        return font;
    }
    int detailTextWidth(const QStyleOptionViewItem& option) const {
        if (option.rect.width() > 0) return std::max(1, option.rect.width() - 20);
        const auto* tree = qobject_cast<const QTreeView*>(option.widget);
        // The notes span all columns. Leave room for a show, an episode and
        // the notes' own indentation when measuring before the view lays out.
        return std::max(1, (tree ? tree->viewport()->width() - 3 * tree->indentation() : 640) - 20);
    }
    int detailTextHeight(const QStyleOptionViewItem& option, const QModelIndex& index) const {
        const auto notes = index.data(Qt::DisplayRole).toString();
        if (notes.isEmpty()) return 0;
        const QFontMetrics metrics(detailFont(option.font));
        return notesHeight(metrics, index, notes, detailTextWidth(option));
    }
    bool detailShowsLink(const QStyleOptionViewItem& option, const QModelIndex& index) const {
        const int text = detailTextHeight(option, index);
        return text > 0 && text + 12 > detail_max_height;
    }
    // Where the link sits; paintDetail() and editorEvent() share it.
    QRect detailLink(const QStyleOptionViewItem& option) const {
        const auto area = detailArea(option);
        const QFontMetrics metrics(detailFont(option.font));
        const int width = metrics.horizontalAdvance(more_label(true)) + 8;
        return QRect(area.right() - width + 1, area.bottom() - detail_link_height + 1, width,
                     detail_link_height);
    }
    int detailHeight(const QStyleOptionViewItem& option, const QModelIndex& index) const {
        const int text = detailTextHeight(option, index);
        if (text <= 0) return detail_min_height;
        const int natural = text + 12; // the 6 px margins of detailArea()
        if (natural <= detail_min_height) return detail_min_height;
        if (index.data(ExpandedRole).toBool()) return natural + detail_link_height;
        // Long notes keep the reference's box height; "mehr" reveals the rest.
        return natural > detail_max_height ? detail_max_height : natural;
    }
    void paintDetail(QPainter* painter, const QStyleOptionViewItem& option,
                     const QModelIndex& index) const {
        paint_item_background(painter, option, index);
        const auto notes = index.data(Qt::DisplayRole).toString();
        if (notes.isEmpty()) return;
        const auto area = detailArea(option);
        const QColor muted(style::text_secondary());
        const bool expanded = index.data(ExpandedRole).toBool();
        const bool link = detailShowsLink(option, index) || expanded;
        painter->save();
        painter->setRenderHint(QPainter::TextAntialiasing, true);
        painter->setFont(detailFont(option.font));
        painter->setPen(muted);
        auto text_rect = area;
        // The link keeps its own line below the text.
        if (link) text_rect.setBottom(area.bottom() - detail_link_height);
        painter->drawText(text_rect, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, notes);
        if (link) {
            painter->setPen(QColor(style::accent()));
            painter->drawText(detailLink(option), Qt::AlignRight | Qt::AlignVCenter,
                              more_label(expanded));
        }
        painter->restore();
    }

    static constexpr int card_inset = 6;
    static constexpr int preview_limit = 2048;

    struct CardGeometry {
        QRect icon;
        QRect meta;
        QRect title;
        QRect duration;
        QRect play;
        QRect menu;
        QRect more;
        QRect notes;
        QString first_line;
        QString second_line;
    };

    static bool transferring(const QModelIndex& index) {
        const auto progress = index.data(ProgressRole);
        return progress.isValid() && progress.toInt() != -1;
    }

    int collapsedHeight(const QFontMetrics& title, const QFontMetrics& notes) const {
        if (latest_list) return std::max(72, 2 * notes.height() + title.height() + 20);
        return std::max(84, 2 * card_inset + notes.height() + title.height() + 7 + 2 * notes.lineSpacing());
    }

    CardGeometry latestGeometry(const QStyleOptionViewItem& option, const QModelIndex& index) const {
        CardGeometry geometry;
        const QFontMetrics small(detailFont(option.font));
        const QFontMetrics title(option.font);
        const int center = option.rect.top() + collapsedHeight(title, small) / 2;
        const auto area = option.rect.adjusted(6, 0, -6, 0);
        geometry.icon = QRect(area.left(), center - 27, 54, 54);
        const int left = geometry.icon.right() + 10;

        const int duration_width = std::max(small.horizontalAdvance(QStringLiteral("1 Std. 00 Min.")),
                                            small.horizontalAdvance(index.data(DurationTextRole).toString()));
        geometry.duration = QRect(area.right() - duration_width + 1, center - small.height() / 2,
                                  duration_width, small.height());
        int right = geometry.duration.left() - 10;
        if (quick_actions) {
            geometry.menu = QRect(area.right() - 27, center - 14, 28, 28);
            const QRect cloud(right - 28, center - 14, 28, 28);
            if (transferring(index) || index.data(DownloadableRole).toBool()) geometry.play = cloud;
            else if (index.data(PlayableRole).toBool()) geometry.play = geometry.icon;
            right = cloud.left() - 6;
        }
        const int width = std::max(0, right - left);
        const auto notes = index.data(DescriptionRole).toString();
        const int block = small.height() + 2 + title.height() + (notes.isEmpty() ? 0 : 4 + small.height());
        geometry.meta = QRect(left, center - block / 2, width, small.height());
        geometry.title = QRect(left, geometry.meta.bottom() + 3, width, title.height());
        geometry.notes = QRect(left, geometry.title.bottom() + 5, width, small.height());
        if (notes.isEmpty() || width <= 0) return geometry;

        const bool expanded = index.data(ExpandedRole).toBool();
        const auto preview = notes.left(preview_limit);
        if (!expanded && notes.size() <= preview_limit && small.horizontalAdvance(preview) <= width) {
            geometry.first_line = preview;
            return geometry;
        }
        const int link_width = std::min(width, small.horizontalAdvance(more_label(expanded)) + 2);
        if (expanded)
            geometry.notes.setHeight(notesHeight(small, index, notes, width));
        else
            geometry.first_line = small.elidedText(preview, Qt::ElideRight, std::max(0, width - link_width - 8));
        geometry.more = QRect(right - link_width, expanded ? geometry.notes.bottom() + 5 : geometry.notes.top(),
                              link_width, small.height());
        return geometry;
    }

    CardGeometry cardGeometry(const QStyleOptionViewItem& option, const QModelIndex& index) const {
        if (latest_list) return latestGeometry(option, index);
        CardGeometry geometry;
        const auto small = detailFont(option.font);
        const QFontMetrics metrics(small);
        const QFontMetrics title_metrics(option.font);
        const auto notes = index.data(DescriptionRole).toString();
        const bool expanded = index.data(ExpandedRole).toBool();
        const int height = collapsedHeight(title_metrics, metrics);
        const auto area = option.rect.adjusted(10, card_inset, -10, -card_inset);
        const int side = height - 2 * card_inset;
        geometry.icon = QRect(area.topLeft(), QSize(side, side));
        const int left = geometry.icon.right() + 1 + style::design::CONTENT_GAP;
        const int center = option.rect.top() + height / 2;
        int right = area.right() + 1;
        constexpr int action_size = style::design::CONTROL_HEIGHT_SM;
        if (quick_actions) {
            const QRect action(right - action_size, center - action_size / 2, action_size, action_size);
            if (transferring(index) || index.data(DownloadableRole).toBool() || index.data(PlayableRole).toBool())
                geometry.play = action;
            right = action.left() - style::design::CONTROL_GAP;
        }
        const auto duration = index.data(DurationTextRole).toString();
        if (!duration.isEmpty()) {
            const int width = metrics.horizontalAdvance(duration);
            geometry.duration = QRect(right - width, center - metrics.height() / 2,
                                      width, metrics.height());
            right = geometry.duration.left() - style::design::CONTENT_GAP;
        }
        const int width = std::max(0, right - left);
        geometry.meta = QRect(left, area.top() + 1, width, metrics.height());
        geometry.title = QRect(left, geometry.meta.bottom() + 3, width, title_metrics.height());
        const int notes_top = geometry.title.bottom() + 5;
        geometry.notes = QRect(left, notes_top, width, 2 * metrics.lineSpacing());
        if (width <= 0) return geometry;
        if (notes.isEmpty()) {
            const int shift = center - (geometry.meta.top() + geometry.title.bottom()) / 2;
            geometry.meta.translate(0, shift);
            geometry.title.translate(0, shift);
            return geometry;
        }

        const int link_width = metrics.horizontalAdvance(more_label(expanded));
        if (expanded) {
            geometry.notes.setHeight(notesHeight(metrics, index, notes, width));
            geometry.more = QRect(left, geometry.notes.bottom() + 5, link_width, metrics.lineSpacing());
            return geometry;
        }

        const auto preview = notes.left(preview_limit);
        QTextLayout layout(preview, small);
        QTextOption wrapping;
        wrapping.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(wrapping);
        layout.beginLayout();
        auto first = layout.createLine();
        if (first.isValid()) {
            first.setLineWidth(width);
            geometry.first_line = preview.left(first.textLength()).trimmed();
            auto second = layout.createLine();
            if (second.isValid()) {
                second.setLineWidth(width);
                const auto remainder = preview.mid(second.textStart()).trimmed();
                const bool clipped = second.textStart() + second.textLength() < preview.size()
                                     || notes.size() > preview_limit;
                geometry.second_line = clipped
                    ? metrics.elidedText(remainder, Qt::ElideRight, std::max(0, width - link_width - 8))
                    : remainder;
                if (clipped && width >= link_width) {
                    const int offset = geometry.second_line.isEmpty() ? 0
                        : metrics.horizontalAdvance(geometry.second_line) + 8;
                    geometry.more = QRect(left + offset, notes_top + metrics.lineSpacing(),
                                          link_width, metrics.lineSpacing());
                }
            }
        }
        layout.endLayout();
        if (geometry.second_line.isEmpty() && !geometry.more.isValid()) {
            const int shift = center - (geometry.meta.top() + notes_top + metrics.height() - 1) / 2;
            geometry.meta.translate(0, shift);
            geometry.title.translate(0, shift);
            geometry.notes.translate(0, shift);
        }
        return geometry;
    }

    int cardHeight(const QStyleOptionViewItem& option, const QModelIndex& index) const {
        const int collapsed = collapsedHeight(QFontMetrics(option.font),
                                               QFontMetrics(detailFont(option.font)));
        if (!index.data(ExpandedRole).toBool()) return collapsed;
        auto measured = option;
        if (measured.rect.width() <= 0) {
            const auto* tree = qobject_cast<const QTreeView*>(option.widget);
            measured.rect = QRect(0, 0, tree ? tree->columnWidth(index.column()) : 640, collapsed);
        }
        const auto geometry = cardGeometry(measured, index);
        return std::max(collapsed, geometry.more.bottom() - measured.rect.top() + 1 + card_inset);
    }

    // Card of the flat "Ungespielt"/"Geladene"/"Neueste" list: artwork on the left,
    // the show's name above the episode title, then date and a two-line preview,
    // with the length and the play glyph right-aligned - the layout the
    // reference's unplayed list shows. Only the explicit notes link expands the
    // preview to the full notes.
    void paintCard(QPainter* painter, const QStyleOptionViewItem& option,
                   const QModelIndex& index) const {
        QStyleOptionViewItem background(option);
        initStyleOption(&background, index);
        // Same as the row above: the card paints the cover itself, so the style must not
        // paint it as well (podcastShowDelegate.py:34-38, item_delegate.hpp).
        auto icon = take_item_decoration(background);
        if (icon.isNull()) icon = fallbackArtwork();
        paint_item_background(painter, option, index);

        const auto geometry = cardGeometry(option, index);
        const QColor primary(style::text_primary());
        const QColor muted(style::text_secondary());
        const bool expanded = index.data(ExpandedRole).toBool();
        const auto small = detailFont(option.font);
        const QFontMetrics metrics(small);

        painter->save();
        painter->setClipRect(option.rect, Qt::IntersectClip);
        painter->setRenderHint(QPainter::Antialiasing, true);
        icon.paint(painter, geometry.icon, Qt::AlignCenter);

        const auto date = index.data(DateTextRole).toString();
        const auto show = index.data(ShowTitleRole).toString();
        auto meta = geometry.meta;
        auto title_font = option.font;
        auto title = geometry.title;
        if (latest_list) {
            auto show_font = small;
            show_font.setWeight(QFont::Bold);
            painter->setPen(primary);
            painter->setFont(show_font);
            painter->drawText(meta, Qt::AlignLeft | Qt::AlignVCenter,
                              QFontMetrics(show_font).elidedText(show, Qt::ElideRight, meta.width()));
            if (!date.isEmpty()) {
                const int date_width = metrics.horizontalAdvance(date);
                const int available = std::max(0, title.width() - date_width - 9);
                const QFontMetrics title_metrics(title_font);
                const auto label = title_metrics.elidedText(index.data().toString(), Qt::ElideRight, available);
                title.setWidth(std::min(available, title_metrics.horizontalAdvance(label) + 1));
                const auto date_area = geometry.title.adjusted(title.width() + 8, 0, 0, 0);
                painter->setPen(muted);
                painter->setFont(small);
                painter->drawText(date_area, Qt::AlignLeft | Qt::AlignVCenter, date);
            }
        } else {
            const auto suffix = date.isEmpty() ? QString{} : QStringLiteral("  ·  ") + date;
            const int available = std::max(0, meta.width() - metrics.horizontalAdvance(suffix));
            const auto label = metrics.elidedText(show, Qt::ElideRight, available);
            painter->setFont(small);
            painter->setPen(muted);
            painter->drawText(meta, Qt::AlignLeft | Qt::AlignVCenter,
                              label.isEmpty() ? metrics.elidedText(date, Qt::ElideRight, meta.width()) : label + suffix);
            title_font.setWeight(QFont::DemiBold);
        }
        painter->setFont(title_font);
        painter->setPen(primary);
        painter->drawText(title,
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(title_font).elidedText(
                              index.data(Qt::DisplayRole).toString(), Qt::ElideRight,
                              title.width()));

        painter->setFont(small);
        painter->setPen(muted);
        if (expanded) {
            painter->drawText(geometry.notes, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                              index.data(DescriptionRole).toString());
        } else {
            const QPoint baseline(geometry.notes.left(), geometry.notes.top() + metrics.ascent());
            painter->drawText(baseline, geometry.first_line);
            painter->drawText(baseline + QPoint(0, metrics.lineSpacing()), geometry.second_line);
        }

        if (geometry.more.isValid()) {
            painter->setPen(QColor(style::accent()));
            painter->drawText(QPoint(geometry.more.left(), geometry.more.top() + metrics.ascent()),
                              more_label(expanded));
        }
        const bool hovered = option.state.testFlag(QStyle::State_MouseOver);
        if (geometry.menu.isValid() && hovered) {
            painter->setBrush(QColor(style::accent()));
            painter->setPen(Qt::NoPen);
            for (const int offset : {-6, 0, 6})
                painter->drawEllipse(QPointF(geometry.menu.center() + QPoint(offset, 0)), 1.5, 1.5);
        } else if (geometry.duration.isValid()) {
            painter->setPen(muted);
            painter->drawText(geometry.duration, Qt::AlignRight | Qt::AlignVCenter,
                              index.data(DurationTextRole).toString());
        }

        // The play/download glyph: a downloaded episode plays, a missing one starts the
        // download. The window decides what the click does. "Schnell-Buttons in Zeilen"
        // off hides it, like the reference's compact row (podcastBrowser.py:676-678).
        if (geometry.play.isValid()) {
            if (transferring(index)) {
                // While the episode downloads, the glyph's place shows how far it got.
                paintTransferRing(painter, option, geometry.play, index.data(ProgressRole).toInt());
            } else if (latest_list && geometry.play == geometry.icon) {
                if (hovered) {
                    const auto disc = geometry.icon.adjusted(11, 11, -11, -11);
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(255, 255, 255, 235));
                    painter->drawEllipse(disc);
                    const auto center = QPointF(disc.center());
                    painter->setBrush(QColor(36, 44, 58));
                    painter->drawPolygon(QPolygonF{center + QPointF(-4, -7), center + QPointF(7, 0),
                                                   center + QPointF(-4, 7)});
                }
            } else {
                const auto symbol = latest_list ? style::Symbol::cloud_download : index.data(PlayableRole).toBool()
                                        ? style::Symbol::play : style::Symbol::download;
                style::symbol_icon(symbol).paint(painter, geometry.play.adjusted(6, 6, -6, -6),
                                                Qt::AlignCenter, QIcon::Selected);
            }
        }
        painter->setPen(QColor(style::border_subtle()));
        const int bottom = option.rect.bottom();
        painter->drawLine(geometry.icon.left(), bottom, option.rect.right() - 10, bottom);
        painter->restore();
    }

    // The filling ring of a running download: a pale track with the progress as an arc,
    // drawn where the play glyph sits (or at the right edge of a plain row). -2 means the
    // server did not announce a size; the ring then shows a busy arc instead of a share.
    static void paintTransferRing(QPainter* painter, const QStyleOptionViewItem& option,
                                  const QRect& circle, int per_mille) {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        (void)option;
        const QColor accent(style::accent());
        auto track = accent;
        track.setAlphaF(0.22f);
        // Same footprint as the play glyph (no 1px growth on download start):
        // pale disc, thin track, progress arc from 12 o'clock.
        const auto ring = circle.adjusted(3, 3, -3, -3);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(track, 2.0));
        painter->drawEllipse(ring);
        if (per_mille == -3) {
            painter->setPen(QPen(accent, 1.4, Qt::SolidLine, Qt::RoundCap));
            const auto center = ring.center();
            painter->drawLine(center, center + QPoint(0, -4));
            painter->drawLine(center, center + QPoint(3, 2));
            painter->restore();
            return;
        }
        const int span = per_mille < 0 ? 270 * 16 : std::clamp(per_mille, 0, 1000) * 360 * 16 / 1000;
        painter->setPen(QPen(accent, 2.0, Qt::SolidLine, Qt::RoundCap));
        painter->drawArc(ring, 90 * 16, -span); // clockwise from 12 o'clock
        painter->restore();
    }

    // The notes as one line: the row shows a preview, the row below the episode the
    // whole text (podcastTree.py:159-166).
    static QString plain(const QModelIndex& index) {
        // PodcastTreeModel already strips tags and collapses whitespace.
        return index.data(DescriptionRole).toString();
    }
};

} // namespace deintunes::desktop::qt
