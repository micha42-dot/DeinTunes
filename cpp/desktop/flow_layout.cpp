// SPDX-License-Identifier: MIT
#include "flow_layout.hpp"

#include <QWidget>
#include <algorithm>

namespace deintunes::desktop::qt {

FlowLayout::FlowLayout(QWidget* parent, int spacing) : QLayout(parent), spacing_(spacing) {
    setContentsMargins(0, 0, 0, 0);
    setSpacing(spacing);
}

FlowLayout::~FlowLayout() {
    while (QLayoutItem* item = takeAt(0)) delete item;
}

void FlowLayout::addItem(QLayoutItem* item) { items_.append(item); }

QLayoutItem* FlowLayout::itemAt(int index) const {
    return index >= 0 && index < items_.size() ? items_.at(index) : nullptr;
}

QLayoutItem* FlowLayout::takeAt(int index) {
    if (index < 0 || index >= items_.size()) return nullptr;
    return items_.takeAt(index);
}

QSize FlowLayout::minimumSize() const {
    QSize size;
    for (const auto* item : items_) size = size.expandedTo(item->minimumSize());
    const auto margins = contentsMargins();
    return size + QSize(margins.left() + margins.right(), margins.top() + margins.bottom());
}

int FlowLayout::layout_items(const QRect& rect, bool test_only) const {
    const auto margins = contentsMargins();
    const auto area = rect.adjusted(margins.left(), margins.top(), -margins.right(), -margins.bottom());
    int x = area.x();
    int y = area.y();
    int line_height = 0;
    for (auto* item : items_) {
        const auto hint = item->sizeHint();
        if (x + hint.width() > area.right() + 1 && line_height > 0) {
            x = area.x();
            y += line_height + spacing_;
            line_height = 0;
        }
        if (!test_only) item->setGeometry(QRect(QPoint(x, y), hint));
        x += hint.width() + spacing_;
        line_height = std::max(line_height, hint.height());
    }
    return y + line_height - rect.y() + margins.bottom();
}

void FlowLayout::setGeometry(const QRect& rect) {
    QLayout::setGeometry(rect);
    layout_items(rect, false);
}

} // namespace deintunes::desktop::qt
