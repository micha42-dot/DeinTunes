// SPDX-License-Identifier: MIT
// Two-line episode row of the podcast tree.
//
// Reference: gui/widgets/podcastShowDelegate.py:52-59 paints the title on the first line
// and a muted, elided description on the second; podcastTree.py:179 gives the row 60 px
// when the show notes exist and 40 px without them. Qt's default delegate draws one
// line, which is why the port had put the description into a row of its own below the
// episode - and that row repeated the episode name whenever a feed repeats its title in
// the notes (287 of the user's 23259 episodes do).
#pragma once
#include <QApplication>
#include <QFont>
#include <QFontMetrics>
#include <QIcon>
#include <QModelIndex>
#include <QPainter>
#include <QPalette>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QString>
#include <algorithm>

namespace deintunes::desktop::qt {

class PodcastRowDelegate final : public QStyledItemDelegate {
public:
    // The reference's DESCRIPTION_ROLE (podcastShowDelegate.py:12).
    static constexpr int DescriptionRole = Qt::UserRole + 32;
    // Card data of the flat "Ungespielt"/"Neueste Podcasts" rows: the show's own
    // name, its publication date and its length (PodcastTreeModel roles).
    static constexpr int ShowTitleRole = Qt::UserRole + 33;
    static constexpr int DateTextRole = Qt::UserRole + 34;
    static constexpr int DurationTextRole = Qt::UserRole + 35;

    explicit PodcastRowDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        // A flat row carries the show's name; it gets the card layout below.
        if (!index.data(ShowTitleRole).toString().isEmpty())
            return QSize(QStyledItemDelegate::sizeHint(option, index).width(), 100);
        auto size = QStyledItemDelegate::sizeHint(option, index);
        // podcastTree.py:179: 60 px with notes, 40 px without.
        size.setHeight(plain(index).isEmpty() ? 40 : 60);
        return size;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        if (index.column() != 0) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        // "Ungespielt"/"Neueste Podcasts": a card with the show above the episode.
        if (!index.data(ShowTitleRole).toString().isEmpty()) {
            paintCard(painter, option, index);
            return;
        }
        const auto description = plain(index);
        if (description.isEmpty()) {
            QStyledItemDelegate::paint(painter, option, index);
            return;
        }
        // Background and selection stay the item view's own work; only the two text
        // lines are ours.
        QStyleOptionViewItem background(option);
        initStyleOption(&background, index);
        background.text.clear();
        auto* style = background.widget ? background.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &background, painter, background.widget);

        const auto area = option.rect.adjusted(6, 0, -6, 0);
        const bool selected = (option.state & QStyle::State_Selected) != 0;
        const auto primary =
            option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
        auto muted = primary;
        muted.setAlphaF(0.68f);

        // podcastShowDelegate.py:49: the show's artwork sits left of the two lines, so
        // the text starts behind it.
        int left = area.left();
        const auto icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        if (!icon.isNull()) {
            constexpr int kIconSize = 32;
            const auto icon_rect = QRect(left, area.center().y() - kIconSize / 2, kIconSize, kIconSize);
            icon.paint(painter, icon_rect, Qt::AlignCenter);
            left = icon_rect.right() + 8;
        }
        const auto text_width = std::max(0, area.right() - left + 1);

        painter->save();
        painter->setFont(option.font);
        painter->setPen(primary);
        painter->drawText(QRect(left, area.top() + 4, text_width, 22),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          option.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString(),
                                                        Qt::ElideRight, text_width));
        auto small = option.font;
        small.setPointSizeF(std::max(7.0, option.font.pointSizeF() - 1.0));
        painter->setFont(small);
        painter->setPen(muted);
        painter->drawText(QRect(left, area.top() + 26, text_width, 20),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(small).elidedText(description, Qt::ElideRight, text_width));
        painter->restore();
    }

private:
    // Card of the flat "Ungespielt"/"Neueste Podcasts" list: artwork on the left, the
    // show's name above the episode title, then date and a two-line preview, with the
    // length right-aligned - the layout the reference's unplayed list shows.
    void paintCard(QPainter* painter, const QStyleOptionViewItem& option,
                   const QModelIndex& index) const {
        QStyleOptionViewItem background(option);
        initStyleOption(&background, index);
        background.text.clear();
        auto* style = background.widget ? background.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &background, painter, background.widget);

        const bool selected = (option.state & QStyle::State_Selected) != 0;
        const auto primary =
            option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
        auto muted = primary;
        muted.setAlphaF(0.62f);
        // The show's name is the accent line of the card; "Link" is the palette's blue.
        const auto show_color = selected ? primary : option.palette.color(QPalette::Link);

        auto small = option.font;
        small.setPointSizeF(std::max(7.0, option.font.pointSizeF() - 1.0));
        const QFontMetrics small_metrics(small);

        const auto area = option.rect.adjusted(6, 4, -8, -4);
        int left = area.left();
        const auto icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        if (!icon.isNull()) {
            constexpr int kIconSize = 44;
            const auto icon_rect = QRect(left, area.top(), kIconSize, kIconSize);
            icon.paint(painter, icon_rect, Qt::AlignCenter);
            left = icon_rect.right() + 10;
        }

        const auto duration = index.data(DurationTextRole).toString();
        const int duration_width =
            duration.isEmpty() ? 0 : small_metrics.horizontalAdvance(duration) + 12;
        const int text_width = std::max(0, area.right() - left - duration_width);
        if (text_width <= 0) return;

        painter->save();
        auto show_font = small;
        show_font.setWeight(QFont::DemiBold);
        painter->setFont(show_font);
        painter->setPen(show_color);
        painter->drawText(QRect(left, area.top(), text_width, 16),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(show_font).elidedText(
                              index.data(ShowTitleRole).toString(), Qt::ElideRight, text_width));

        auto title_font = option.font;
        title_font.setWeight(QFont::Bold);
        painter->setFont(title_font);
        painter->setPen(primary);
        painter->drawText(QRect(left, area.top() + 17, text_width, 22),
                          Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(title_font).elidedText(
                              index.data(Qt::DisplayRole).toString(), Qt::ElideRight, text_width));

        painter->setFont(small);
        painter->setPen(muted);
        painter->drawText(QRect(left, area.top() + 40, text_width, 16),
                          Qt::AlignLeft | Qt::AlignVCenter, index.data(DateTextRole).toString());

        const auto notes = index.data(DescriptionRole).toString();
        if (!notes.isEmpty()) {
            const auto notes_rect = QRect(left, area.top() + 57, text_width,
                                          std::max(0, area.bottom() - (area.top() + 57) + 1));
            painter->setClipRect(notes_rect);
            painter->drawText(notes_rect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, notes);
        }

        if (!duration.isEmpty()) {
            painter->setPen(muted);
            painter->drawText(QRect(area.right() - duration_width + 12, area.top(),
                                    duration_width - 12, 16),
                              Qt::AlignRight | Qt::AlignVCenter, duration);
        }
        painter->restore();
    }

    // The notes as one line: the row shows a preview, the row below the episode the
    // whole text (podcastTree.py:159-166).
    static QString plain(const QModelIndex& index) {
        return index.data(DescriptionRole).toString().simplified();
    }
};

} // namespace deintunes::desktop::qt
