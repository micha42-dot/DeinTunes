// SPDX-License-Identifier: MIT
#include "design.hpp"
#include "podcast_model.hpp"
#include "podcast_row_delegate.hpp"
#include "podcast_tree_model.hpp"
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QStandardItemModel>
#include <QTimeZone>
#include <QTreeView>
#include <iostream>
#include <stdexcept>

using namespace deintunes::desktop::qt;
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
qint64 stamp(int month, int day) {
    return QDateTime(QDate(2026, month, day), QTime(12, 0), QTimeZone::UTC).toSecsSinceEpoch();
}
void dates() {
    require(podcast_date_label(stamp(11, 9)) == "09.11.2026", "German publication date is not day.month.year");
    require(podcast_date_label(stamp(11, 9), true) == "9 Nov 2026", "English publication date is ambiguous");
    require(podcast_date_label(0).isEmpty(), "A missing publication date was invented");
    const auto now = QDateTime::currentDateTime();
    require(podcast_date_label(now.toSecsSinceEpoch(), false, true) == "Heute" &&
                podcast_date_label(now.addDays(-1).toSecsSinceEpoch(), true, true) == "Yesterday" &&
                podcast_date_label(0, false, true).isEmpty(), "Latest uses an incorrect relative date");
    PodcastEpisode january, february, december;
    january.title = "January"; january.pub_date = stamp(1, 31);
    february.title = "February"; february.pub_date = stamp(2, 2);
    december.title = "December"; december.pub_date = stamp(12, 1);
    PodcastEpisodeModel model; model.replace({january, december, february});
    PodcastEpisodeFilter filter; filter.setSourceModel(&model); filter.sort(1, Qt::DescendingOrder);
    require(filter.index(0, 0).data().toString() == "December" &&
                filter.index(1, 0).data().toString() == "February" &&
                filter.index(2, 0).data().toString() == "January",
            "Localized date strings changed chronological sorting");
}
int ink(const QImage& image, const QRect& rect, const QColor& color) {
    int count = 0;
    for (int y = rect.top(); y <= rect.bottom(); ++y)
        for (int x = rect.left(); x <= rect.right(); ++x) {
            // Thin antialiased glyphs may have no fully opaque pixels.
            const auto pixel = image.pixelColor(x, y);
            if (qAbs(pixel.red() - color.red()) <= 12 && qAbs(pixel.green() - color.green()) <= 12 &&
                qAbs(pixel.blue() - color.blue()) <= 12 && pixel.alpha() == color.alpha()) ++count;
        }
    return count;
}

void cover_icons() {
    const QColor color("#a53972");
    QPixmap source(32, 32); source.fill(color);
    const auto icon = style::cover_icon(source);
    for (const auto size : {32, 40, 72}) {
        for (const auto scale : {1.0, 1.5, 2.0}) {
            const auto normal = icon.pixmap(QSize(size, size), scale);
            const auto selected = icon.pixmap(QSize(size, size), scale, QIcon::Selected);
            const auto image = selected.toImage();
            require(image.size() == QSize(size, size) * scale && selected.devicePixelRatio() == scale,
                    "The cover is rendered at the wrong display size");
            require(normal.cacheKey() == selected.cacheKey(),
                    "Selecting an item rerenders or recolors its cover");
            require(image.pixelColor(0, 0).alpha() == 0 &&
                        image.pixelColor(image.width() - 1, image.height() - 1).alpha() == 0 &&
                        image.pixelColor(image.width() / 2, 0) == color,
                    "The cover lacks transparent rounded corners or loses artwork");
        }
    }
    QPixmap landscape(60, 30); landscape.fill(color);
    const auto thumbnail = style::cover_icon(landscape).pixmap(QSize(40, 40), 2.0);
    require(thumbnail.deviceIndependentSize() == QSizeF(40, 20), "Cover aspect ratio changed");
}

