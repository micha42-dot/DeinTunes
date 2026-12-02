// SPDX-License-Identifier: MIT
#pragma once
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <algorithm>

namespace deintunes::desktop::qt {
class PageTitleLabel final : public QLabel {
public:
    using QLabel::QLabel;
    QSize sizeHint() const override {
        auto result = QLabel::sizeHint(); result.setWidth(std::min(240, result.width())); return result;
    }
    QSize minimumSizeHint() const override {
        auto result = QLabel::minimumSizeHint(); result.setWidth(40); return result;
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setFont(font());
        style()->drawItemText(&painter, contentsRect(), Qt::AlignLeft | Qt::AlignVCenter,
            palette(), isEnabled(), fontMetrics().elidedText(text(), Qt::ElideRight, contentsRect().width()),
            QPalette::WindowText);
    }
};
}
