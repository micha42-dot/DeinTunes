// SPDX-License-Identifier: MIT
#include "album_header.hpp"
#include "design.hpp"
#include "library_groups.hpp"
#include "page_title_label.hpp"
#include "podcast_model.hpp"
#include <QHBoxLayout>
#include <QImage>
#include <QPushButton>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QVBoxLayout>

namespace deintunes::desktop::qt {
AlbumHeader::AlbumHeader(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("albumHeader"));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 20, 10, 24);
    layout->setSpacing(style::design::PAGE_MARGIN);
    artwork_ = new QWidget(this);
    artwork_->setObjectName(QStringLiteral("albumArtwork"));
    artwork_->setFixedSize(152, 152);
    layout->addWidget(artwork_, 0, Qt::AlignVCenter);

    auto* text = new QVBoxLayout;
    text->setSpacing(4);
    text->addStretch();
    const auto add_label = [&](const char* name) {
        auto* label = new PageTitleLabel(this);
        label->setObjectName(QString::fromLatin1(name));
        label->setTextFormat(Qt::PlainText);
        text->addWidget(label);
        return label;
    };
    title_ = add_label("albumHeading");
    artist_ = add_label("albumArtist");
    details_ = add_label("albumDetails");
    text->addSpacing(8);
    play_ = new QPushButton(this);
    play_->setObjectName(QStringLiteral("albumPlay"));
    play_->setProperty("primary", true);
    text->addWidget(play_, 0, Qt::AlignLeft);
    text->addStretch();
    layout->addLayout(text, 1);
}

void AlbumHeader::setAlbum(const QModelIndex& album, bool english) {
    setVisible(album.isValid());
    if (!album.isValid()) {
        setArtwork({});
        return;
    }
    const auto title = album.data().toString();
    title_->setText(title);
    title_->setToolTip(title);
    const auto artist = album.data(LibraryGroupModel::AlbumArtistRole).toString();
    artist_->setText(artist);
    artist_->setToolTip(artist);
    artist_->setVisible(!artist.isEmpty());
    QStringList facts;
    const auto year = album.data(LibraryGroupModel::AlbumYearRole);
    if (year.isValid()) facts << year.toString();
    const auto genre = album.data(LibraryGroupModel::AlbumGenreRole).toString();
    if (!genre.isEmpty()) facts << genre;
    facts << album.data(LibraryGroupModel::CountTextRole).toString();
    const auto duration = album.data(LibraryGroupModel::AlbumDurationRole);
    if (duration.isValid()) {
        const auto seconds = duration.toULongLong() / 1000;
        if (seconds < 60) facts << (english ? QStringLiteral("%1 sec") : QStringLiteral("%1 Sek.")).arg(seconds);
        else facts << duration_minutes_label(seconds, english);
    }
    const auto details = facts.join(QStringLiteral(" · "));
    details_->setText(details);
    details_->setToolTip(details);
    play_->setText(english ? QStringLiteral("Play album") : QStringLiteral("Album abspielen"));
    artwork_->setVisible(album.data(LibraryGroupModel::ShowCoverRole).toBool());
    setArtwork(album.data(Qt::DecorationRole).value<QIcon>());
}

void AlbumHeader::setArtwork(const QIcon& cover) {
    if (cover.cacheKey() == cover_.cacheKey()) return;
    cover_ = cover;
    cover_color_ = {};
    if (!cover.isNull()) {
        const auto sample = cover.pixmap(QSize(32, 32), 1.0).toImage();
        if (!sample.isNull())
            cover_color_ = sample.scaled(1, 1, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).pixelColor(0, 0);
    }
    update();
}

void AlbumHeader::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int edge = std::clamp(event->size().width() / 32 * 8, 88, 192);
    artwork_->setFixedSize(edge, edge);
}

void AlbumHeader::paintEvent(QPaintEvent*) {
    if (artwork_->isHidden()) return;
    QPainter painter(this);
    const auto tile = artwork_->geometry();
    if (cover_color_.isValid() && cover_color_.alpha() > 0) {
        const QRectF wash(0, 0, std::min(width(), tile.width() * 3 + 40), height());
        painter.save();
        painter.translate(wash.center());
        painter.scale(wash.width() / 2, wash.height() / 2);
        QRadialGradient tint(0, 0, 1);
        auto color = cover_color_;
        color.setAlpha(style::active_theme == style::Theme::dark ? 76 : 45);
        tint.setColorAt(0, color);
        color.setAlpha(0);
        tint.setColorAt(1, color);
        painter.fillRect(QRectF(-1, -1, 2, 2), tint);
        painter.restore();
    }
    paint_album_cover(painter, tile, cover_);
}
}
