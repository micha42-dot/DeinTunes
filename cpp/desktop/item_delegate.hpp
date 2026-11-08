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

namespace deintunes::desktop::qt {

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
