// SPDX-License-Identifier: MIT
#include "album_header.hpp"
#include "design.hpp"
#include "library_groups.hpp"
#include "page_title_label.hpp"
#include "podcast_model.hpp"
#include <QHBoxLayout>
#include <QPushButton>
#include <QResizeEvent>
#include <QVBoxLayout>

namespace deintunes::desktop::qt {
AlbumHeader::AlbumHeader(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("albumHeader"));
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(10, 20, 10, 24);
    layout->setSpacing(22);
    artwork_ = new QWidget(this);
    artwork_->setObjectName(QStringLiteral("albumArtwork"));
    artwork_->setFixedSize(152, 152);
    layout->addWidget(artwork_, 0, Qt::AlignVCenter);

    auto* text = new QVBoxLayout;
    text->setSpacing(3);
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
    text->addSpacing(5);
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
    update();
}

void AlbumHeader::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int edge = event->size().width() < 520 ? 96 : 152;
    artwork_->setFixedSize(edge, edge);
}

void AlbumHeader::paintEvent(QPaintEvent*) {
    if (artwork_->isHidden()) return;
    QPainter painter(this);
    const auto tile = artwork_->geometry();
    if (!cover_.isNull()) {
        cover_.paint(&painter, tile);
    } else {
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(style::surface()));
        painter.drawRoundedRect(tile.adjusted(0, 0, -1, -1), 8, 8);
        const int inset = tile.width() / 3;
        style::symbol_icon(style::Symbol::music).paint(&painter, tile.adjusted(inset, inset, -inset, -inset));
    }
}
}
