// SPDX-License-Identifier: MIT
// Helpers shared by the list painters.
//
// A delegate that draws a row's text and artwork itself has to take both out of the
// style option first: drawControl(CE_ItemViewItem) paints whatever the option carries, so
// the cover would appear a second time, at the style's size and offset. The reference
// does exactly this (podcastShowDelegate.py:34-38, MBListView.py:736-737); §99 fixed the
// missing step in the three podcast painters, and this keeps them equal.
#pragma once
#include <QIcon>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QPainter>
#include "design.hpp"

namespace deintunes::desktop::qt {

// Share the stylesheet's opaque selection wash. Translucent overlays on native
// selection depend on Windows' focus palette and can obscure custom row text.
inline void paint_item_background(QPainter* painter, const QStyleOptionViewItem& option,
                                  const QModelIndex& index) {
    const bool selected = option.state & QStyle::State_Selected;
    const bool hovered = option.state & QStyle::State_MouseOver;
    painter->fillRect(option.rect, QColor(selected ? style::selection() :
                                         hovered ? style::surface_hover() : style::canvas()));
    if (selected && index.column() == 0)
        painter->fillRect(QRect(option.rect.left(), option.rect.top(), 2, option.rect.height()),
                          QColor(style::accent()));
}

class TrackRowDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        auto clean = option;
        clean.state.setFlag(QStyle::State_HasFocus, false);
        clean.state.setFlag(QStyle::State_KeyboardFocusChange, false);
        QStyledItemDelegate::paint(painter, clean, index);
        if (index.column() == 0 && (option.state & QStyle::State_Selected))
            painter->fillRect(QRect(option.rect.left(), option.rect.top(), 2, option.rect.height()), QColor(style::accent()));
    }
};

// Clears text and decoration from the option and returns the artwork for the caller to
// paint. The selection, hover and background stay with the style. The focus bit
// goes too: the port never paints a dotted focus frame on a clicked row —
// selection is the state, not a rectangle.
inline QIcon take_item_decoration(QStyleOptionViewItem& option) {
    const QIcon icon = option.icon;
    option.text.clear();
    option.icon = QIcon();
    option.features.setFlag(QStyleOptionViewItem::HasDecoration, false);
    option.state.setFlag(QStyle::State_HasFocus, false);
    option.state.setFlag(QStyle::State_KeyboardFocusChange, false);
    return icon;
}

} // namespace deintunes::desktop::qt
