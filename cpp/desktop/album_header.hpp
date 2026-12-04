// SPDX-License-Identifier: MIT
#pragma once
#include <QColor>
#include <QIcon>
#include <QWidget>

class QLabel;
class QModelIndex;
class QPushButton;

namespace deintunes::desktop::qt {
class AlbumHeader final : public QWidget {
public:
    explicit AlbumHeader(QWidget* parent = nullptr);
    void setAlbum(const QModelIndex& album, bool english);
    void setArtwork(const QIcon& cover);
    QPushButton* playButton() const { return play_; }
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
private:
    QWidget* artwork_;
    QLabel *title_, *artist_, *details_;
    QPushButton* play_;
    QIcon cover_;
    QColor cover_color_;
};
}
