// SPDX-License-Identifier: MIT
// Flow layout: items left to right, wrapping to the next line when the width runs out.
//
// Reference: gui/widgets/flowLayout.py, which the reference uses for the feed settings
// strip (podcastBrowser.py:1984-1988) and for the album cards. A plain row layout would
// squeeze the labels below their hint instead of wrapping.
#pragma once
#include <QLayout>
#include <QList>
#include <QRect>
#include <QSize>

namespace deintunes::desktop::qt {

class FlowLayout final : public QLayout {
public:
    explicit FlowLayout(QWidget* parent, int spacing = 12);
    ~FlowLayout() override;

    void addItem(QLayoutItem* item) override;
    int count() const override { return static_cast<int>(items_.size()); }
    QLayoutItem* itemAt(int index) const override;
    QLayoutItem* takeAt(int index) override;

    Qt::Orientations expandingDirections() const override { return {}; }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override { return layout_items(QRect(0, 0, width, 0), true); }
    QSize sizeHint() const override { return minimumSize(); }
    QSize minimumSize() const override;
    void setGeometry(const QRect& rect) override;

private:
    // Places the items and returns the height they need. In test mode nothing moves.
    int layout_items(const QRect& rect, bool test_only) const;

    QList<QLayoutItem*> items_;
    int spacing_;
};

} // namespace deintunes::desktop::qt