void latest_row_text(QStyleOptionViewItem option, bool captures) {
    // Match ui_shots.cpp. The offscreen default can pick Noto Emoji for dates and spaces.
    if (QApplication::platformName() == QStringLiteral("offscreen") &&
        QFontDatabase::hasFamily(QStringLiteral("Noto Sans")))
        option.font.setFamily(QStringLiteral("Noto Sans"));
    QStandardItemModel model(1, 1);
    const auto row = model.index(0, 0);
    model.setData(row, "Ein Blick hinter die Kulissen", PodcastRowDelegate::DescriptionRole);
    model.setData(row, "25 Min.", PodcastRowDelegate::DurationTextRole);
    model.setData(row, true, PodcastRowDelegate::DownloadableRole);
    PodcastRowDelegate delegate;
    delegate.latest_list = true;
    const auto height = delegate.sizeHint(option, row).height();
    const auto render = [&] {
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        delegate.paint(&painter, option, row);
        painter.end();
        return image;
    };
    for (const int width : {240, 430, 900}) {
        option.rect = QRect(0, 0, width, height);
        model.setData(row, QStringLiteral("Wie ein Orchester seine erste gemeinsame Tournee vorbereitet "
                                          "und warum die Kontrabässe einen eigenen Bus brauchen"));
        model.setData(row, QStringLiteral("Musik und Menschen aus aller Welt · Gespräche mit den Künstlerinnen "
                                          "und Künstlern des internationalen Sommerfestivals"),
                      PodcastRowDelegate::ShowTitleRole);
        model.setData(row, "09.11.2026", PodcastRowDelegate::DateTextRole);
        const auto original = render();
        if (captures)
            original.save(QStringLiteral("ui-shots/review/podcast-latest-%1-%2.png")
                              .arg(style::active_theme == style::Theme::light ? "light" : "dark").arg(width));
        model.setData(row, "24.12.2026", PodcastRowDelegate::DateTextRole);
        const auto new_date = render();
        model.setData(row, "Jazz", PodcastRowDelegate::ShowTitleRole);
        const auto short_show = render();
        model.setData(row, QVariant{}, PodcastRowDelegate::DateTextRole);
        const auto undated = render();
        model.setData(row, "Kurz");
        const auto short_episode = render();

        // Compare corresponding bands across repaints instead of relying on
        // exact glyph widths in the platform's font.
        const QRect heading(70, 0, width - 70, height / 3);
        const QRect metadata(70, height / 3, width - 70, height / 3);
        require(original.copy(heading) == undated.copy(heading) &&
                    original.copy(heading) != short_episode.copy(heading) &&
                    ink(original, heading, QColor(style::text_primary())) > 10,
                "The Latest episode title is not first or loses space to the show and date");
        require(new_date.copy(metadata) != short_show.copy(metadata) &&
                    ink(original, metadata, QColor(style::text_secondary())) > 5,
                "The Latest row lost the show name on its second line");
        if (width >= 430)
            require(original.copy(metadata) != new_date.copy(metadata),
                    "A long show name hides the publication date on the second line of Latest");
    }
}

