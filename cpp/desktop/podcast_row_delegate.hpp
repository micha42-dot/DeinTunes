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
#include <QFontMetrics>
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

    explicit PodcastRowDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        auto size = QStyledItemDelegate::sizeHint(option, index);
        // podcastTree.py:179: 60 px with notes, 40 px without.
        size.setHeight(plain(index).isEmpty() ? 40 : 60);
        return size;
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override {
        const auto description = plain(index);
        if (index.column() != 0 || description.isEmpty()) {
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
    // The notes as one line: the row shows a preview, the row below the episode the
    // whole text (podcastTree.py:159-166).
    static QString plain(const QModelIndex& index) {
        return index.data(DescriptionRole).toString().simplified();
    }
};

} // namespace deintunes::desktop::qt
