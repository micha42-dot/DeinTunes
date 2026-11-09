// SPDX-License-Identifier: MIT
#include "design.hpp"
#include "podcast_model.hpp"
#include "podcast_row_delegate.hpp"
#include "podcast_tree_model.hpp"
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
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
        for (int x = rect.left(); x <= rect.right(); ++x)
            if (image.pixelColor(x, y) == color) ++count;
    return count;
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
        QTreeView view; view.setModel(&model); style::apply_theme(&view, theme); view.ensurePolished();
        PodcastRowDelegate delegate;
        QStyleOptionViewItem option;
        option.widget = &view; option.font = view.font(); option.rect = QRect(0, 0, 700, 100);
        option.state = QStyle::State_Enabled | QStyle::State_Selected | QStyle::State_Active;
        option.palette = view.palette();
        // Custom text must stay readable even if Windows supplies an opposite
        // highlighted-text color while focus crosses between the two sidebars.
        option.palette.setColor(QPalette::HighlightedText, theme == style::Theme::light ? Qt::white : Qt::black);
        QImage image(700, 100, QImage::Format_ARGB32_Premultiplied); image.fill(Qt::transparent);
        { QPainter painter(&image); delegate.paint(&painter, option, index); }
        require(image.pixelColor(8, 92) == QColor(style::selection()), "Podcast selection paints stacked native highlights");
        require(ink(image, QRect(6, 21, 500, 23), QColor(style::text_primary())) > 10,
                "Selected podcast title does not use its contrast-safe foreground");
        require(ink(image, QRect(6, 44, 400, 16), QColor(style::text_secondary())) > 5,
                "Selected podcast date is not readable");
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
        release(680, 50, Qt::RightButton);
        require(notes == 0 && actions == 0, "A right click triggers a podcast action");
        release(680, 50, Qt::LeftButton);
        require(actions == 1 && notes == 0, "The download control overlaps the notes link");
        bool found_link = false;
        for (int x = 5; x < 650 && !found_link; ++x) {
            release(x, 50, Qt::LeftButton);
            found_link = notes == 1;
        }
        require(found_link, "The explicit notes link is unreachable");
        if (captures) {
            QDir().mkpath("ui-shots/review");
            image.save(theme == style::Theme::light ? "ui-shots/review/podcast-selected-light.png" :
                                                        "ui-shots/review/podcast-selected-dark.png");
        }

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
}
}
int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        dates(); paint_and_interaction(application.arguments().contains("--screenshots")); large_catalogue();
        std::cout << "Validated localized dates, chronological sorting, podcast selection, explicit notes, download hit areas and column painting\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