void paint_and_interaction(bool captures) {
    for (const auto theme : {style::Theme::light, style::Theme::dark}) {
        QStandardItemModel model(1, 4);
        const auto index = model.index(0, 0);
        model.setData(index, "Die neue Podcast-Episode");
        model.setData(index, "Podcastreihe", PodcastRowDelegate::ShowTitleRole);
        model.setData(index, QString("Eine lange Inhaltsangabe zum Thema dieser Episode. ").repeated(100),
                      PodcastRowDelegate::DescriptionRole);
        model.setData(index, "09.11.2026", PodcastRowDelegate::DateTextRole);
        model.setData(index, "25 Min.", PodcastRowDelegate::DurationTextRole);
        model.setData(index, true, PodcastRowDelegate::DownloadableRole);
        const QColor artwork("#a53972");
        QPixmap source(32, 32); source.fill(artwork);
        model.setData(index, style::cover_icon(source), Qt::DecorationRole);
        QTreeView view; view.setModel(&model); style::apply_theme(&view, theme); view.ensurePolished();
        PodcastRowDelegate delegate;
        QStyleOptionViewItem option;
        option.widget = &view; option.font = view.font(); option.rect = QRect(0, 0, 700, 100);
        option.rect.setHeight(delegate.sizeHint(option, index).height());
        option.state = QStyle::State_Enabled | QStyle::State_Selected | QStyle::State_Active;
        option.palette = view.palette();
        // Custom text must stay readable even if Windows supplies an opposite
        // highlighted-text color while focus crosses between the two sidebars.
        option.palette.setColor(QPalette::HighlightedText, theme == style::Theme::light ? Qt::white : Qt::black);
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied); image.fill(Qt::transparent);
        { QPainter painter(&image); delegate.paint(&painter, option, index); }
        if (captures) {
            QDir().mkpath("ui-shots/review");
            image.save(theme == style::Theme::light ? "ui-shots/review/podcast-selected-light.png" :
                                                        "ui-shots/review/podcast-selected-dark.png");
        }
        require(image.pixelColor(8, image.height() - 5) == QColor(style::selection()), "Podcast selection paints stacked native highlights");
        require(image.pixelColor(30, 7) == artwork && image.pixelColor(30, image.height() - 8) == artwork,
                "Podcast cover does not span the usable row height");
        require(image.pixelColor(10, 6) == QColor(style::selection()),
                "Rounded podcast cover corner obscures the selection");
        require(ink(image, QRect(95, 19, 500, 24), QColor(style::text_primary())) > 10,
                "Selected podcast title does not use its contrast-safe foreground");
        require(ink(image, QRect(95, 7, 400, 15), QColor(style::text_secondary())) > 5,
                "Selected podcast date is not readable");
        latest_row_text(option, captures);
        int notes = 0, actions = 0;
        delegate.toggle_notes = [&](const QModelIndex&) { ++notes; };
        delegate.play_requested = [&](const QModelIndex&) { ++actions; };
        const auto release = [&](int x, int y, Qt::MouseButton button) {
            QMouseEvent event(QEvent::MouseButtonRelease, QPointF(x, y), QPointF(x, y),
                              button, Qt::NoButton, Qt::NoModifier);
            delegate.editorEvent(&event, &model, option, index);
        };
        release(100, 25, Qt::LeftButton);
        require(notes == 0 && actions == 0, "Selecting a podcast automatically expands its notes");
        const int action_y = image.height() / 2;
        release(680, action_y, Qt::RightButton);
        require(notes == 0 && actions == 0, "A right click triggers a podcast action");
        release(680, action_y, Qt::LeftButton);
        require(actions == 1 && notes == 0, "The download control overlaps the notes link");
        bool found_link = false;
        for (int y = action_y + 6; y < image.height() - 6 && !found_link; y += 3) {
            for (int x = 96; x < 650 && !found_link; x += 3) {
                release(x, y, Qt::LeftButton);
                found_link = notes == 1;
            }
        }
        require(found_link, "The inline notes link is unreachable");
        model.setData(index, true, PodcastRowDelegate::ExpandedRole);
        require(delegate.sizeHint(option, index).height() > image.height(),
                "Expanded podcast notes do not reserve their full height");
        model.setData(index, false, PodcastRowDelegate::ExpandedRole);
        model.setData(index, QVariant{}, PodcastRowDelegate::DescriptionRole);
        require(delegate.sizeHint(option, index).height() == image.height(),
                "Artwork and title alignment change on rows without notes");
        // The grouped device view has several selected columns. Only the first
        // column carries an accent; no separators may appear in the wash.
        model.setData(index, QVariant{}, PodcastRowDelegate::ShowTitleRole);
        model.setData(index, "Kurze Inhaltsangabe", PodcastRowDelegate::DescriptionRole);
        model.setData(model.index(0, 1), "09.11.2026");
        model.setData(model.index(0, 2), "25:00");
        model.setData(model.index(0, 3), "auf dem iPod");
        auto* row_delegate = new PodcastRowDelegate(&view); view.setItemDelegate(row_delegate);
        view.setRootIsDecorated(false); view.setIndentation(0); view.setSelectionBehavior(QAbstractItemView::SelectRows);
        view.resize(760, 150); view.show();
        for (int column = 0; column < 4; ++column) view.header()->resizeSection(column, column == 0 ? 400 : 110);
        view.selectionModel()->select(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        QApplication::processEvents();
        const auto shot = view.viewport()->grab().toImage();
        for (int column = 1; column < 4; ++column) {
            const auto rect = view.visualRect(model.index(0, column));
            require(shot.pixelColor(rect.left() + 1, rect.bottom() - 4) == QColor(style::selection()),
                    "A selected device podcast has an accent stripe between columns");
        }
        if (captures) shot.save(theme == style::Theme::light ? "ui-shots/review/podcast-columns-light.png" :
                                                               "ui-shots/review/podcast-columns-dark.png");
    }
}
void latest_row_actions() {
    QStandardItemModel model(1, 1);
    const auto row = model.index(0, 0);
    model.setData(row, QString("Ein langer Satz mit einer Beschreibung. ").repeated(45),
                  PodcastRowDelegate::DescriptionRole);
    model.setData(row, true, PodcastRowDelegate::DownloadableRole);
    QStyleOptionViewItem option;
    option.font = QApplication::font();
    PodcastRowDelegate delegate;
    delegate.latest_list = true;
    const int height = delegate.sizeHint(option, row).height();
    require(height >= 72 && height < 96 && height >= 3 * option.fontMetrics.height(),
            "Latest must fit its three lines and compact artwork");
    int actions = 0, menus = 0;
    delegate.play_requested = [&](const QModelIndex&) { ++actions; };
    delegate.menu_requested = [&](const QPoint&) { ++menus; };
    delegate.toggle_notes = [&](const QModelIndex& index) {
        model.setData(index, !index.data(PodcastRowDelegate::ExpandedRole).toBool(), PodcastRowDelegate::ExpandedRole);
    };
    const auto click = [&](int x, int y) {
        QMouseEvent event(QEvent::MouseButtonRelease, QPointF(x, y), QPointF(x, y),
                          Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        delegate.editorEvent(&event, &model, option, row);
    };
    for (const int width : {430, 1100}) {
        option.rect = QRect(0, 0, width, height);
        for (int y = height / 2; y < height && !row.data(PodcastRowDelegate::ExpandedRole).toBool(); y += 3)
            for (int x = width - 210; x < width - 95 && !row.data(PodcastRowDelegate::ExpandedRole).toBool(); x += 3)
                click(x, y);
        require(row.data(PodcastRowDelegate::ExpandedRole).toBool(), "Latest has no right-aligned more link");
        const auto expanded = delegate.sizeHint(option, row).height();
        require(expanded > height, "Latest did not expand its notes");
        option.rect.setHeight(expanded);
        for (int y = expanded - 36; y < expanded && row.data(PodcastRowDelegate::ExpandedRole).toBool(); y += 3)
            for (int x = width - 240; x < width - 95 && row.data(PodcastRowDelegate::ExpandedRole).toBool(); x += 3)
                click(x, y);
        require(!row.data(PodcastRowDelegate::ExpandedRole).toBool(), "Latest has no working less link");
    }
    option.rect = QRect(0, 0, 700, height);
    option.state |= QStyle::State_MouseOver;
    const int before = actions;
    click(45, height / 2);
    require(before == actions, "An undownloaded cover appears playable");
    int cloud_x = 0;
    for (int x = 500; x < 650 && actions == before; ++x) {
        click(x, height / 2);
        cloud_x = x;
    }
    require(actions == before + 1, "The latest download cloud cannot be clicked");
    model.setData(row, 100, PodcastRowDelegate::ProgressRole);
    click(cloud_x, height / 2);
    require(actions == before + 1, "A click on a running transfer starts it again");
    model.setData(row, -1, PodcastRowDelegate::ProgressRole);
    model.setData(row, false, PodcastRowDelegate::DownloadableRole);
    model.setData(row, true, PodcastRowDelegate::PlayableRole);
    click(cloud_x, height / 2);
    click(45, height / 2);
    click(676, height / 2);
    require(actions == before + 2 && menus == 1, "The cover and episode menu have incorrect click targets");
    delegate.quick_actions = false;
    click(45, height / 2);
    click(676, height / 2);
    require(actions == before + 2 && menus == 1, "Hidden latest controls intercept row selection");
}

void large_catalogue() {
    PodcastFeed feed; feed.title = "Large catalogue";
    for (int row = 0; row < 20000; ++row) {
        PodcastEpisode episode; episode.title = "Episode " + std::to_string(row);
        episode.pub_date = stamp(11, 9) - row; episode.play_count = row % 2;
        feed.episodes.push_back(std::move(episode));
    }
    PodcastTreeModel model; model.replace({feed}); model.episodeLimit(0);
    const auto show = model.index(0, 0); model.fetchMore(show);
    require(model.rowCount(show) == 20000, "Large catalogue lost real episodes");
    const auto* cached = model.visibleEpisodes(0).data();
    QElapsedTimer timer; timer.start();
    for (int pass = 0; pass < 5; ++pass)
        for (int row = 0; row < 20000; ++row) {
            require(model.index(row, 0, show).isValid(), "A cached episode cannot be addressed");
            require(model.rowCount(show) == 20000, "Repeated row counting changed the catalogue");
        }
    std::cout << "100000 index/rowCount pairs over 20000 episodes: " << timer.elapsed() << " ms\n";
    require(model.visibleEpisodes(0).data() == cached, "Unchanged episode navigation rebuilds its filtered index");
    model.unplayedOnly(true);
    require(model.visibleCount(0) == 10000, "Filtered episode cache was not invalidated");
    model.unplayedOnly(false);
    require(model.visibleCount(0) == 20000, "Episode cache retained an obsolete filter");
    int covers = 0;
    model.artwork_for = [&](const PodcastFeed&) { ++covers; return QIcon{}; };
    model.fetchAll(0);
    PodcastRowDelegate delegate;
    QStyleOptionViewItem option;
    option.font = QApplication::font();
    const auto grouped = model.index(0, 0);
    for (int row = 0; row < 1000; ++row)
        require(delegate.sizeHint(option, model.index(row, 0, grouped)).height() > 0,
                "A grouped episode measured as an empty row");
    require(covers == 0, "Measuring title rows requested artwork before painting");

    model.presentation(PodcastPresentation::latest);
    timer.restart();
    for (int pass = 0; pass < 5; ++pass) {
        model.search("large catalogue episode 19");
        require(model.rowCount() > 1000, "A broad search lost episodes");
        model.search("large catalogue episode 19999");
        require(model.rowCount() == 1 && model.location(model.index(0, 0)).episode == 19999,
                "A narrower search selected the wrong episode");
        model.search("");
        require(model.rowCount() == 20000, "Clearing the filter did not restore every episode");
    }
    std::cout << "15 search changes over 20000 episodes: " << timer.elapsed() << " ms\n";
    timer.restart();
    for (int tick = 0; tick < 500; ++tick)
        for (int row = 19980; row < 20000; ++row)
            model.setTransferProgress(0, row, tick);
    require(model.index(19999, 0).data(PodcastTreeModel::ProgressRole).toInt() == 499,
            "The last transfer update went to the wrong row");
    std::cout << "10000 transfer updates over 20000 episodes: " << timer.elapsed() << " ms\n";
}

void badge_updates() {
    PodcastFeed feed;
    feed.episodes.resize(3);
    PodcastFeedModel model;
    model.replace({feed});
    const auto badge = [&] { return model.index(0, 4).data().toString(); };
    require(badge() == "3 ungehörte Folgen", "Incorrect initial unplayed badge");
    auto& changed = feed.episodes[0];
    changed.play_count = 1;
    model.updateEpisode(0, 0, changed);
    require(badge() == "2 ungehörte Folgen", "An updated play count did not reach the badge");
    changed.listened_override = false;
    model.updateEpisode(0, 0, changed);
    require(badge() == "3 ungehörte Folgen", "An explicit unplayed mark did not reach the badge");
    model.language(true);
    model.badgeMode(PodcastBadge::notTransferred);
    require(badge() == "3 not on this iPod", "The badge retained a previous mode or language");
    changed.ipod_db_track_id = 42;
    model.updateEpisode(0, 0, changed);
    model.updateEpisode(0, 0, changed);
    require(badge() == "2 not on this iPod", "Repeated device updates changed the badge twice");
    feed.episodes.resize(1);
    model.replace({feed});
    require(badge() == "0 not on this iPod", "A replacement catalogue inherited old badge counts");
}
}
int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        dates(); cover_icons(); paint_and_interaction(application.arguments().contains("--screenshots"));
        latest_row_actions(); large_catalogue(); badge_updates();
        std::cout << "Validated localized dates, chronological sorting, podcast selection, explicit notes, download hit areas and column painting\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
