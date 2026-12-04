// SPDX-License-Identifier: MIT
#pragma once
#include "design.hpp"
#include <QPainter>
#include <QPushButton>
#include <QStyleOptionButton>

namespace deintunes::desktop::qt {
class SidebarButton final : public QPushButton {
public:
    using QPushButton::QPushButton;
protected:
    void paintEvent(QPaintEvent* event) override {
        QPushButton::paintEvent(event);
        if (!isChecked()) return;

        constexpr int diameter = 6;
        const QRect dot(5, (height() - diameter) / 2, diameter, diameter);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(style::accent()));
        painter.drawEllipse(QRectF(QStyle::visualRect(layoutDirection(), rect(), dot)));
    }

    void initStyleOption(QStyleOptionButton* option) const override {
        QPushButton::initStyleOption(option);
        // The checked state marks the current page. Only keyboard navigation
        // needs a separate outline for the row that will receive the next key.
        if (!(option->state & QStyle::State_KeyboardFocusChange))
            option->state &= ~QStyle::State_HasFocus;
    }
};
}
