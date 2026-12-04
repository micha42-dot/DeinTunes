// SPDX-License-Identifier: MIT
#pragma once
#include "design.hpp"
#include <QEvent>
#include <QLineEdit>

namespace deintunes::desktop::qt {

class SearchField final : public QLineEdit {
public:
    explicit SearchField(QWidget* parent = nullptr) : QLineEdit(parent) {
        setProperty("searchField", true);
        setClearButtonEnabled(true);
        reserveIconSpace();
    }

protected:
    void changeEvent(QEvent* event) override {
        QLineEdit::changeEvent(event);
        if (event->type() == QEvent::LayoutDirectionChange) reserveIconSpace();
    }

    void paintEvent(QPaintEvent* event) override {
        QLineEdit::paintEvent(event);
        const QRect leading(9, (height() - 14) / 2, 14, 14);
        QPainter painter(this);
        painter.translate(QStyle::visualRect(layoutDirection(), rect(), leading).topLeft());
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(QColor(isEnabled() ? style::text_secondary() : style::text_disabled()),
                            1.4, Qt::SolidLine, Qt::RoundCap));
        painter.drawEllipse(QRectF(1.5, 1.5, 7.5, 7.5));
        painter.drawLine(QPointF(8, 8), QPointF(12, 12));
    }

private:
    void reserveIconSpace() {
        setTextMargins(isRightToLeft() ? 0 : 18, 0, isRightToLeft() ? 18 : 0, 0);
    }
};

} // namespace deintunes::desktop::qt
