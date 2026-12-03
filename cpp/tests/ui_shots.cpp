// SPDX-License-Identifier: MIT
// Developer tool, not a test: renders the window offscreen and writes PNGs, so a
// reviewer without a display can look at the layout.
//
//   ui-shots [database] [language de|en]
//   ui-shots --fixture <dir> [de|en]
//   ui-shots --check            (walk a generated device fixture, fail on findings)
//   ui-shots --mockup final [light] (the shipped look as PNG under ui-shots/mockups)
//
// Runs with QT_QPA_PLATFORM=offscreen; QWidget::grab() does not need a screen.
#include "window.hpp"
#include "design.hpp"
#include "playlist_rules_dialog.hpp"
#include "smart_rules.hpp"
#include "sync_plan.hpp"
#include "host_index_fixture.hpp"
#include "album_fixture.hpp"
#include "playlist_store.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFontDatabase>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QStringList>
#include <QTableView>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTreeView>
#include <algorithm>
#include <filesystem>
#include <iostream>

using namespace deintunes::desktop::qt;

namespace {

QString out_dir;
// Every cut or squashed text found while walking the tree, as path plus reason.
QStringList findings;
// --check prints a single result line; the PNG paths would only clutter the log.
bool quiet = false;

QString widget_path(const QString& parent, const QWidget* widget) {
    const auto name = widget->objectName().isEmpty()
                          ? QString::fromLatin1(widget->metaObject()->className())
                          : widget->objectName();
    return parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
}

// ── final look (shipped): Variante C „Akzent-Navigation" ────────────────────
// The mockup flag is retired: variant C is the shipped sheet now, so --mockup
// only keeps an empty overlay for the file-name contract of older scripts.
QString mockup_overlay(char variant) {
    (void)variant;
    // No overlay: the shipped sheet IS variant C. Kept so older --mockup calls
    // still render the real window instead of failing on an unknown variant.
    return {};
}

// Everything the pixels cannot tell: wording, size, visibility and whether a text
// needs more room than its widget got (a clipped label is a silent layout bug).
//
// The comparison is against the widget's own request, not against a guessed
// margin: `sizeHint()` already contains the padding of the style sheet, so a box
// smaller than its hint is the defect and a box that matches it fits. A wrapping
// label is measured with `heightForWidth()`, because its hint describes the
// unwrapped text and would report every paragraph as cut.
void dump(QWidget* widget, QTextStream& out, int depth, const QString& parent_path) {
    const auto indent = QString(depth * 2, QLatin1Char(' '));
    const auto path = widget_path(parent_path, widget);
    QString text;
    if (const auto* label = qobject_cast<QLabel*>(widget)) text = label->text();
    else if (const auto* button = qobject_cast<QPushButton*>(widget)) text = button->text();
    else if (const auto* check = qobject_cast<QCheckBox*>(widget)) text = check->text();
    else if (const auto* line = qobject_cast<QLineEdit*>(widget)) text = line->placeholderText();
    else if (const auto* combo = qobject_cast<QComboBox*>(widget))
        text = combo->currentText();
    text.replace(QLatin1Char('\n'), QStringLiteral("\u23ce"));

    const auto rect = widget->geometry();
    const auto hint = widget->sizeHint();
    out << indent << widget->metaObject()->className()
        << (widget->objectName().isEmpty()
                ? QString{}
                : QStringLiteral(" \"") + widget->objectName() + QLatin1Char('"'))
        << QStringLiteral(" [%1,%2 %3x%4] hint %5x%6")
               .arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height())
               .arg(hint.width()).arg(hint.height());
    if (!widget->isVisible()) out << QStringLiteral(" HIDDEN");
    if (!widget->isEnabled()) out << QStringLiteral(" DISABLED");
    if (!text.isEmpty())
        out << QStringLiteral("  \u00ab") << text << QStringLiteral("\u00bb");

    // Only widgets that draw their own text can be cut off. The hint of a combo
    // or line edit says nothing about its content, so those stay out.
    const auto* label = qobject_cast<QLabel*>(widget);
    const auto* button = qobject_cast<QPushButton*>(widget);
    const auto* check = qobject_cast<QCheckBox*>(widget);
    QString problem;
    if (!text.isEmpty() && widget->isVisible() &&
        (label != nullptr || button != nullptr || check != nullptr) && widget->width() > 0) {
        if (label != nullptr && label->wordWrap()) {
            const auto needed = label->heightForWidth(widget->width());
            if (needed > widget->height() + 2)
                problem = QStringLiteral(
                              "**CUT-VERTICAL** wrapped text needs %1px height, has %2px")
                              .arg(needed).arg(widget->height());
        } else {
            if (hint.width() > widget->width() + 2)
                problem = QStringLiteral("**CUT-HORIZONTAL** hint is %1px wide, has %2px")
                              .arg(hint.width()).arg(widget->width());
            if (widget->height() > 0 && hint.height() > widget->height() + 2)
                problem += QStringLiteral("%1**SQUASHED** hint is %2px high, has %3px")
                               .arg(problem.isEmpty() ? QString{} : QStringLiteral(" "))
                               .arg(hint.height()).arg(widget->height());
        }
    }
    if (problem.isEmpty() && widget->isVisible() &&
        (widget->width() <= 0 || widget->height() <= 0))
        problem = QStringLiteral("**ZERO SIZE**");
    // A side-pane list that scrolls horizontally hides the right-hand part of its rows
    // (the episode count sits there); the lists fit their rows instead.
    if (problem.isEmpty()) {
        if (const auto* list = qobject_cast<QListWidget*>(widget);
            list && list->isVisible() && list->horizontalScrollBar() &&
            list->horizontalScrollBar()->maximum() > 0) {
            problem = QStringLiteral("**SCROLL-HORIZONTAL** content is %1px wider than the "
                                     "viewport")
                          .arg(list->horizontalScrollBar()->maximum());
        }
    }
    if (!problem.isEmpty()) {
        out << QStringLiteral("  ") << problem;
        findings << path + QStringLiteral(": ") + problem;
    }
    out << QLatin1Char('\n');
    for (const auto* child : widget->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        dump(const_cast<QWidget*>(child), out, depth + 1, path);
}

void dump_actions(QWidget* widget, QTextStream& out) {
    out << "=== Aktionen (QAction) ===\n";
    for (const auto* action : widget->findChildren<QAction*>()) {
        if (action->isSeparator()) continue;
        out << (action->isEnabled() ? "  [x] " : "  [ ] ") << action->objectName()
            << QStringLiteral("  \u00ab") << action->text().remove(QLatin1Char('&'))
            << QStringLiteral("\u00bb");
        if (action->shortcut().isEmpty() == false)
            out << QStringLiteral("  ") << action->shortcut().toString();
        if (!action->isVisible()) out << QStringLiteral("  HIDDEN");
        out << QLatin1Char('\n');
    }
}

void settle(int milliseconds = 400) {
    QElapsedTimer timer;
    timer.start();
    do {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(1);
    } while (timer.elapsed() < milliseconds);
}

void shoot(QWidget* widget, const QString& name) {
    settle();
    const auto pixmap = widget->grab();
    const auto path = out_dir + QLatin1Char('/') + name + QStringLiteral(".png");
    if (!pixmap.save(path))
        std::cerr << "could not write " << path.toStdString() << "\n";
    else if (!quiet)
        std::cout << path.toStdString() << "  " << pixmap.width() << "x" << pixmap.height()
                  << "\n";
}

// ── a real iPod folder for the review ─────────────────────────────────────────
// The database is the shape the Qt tests use (qt_window_test.cpp): tracks, playlists,
// albums, podcasts, artists and the music category, so the device view loads it like
// a real iPod instead of an invented one.
namespace fixture {
using namespace deintunes::ipod;
using Bytes = std::vector<std::uint8_t>;

void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (i * 8));
}
Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size);
    std::copy_n(magic, 4, bytes.begin());
    put(bytes, 4, static_cast<std::uint32_t>(size));
    return bytes;
}
Bytes database(std::size_t count) {
    auto root = header("mhbd", 244); put(root, 12, 1); put(root, 16, 79); put(root, 20, 6);
    put(root, 36, 3000); put(root, 40, 0);
    auto tracks = header("mhlt", 12); put(tracks, 8, static_cast<std::uint32_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        RecordDocument row; row.header = header("mhit", 212);
        set_record_unsigned(row, "track_id", i + 1);
        set_record_unsigned(row, "db_track_id", 0xfedcba9800000000ULL + i);
        set_record_unsigned(row, "length", (i + 1) * 1000);
        set_record_unsigned(row, "media_type", i == 1 || i == 2 ? 4 : 1);
        row.metadata = {write_mhod_text(1, "Track " + std::to_string(i + 1)),
                        write_mhod_text(4, "Artist"), write_mhod_text(3, "Album"),
                        write_mhod_text(2, ":iPod_Control:Music:F00:Track " + std::to_string(i + 1) + ".mp3")};
        const auto bytes = write_record(row);
        tracks.insert(tracks.end(), bytes.begin(), bytes.end());
    }
    auto track_ds = header("mhsd", 16); put(track_ds, 12, 1);
    track_ds.insert(track_ds.end(), tracks.begin(), tracks.end());
    put(track_ds, 8, static_cast<std::uint32_t>(track_ds.size()));
    RecordDocument playlist; playlist.header = header("mhyp", 108);
    set_record_unsigned(playlist, "playlist_id", 900);
    playlist.metadata = {write_mhod_text(1, "Manual")};
    for (const auto id : {3U, 1U, 3U}) {
        PlaylistEntryValues entry; entry.track_id = id;
        entry.position = static_cast<std::uint32_t>(playlist.entries.size());
        playlist.entries.push_back(read_record(write_playlist_entry(entry)));
    }
    RecordDocument master; master.header = header("mhyp", 108);
    set_record_unsigned(master, "playlist_id", 1); set_record_unsigned(master, "master_flag", 1);
    for (std::size_t i = 0; i < count; ++i) {
        PlaylistEntryValues entry; entry.track_id = static_cast<std::uint32_t>(i + 1);
        entry.position = static_cast<std::uint32_t>(master.entries.size());
        master.entries.push_back(read_record(write_playlist_entry(entry)));
    }
    auto lists = header("mhlp", 12); put(lists, 8, 2);
    for (const auto* source : {&master, &playlist}) {
        const auto bytes = write_record(*source);
        lists.insert(lists.end(), bytes.begin(), bytes.end());
    }
    auto playlist_ds = header("mhsd", 16); put(playlist_ds, 12, 2);
    playlist_ds.insert(playlist_ds.end(), lists.begin(), lists.end());
    put(playlist_ds, 8, static_cast<std::uint32_t>(playlist_ds.size()));
    auto albums = header("mhla", 12); put(albums, 8, 0);
    auto album_ds = header("mhsd", 16); put(album_ds, 12, 4);
    album_ds.insert(album_ds.end(), albums.begin(), albums.end());
    put(album_ds, 8, static_cast<std::uint32_t>(album_ds.size()));
    auto podcasts = header("mhlp", 12); put(podcasts, 8, 1);
    {
        RecordDocument podcast_master; podcast_master.header = header("mhyp", 108);
        set_record_unsigned(podcast_master, "playlist_id", 101);
        set_record_unsigned(podcast_master, "master_flag", 1);
        for (std::size_t i = 0; i < count; ++i) {
            PlaylistEntryValues entry; entry.track_id = static_cast<std::uint32_t>(i + 1);
            entry.position = static_cast<std::uint32_t>(podcast_master.entries.size());
            podcast_master.entries.push_back(read_record(write_playlist_entry(entry)));
        }
        const auto bytes = write_record(podcast_master);
        podcasts.insert(podcasts.end(), bytes.begin(), bytes.end());
    }
    auto podcast_ds = header("mhsd", 16); put(podcast_ds, 12, 3);
    podcast_ds.insert(podcast_ds.end(), podcasts.begin(), podcasts.end());
    put(podcast_ds, 8, static_cast<std::uint32_t>(podcast_ds.size()));
    auto artists = header("mhli", 12); put(artists, 8, 0);
    auto artist_ds = header("mhsd", 16); put(artist_ds, 12, 8);
    artist_ds.insert(artist_ds.end(), artists.begin(), artists.end());
    put(artist_ds, 8, static_cast<std::uint32_t>(artist_ds.size()));
    RecordDocument category; category.header = header("mhyp", 108);
    set_record_unsigned(category, "playlist_id", 500);
    set_record_unsigned(category, "master_flag", 1);
    set_record_unsigned(category, "mhsd5_type", 4);
    category.metadata = {write_mhod_text(1, "Music")};
    auto categories = header("mhlp", 12); put(categories, 8, 1);
    {
        const auto bytes = write_record(category);
        categories.insert(categories.end(), bytes.begin(), bytes.end());
    }
    auto category_ds = header("mhsd", 16); put(category_ds, 12, 5);
    category_ds.insert(category_ds.end(), categories.begin(), categories.end());
    put(category_ds, 8, static_cast<std::uint32_t>(category_ds.size()));
    for (const auto* section : {&track_ds, &playlist_ds, &album_ds, &podcast_ds, &artist_ds, &category_ds})
        root.insert(root.end(), section->begin(), section->end());
    put(root, 8, static_cast<std::uint32_t>(root.size()));
    return root;
}

bool write(const QString& directory) {
    if (!QDir().mkpath(directory + QStringLiteral("/iPod_Control/iTunes")) ||
        !QDir().mkpath(directory + QStringLiteral("/iPod_Control/Device")) ||
        !QDir().mkpath(directory + QStringLiteral("/iPod_Control/Music/F00")))
        return false;
    {
        QFile info(directory + QStringLiteral("/iPod_Control/Device/SysInfo"));
        if (!info.open(QIODevice::WriteOnly)) return false;
        info.write("FirewireGuid: 0011223344556677\nModelNumStr: xA623\n");
    }
    const auto bytes = database(5);
    QFile out(directory + QStringLiteral("/iPod_Control/iTunes/iTunesDB"));
    if (!out.open(QIODevice::WriteOnly)) return false;
    if (out.write(reinterpret_cast<const char*>(bytes.data()),
                  static_cast<qint64>(bytes.size())) != static_cast<qint64>(bytes.size()))
        return false;
    for (const auto* name : {"/iPod_Control/Music/F00/Track 1.mp3",
                             "/iPod_Control/Music/F00/Track 2.mp3"}) {
        QFile payload(directory + QString::fromLatin1(name));
        if (!payload.open(QIODevice::WriteOnly) || payload.write("audio", 5) != 5) return false;
    }
    // Two subscriptions of this device, so the podcast page shows its left pane list with a
    // selected show, its episodes and the feed poll under the list instead of an empty page.
    if (!QDir().mkpath(directory + QStringLiteral("/iPod_Control/iOpenPodPodcasts"))) return false;
    const auto podcast_dir = directory + QStringLiteral("/iPod_Control/iOpenPodPodcasts");
    const auto cover_path = podcast_dir + QStringLiteral("/tagesblick.png");
    QPixmap cover(160, 160);
    cover.fill(QColor("#1f524b"));
    {
        QPainter painter(&cover);
        painter.setPen(QColor("#f8f1d8"));
        painter.setFont(QFont(QStringLiteral("Segoe UI"), 17, QFont::Bold));
        painter.drawText(cover.rect(), Qt::AlignCenter, QStringLiteral("TAGES\nBLICK"));
    }
    if (!cover.save(cover_path)) return false;
    QFile subscriptions(podcast_dir + QStringLiteral("/subscriptions.json"));
    if (!subscriptions.open(QIODevice::WriteOnly)) return false;
    const auto catalogue = QJsonDocument::fromJson(R"({
  "version": 1,
  "feeds": [
    {"feed_url": "https://example.invalid/tagesblick.xml", "title": "Tagesblick",
     "author": "Redaktion Tagesblick", "category": "News", "language": "de-de",
     "episode_slots": 5, "fill_mode": "newest", "clear_when_listened": false,
     "clear_older_than": "never", "clear_method": "remove",
     "episodes": [
       {"guid": "tb-3", "title": "Der Morgen in fünf Minuten",
        "audio_url": "https://example.invalid/tb-3.mp3", "pub_date": 1794000000,
        "description": "Wie verändert sich der Alltag in einer Stadt, wenn die Straßen für ein Wochenende frei von Autos bleiben? Die Redaktion begleitet Anwohner und Ladenbesitzer und fragt, welche Erfahrungen sie mit dem neuen Verkehrsplan gemacht haben. Außerdem geht es um die Zahlen hinter dem Versuch und darum, welche Änderungen der Stadtrat als Nächstes besprechen will.",
        "duration_seconds": 312, "status": "downloaded", "play_count": 0},
       {"guid": "tb-2", "title": "Was die Woche bringt",
        "audio_url": "https://example.invalid/tb-2.mp3", "pub_date": 1793000000,
        "description": "Die Termine der Woche und die Geschichten hinter den Schlagzeilen.",
        "duration_seconds": 1440, "status": "downloaded", "play_count": 1},
       {"guid": "tb-1", "title": "Rückblick und Ausblick",
        "audio_url": "https://example.invalid/tb-1.mp3", "pub_date": 1792000000,
        "duration_seconds": 1920, "status": "on_ipod", "play_count": 0}
     ]},
    {"feed_url": "https://example.invalid/werkstatt.xml",
     "title": "Werkstattgespräche über Handwerk, Werkzeuge und den Rest der Woche",
     "author": "Studio Nord", "category": "Technology", "language": "de-de",
     "episode_slots": 3, "fill_mode": "next", "clear_when_listened": true,
     "clear_older_than": "1_month", "clear_method": "replace",
     "episodes": [
       {"guid": "wg-2", "title": "Über Werkzeuge und Wege",
        "audio_url": "https://example.invalid/wg-2.mp3", "pub_date": 1792500000,
        "description": "Ein Besuch bei einer Tischlerin, die ihre Hobel selbst baut.",
        "duration_seconds": 2700, "status": "not_downloaded", "play_count": 0}
     ]}
  ]
}
)");
    auto root = catalogue.object();
    auto feeds = root.value("feeds").toArray();
    auto feed = feeds.at(0).toObject();
    feed.insert("artwork_path", cover_path);
    auto episodes = feed.value("episodes").toArray();
    const auto now = QDateTime::currentSecsSinceEpoch();
    for (int i = 0; i < episodes.size(); ++i) {
        auto episode = episodes.at(i).toObject();
        episode.insert("pub_date", now - i * 86400);
        episodes.replace(i, episode);
    }
    feed.insert("episodes", episodes);
    feeds.replace(0, feed);
    root.insert("feeds", feeds);
    if (subscriptions.write(QJsonDocument(root).toJson(QJsonDocument::Compact)) < 0) return false;
    return true;
}
} // namespace fixture

} // namespace

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    // The offscreen backend can default to the bundled emoji font for digits and spaces.
    // Use the text face from the same directory for screenshots and layout measurements.
    if (application.platformName() == QStringLiteral("offscreen") && QFontDatabase::hasFamily(QStringLiteral("Noto Sans"))) {
        auto font = application.font();
        font.setFamily(QStringLiteral("Noto Sans"));
        application.setFont(font);
    }
    // Every render owns its profile; reviewing UI never reads or changes personal settings.
    QTemporaryDir profile;
    if (!profile.isValid()) return 1;
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    QStringList arguments;
    for (int index = 1; index < argc; ++index)
        arguments << QString::fromLocal8Bit(argv[index]);
    // --check is the gate: it generates its own device fixture, keeps everything in a
    // temporary directory and fails the run when the walk reports a cut text.
    const bool check = arguments.contains(QStringLiteral("--check"));
    QTemporaryDir scratch;
    if (check && !scratch.isValid()) {
        std::cerr << "could not create the temporary directory\n";
        return 1;
    }
    // Final look (shipped): the window itself, dark plus an optional "light" pass.
    // --mockup final [light] renders the real sheet into ui-shots/mockups; the
    // old a|b|c flags map onto the same final window.
    {
        int at = arguments.indexOf(QStringLiteral("--mockup"));
        if (at >= 0) {
            const QString which = arguments.value(at + 1).toLower();
            const char variant = which.isEmpty() ? 'c' : which.at(0).toLatin1();
            if (variant != 'a' && variant != 'b' && variant != 'c' && variant != 'f') {
                std::cerr << "unknown mockup, want final (a, b, c map to it too)\n";
                return 1;
            }
            QTemporaryDir fixture_dir;
            if (!fixture_dir.isValid() || !fixture::write(fixture_dir.path())) {
                std::cerr << "could not create the device fixture\n";
                return 1;
            }
            const bool english = arguments.contains(QStringLiteral("en"));
            const bool light = arguments.contains(QStringLiteral("light"));
            Window window(english);
            window.resize(1400, 900);
            // Use the production menu path, including persisted preference and
            // regenerated icons. Changing only the sheet left dark-theme icons
            // behind in light captures and was undone by source publication.
            window.findChild<QAction*>(light ? "theme1" : "theme2")->trigger();
            window.show();
            settle(800);
            window.openDatabase(fixture_dir.path() +
                                QStringLiteral("/iPod_Control/iTunes/iTunesDB"));
            settle(1500);
            settle();
            const QString dir = QStringLiteral("ui-shots/mockups");
            QDir().mkpath(dir);
            out_dir = dir;
            quiet = true;
            const QString suffix = light ? QStringLiteral("-light") : QString{};
            const QString tag = QStringLiteral("final");
            const auto grab = [&](const QString& name) { shoot(&window, name + suffix); };
            grab(QStringLiteral("mockup-%1-window").arg(tag));
            window.setPage(kPageSync); settle();
            grab(QStringLiteral("mockup-final-sync"));
            window.setPage(kPagePhotos); settle();
            grab(QStringLiteral("mockup-final-photos"));
            window.setPage(kPageSettings); settle();
            grab(QStringLiteral("mockup-final-settings"));
            window.setPage(kPageDevice); settle();
            {
                SyncSettingsDialog dialog(DeviceSyncPolicy{}, QJsonArray{}, english, {}, &window);
                dialog.show(); settle();
                shoot(&dialog, QStringLiteral("mockup-final-sync-settings") + suffix);
            }
            if (auto* sidebar = window.findChild<QWidget*>(QStringLiteral("sidebar")))
                shoot(sidebar, QStringLiteral("mockup-%1-sidebar%2").arg(tag).arg(suffix));
            if (auto* table = window.findChild<QTableView*>(QStringLiteral("trackTable")))
                shoot(table, QStringLiteral("mockup-%1-tracks%2").arg(tag).arg(suffix));
            if (auto* podcasts = window.findChild<QPushButton*>(QStringLiteral("sidebarCategory1"))) podcasts->click();
            settle();
            grab(QStringLiteral("mockup-%1-podcasts").arg(tag));
            if (auto* tree = window.findChild<QTreeView*>(QStringLiteral("podcastPageTree"));
                tree && tree->model()->rowCount() > 0) {
                const auto show = tree->model()->index(0, 0);
                tree->expand(show); settle();
                const auto episode = tree->model()->index(0, 0, show);
                tree->setCurrentIndex(episode.isValid() ? episode : show); settle();
                grab(QStringLiteral("mockup-final-podcasts-selected"));
                window.findChild<QAction*>(QStringLiteral("podcastLatest"))->trigger(); settle();
                tree->setCurrentIndex(tree->model()->index(0, 0)); settle();
                grab(QStringLiteral("mockup-final-latest-selected"));
                window.findChild<QAction*>(QStringLiteral("podcastSeries"))->trigger(); settle();
            }
            {
                const auto local_podcasts = profile.filePath("data/library/podcasts");
                // Reconciliation can rewrite the device file to omit remote-only
                // episodes. Use the original fixture for the PC catalogue.
                QTemporaryDir podcast_fixture;
                if (!podcast_fixture.isValid() || !fixture::write(podcast_fixture.path()) ||
                    !QDir().mkpath(local_podcasts) ||
                    !QFile::copy(podcast_fixture.filePath("iPod_Control/iOpenPodPodcasts/subscriptions.json"),
                                 local_podcasts + "/subscriptions.json"))
                    throw std::runtime_error("Cannot create the PC podcast screenshot fixture");
                window.findChild<QPushButton*>("libraryLocal1")->click();
                settle();
                auto* tree = window.findChild<QTreeView*>("podcastPageTree");
                const auto root = tree->rootIndex();
                if (!root.isValid()) throw std::runtime_error("The PC podcast series was not selected");
                const auto episode = tree->model()->index(0, 0, root);
                tree->expand(episode);
                settle();
                grab(QStringLiteral("mockup-final-local-podcasts"));
                window.findChild<QPushButton*>("podcastModeLatest")->click();
                auto* range = window.findChild<QComboBox*>("podcastLatestRange");
                range->setCurrentIndex(range->findData(0));
                settle();
                grab(QStringLiteral("mockup-final-local-latest"));
                window.findChild<QPushButton*>("podcastLibraryBack")->click();
                settle();
            }
            if (auto* playlists_row =
                    window.findChild<QPushButton*>(QStringLiteral("sidebarCategory6"))) {
                playlists_row->click();
                settle();
                window.setPage(kPageDevice);
                settle();
                grab(QStringLiteral("mockup-%1-playlists").arg(tag));
            }
            {
                SmartPlaylistDialog editor({}, [english](const char* de, const char* en) { return QString::fromUtf8(english ? en : de); }, &window);
                auto payload = smart_playlist_preset(QStringLiteral("Meistgehörte Titel"));
                auto rules = parse_smart_rules(payload.value("smart_playlist_rules").toObject());
                SmartRuleEntry media; media.rule.field_id = 0x3c; media.rule.action_id = 1;
                media.rule.from_value = media.rule.to_value = 1; media.rule.from_units = media.rule.to_units = 1;
                rules.entries.insert(rules.entries.begin(), media);
                payload.insert("smart_playlist_rules", smart_rules_json(rules));
                editor.set_payload(payload); editor.show(); settle();
                shoot(&editor, QStringLiteral("mockup-final-smart-playlist") + suffix);
            }
            const auto index = profile.path() + QStringLiteral("/pc-index.sqlite3");
            host_fixture::write(index);
            {
                PlaylistStore store; std::string error;
                if (!store.open(error)) throw std::runtime_error(error);
                const auto file = QFileInfo(index).absolutePath() + QStringLiteral("/Straße 1.mp3");
                QJsonObject list{{"Title", "Unterwegs"}, {"local_paths", QJsonArray{file}}, {"sort_order", 1}};
                if (!store.save(QJsonDocument(list).toJson(QJsonDocument::Compact).toStdString(), error)) throw std::runtime_error(error);
            }
            window.openHostIndex(index); settle(1200);
            if (auto* playlists = window.findChild<QPushButton*>(QStringLiteral("libraryLocal6"))) playlists->click();
            settle();
            grab(QStringLiteral("mockup-final-local-playlists"));
            const auto albums = profile.filePath("albums.sqlite3");
            host_fixture::write(albums, album_fixture::tracks);
            int track_number = 0;
            for (const auto& track : album_fixture::tracks) {
                // Embed the artwork in the test files so this capture exercises the real cover loader.
                const bool live = track.album.contains("Live"), glass = track.album.contains("Glas");
                QImage cover(160, 160, QImage::Format_RGB32);
                cover.fill(QColor(live ? "#24134a" : glass ? "#144752" : "#1d3260"));
                QPainter p(&cover);
                p.setRenderHint(QPainter::Antialiasing);
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(live ? "#c6a9ff" : glass ? "#9dedcf" : "#f1aa78"));
                p.drawEllipse(QRect(live ? 25 : 66, 25, 70, 70));
                p.setPen(QPen(QColor(live ? "#e16b99" : glass ? "#59b2ba" : "#5887ad"), 7));
                for (int line = 0; line < 6; ++line)
                    p.drawLine(-10, 64 + line * 14, 170, (live ? 115 : 35) + line * 14);
                p.end();
                album_fixture::write_cover(profile.filePath(QStringLiteral("Straße %1.mp3").arg(++track_number)), cover);
            }
            window.openHostIndex(albums);
            settle(1200);
            window.findChild<QPushButton*>("libraryLocal0")->click();
            settle();
            window.findChild<QComboBox*>("libraryView")->setCurrentIndex(1);
            auto* groups = window.findChild<QListView*>("libraryGroups");
            if (groups->model()->rowCount() != 3) throw std::runtime_error("Missing PC screenshot albums");
            auto* gallery = window.findChild<QListView*>("albumGallery");
            if (!gallery->isVisible()) throw std::runtime_error("The album gallery is not visible");
            grab(QStringLiteral("mockup-final-album-gallery"));
            gallery->clicked(gallery->model()->index(0, 0));
            settle();
            grab(QStringLiteral("mockup-final-albums"));
            window.resize(1080, 720);
            grab(QStringLiteral("mockup-final-albums-compact"));
            if (window.findChild<QTableView*>("libraryTable")->horizontalScrollBar()->maximum() > 0)
                throw std::runtime_error("The compact album track list cuts off its final column");
            window.resize(1400, 900);
            window.findChild<QLineEdit*>("libraryFilter")->setText(QStringLiteral("Spiegelung"));
            grab(QStringLiteral("mockup-final-album-search"));
            return 0;
        }
    }
    out_dir = check ? scratch.path() : QStringLiteral("ui-shots");
    quiet = check;
    QDir().mkpath(out_dir);

    // ── fixture: a real iPod folder instead of a database path ─────────────
    //   ui-shots --fixture <dir> [de|en]
    // Writes <dir>/iPod_Control (SysInfo, iTunesDB, payload files) with the same
    // database shape the Qt tests use, so the device view can be reviewed without
    // hardware.
    QString database = arguments.value(0);
    QString language = arguments.value(1);
    if (database == QLatin1String("--fixture") && arguments.size() > 1) {
        const auto directory = arguments.value(1);
        if (!fixture::write(directory)) {
            std::cerr << "could not create the device fixture\n";
            return 1;
        }
        database = directory + QStringLiteral("/iPod_Control/iTunes/iTunesDB");
        language = arguments.value(2);
    } else if (check) {
        // The capacity block, the device card and the podcast pane only exist with a
        // device, so the gate always opens the generated fixture. A trailing "de"/"en"
        // selects the language the walk runs in.
        const auto directory = QDir(scratch.path()).filePath(QStringLiteral("fixture"));
        if (!fixture::write(directory)) {
            std::cerr << "could not create the device fixture\n";
            return 1;
        }
        database = directory + QStringLiteral("/iPod_Control/iTunes/iTunesDB");
        language = arguments.contains(QStringLiteral("en")) ? QStringLiteral("en") : QString{};
    }
    const bool english = language == QLatin1String("en");
    Window window(english);
    window.resize(1400, 900);
    window.show();
    settle(800);

    if (!database.isEmpty()) {
        window.openDatabase(database);
        settle(1500);
    }

    shoot(&window, QStringLiteral("01-window-initial"));
    QFile report(out_dir + QStringLiteral("/ui-dump.txt"));
    if (!report.open(QIODevice::WriteOnly | QIODevice::Text)) {
        std::cerr << "could not open the dump file\n";
        return 1;
    }
    QTextStream out(&report);
    out << "Widget-Baum der Oberfläche (1400x900, " << (english ? "en" : "de") << ")\n";
    out << "Legende: [x,y BxH] hint WxH = Größe, die das Widget selbst anfordert.\n";
    out << "  CUT-HORIZONTAL / SQUASHED = Box kleiner als hint, Text wird abgeschnitten\n";
    out << "  CUT-VERTICAL = umbrochener Text braucht mehr Höhe, als die Box hat\n";
    const auto dump_page = [&](const QString& title) {
        out << "\n\n########## " << title << " ##########\n";
        dump(&window, out, 0, QString{});
    };
    dump_page(QStringLiteral("initial"));
    for (const auto& [page, name] : {std::pair{kPageLibrary, "02-library"},
                                     std::pair{kPageSync, "03-sync"},
                                     std::pair{kPagePhotos, "04-photos"},
                                     std::pair{kPageSettings, "05-settings"},
                                     std::pair{kPagePodcasts, "06-podcasts"}}) {
        window.setPage(page);
        settle();
        shoot(&window, name);
        dump_page(QString::fromLatin1(name));
    }
    // The device's playlists are a list beside the tracks (playlistBrowser.py:1795-1815):
    // the shot proves the panel, and the walk checks its rows for cut text.
    if (auto* playlists_row = window.findChild<QPushButton*>(QStringLiteral("sidebarCategory6"))) {
        playlists_row->click();
        settle();
        window.setPage(kPageDevice);
        settle();
        shoot(&window, QStringLiteral("11-device-playlists"));
        dump_page(QStringLiteral("11-device-playlists"));
    }
    // The column set and widths the settings file produced (MBListView.py:563-587).
    if (auto* table = window.findChild<QTableView*>(QStringLiteral("trackTable"))) {
        if (auto* model = table->model()) {
            out << "\n\n########## Spalten der Titelliste (" << model->columnCount()
                << ") ##########\n";
            for (int column = 0; column < model->columnCount(); ++column)
                out << "  " << column << "  «"
                    << model->headerData(column, Qt::Horizontal).toString() << "»  "
                    << table->columnWidth(column) << "px\n";
        }
    }
    dump_actions(&window, out);

    // ── the smart playlist editor ────────────────────────────────────────────────
    // A dialog cannot be reached from the window dump, so it is rendered on its own:
    // single column like iTunes: name, match sentence, criteria, limit, switches.
    {
        const auto text_pair = [english](const char* german, const char* english_text) {
            return QString::fromUtf8(english ? english_text : german);
        };
        SmartPlaylistDialog dialog(
            {{900, QStringLiteral("Manuell")}, {901, QStringLiteral("Favoriten")}}, text_pair);
        auto payload = smart_playlist_preset(QStringLiteral("Meistgehörte Titel"));
        auto group = parse_smart_rules(payload.value("smart_playlist_rules").toObject());
        SmartRuleEntry media; media.rule.field_id = 0x3c; media.rule.action_id = 1;
        media.rule.from_value = media.rule.to_value = 1; media.rule.from_units = media.rule.to_units = 1;
        group.entries.insert(group.entries.begin(), media);
        payload.insert("smart_playlist_rules", smart_rules_json(group));
        dialog.set_payload(payload);
        // Eine Medienart-Regel wie im Original: die Werteliste muss "Musik",
        // "Podcast", "Hörbuch" … heißen (iTunes de.lproj), nicht englisch.
        // Choice-Felder nutzen die Playlist-Aktionen 0x1 (ist) / 0x2000001
        // (ist nicht); 0x1000001 gehört zu Textfeldern und zeigte als "0x..".
        dialog.show();
        settle();
        shoot(&dialog, QStringLiteral("10-playlist-rules"));
        out << "\n\n########## Intelligente Playlist ##########\n";
        dump(&dialog, out, 0, QString{});
        // The dialog's own minimum, so a later layout change that widens it shows up
        // in the report instead of only in the PNG.
        out << "  minimum: " << dialog.minimumSizeHint().width() << "x"
            << dialog.minimumSizeHint().height() << "  actual: " << dialog.width() << "x"
            << dialog.height() << "\n";
    }
    // Model contents the widget dump cannot show: the loaded podcast catalogue proves
    // which data directory was really read.
    if (auto* tree = window.findChild<QTreeView*>(QStringLiteral("podcastPageTree"))) {
        if (auto* model = tree->model()) {
            out << "\n\n########## Podcast-Baum: " << model->rowCount()
                << " Sendungen ##########\n";
            for (int row = 0; row < model->rowCount() && row < 8; ++row) {
                const auto show = model->index(row, 0);
                out << "  " << show.data().toString() << "  |  "
                    << model->index(row, 1).data().toString() << "\n";
                // One expanded show: the episode rows and whatever hangs below them.
                if (row != 0) continue;
                tree->expand(show);
                model->fetchMore(show);
                for (int child = 0; child < model->rowCount(show); ++child) {
                    const auto episode = model->index(child, 0, show);
                    out << "    - " << episode.data().toString() << "  |  "
                        << model->index(child, 1, show).data().toString() << "\n";
                    if (model->canFetchMore(episode)) model->fetchMore(episode);
                    for (int detail = 0; detail < model->rowCount(episode); ++detail) {
                        const auto below = model->index(detail, 0, episode);
                        QString text = below.data().toString();
                        text.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
                        if (text.size() > 120) text = text.left(120) + QStringLiteral("...");
                        out << "        o below episode " << child << ": \u00ab" << text
                            << "\u00bb\n";
                    }
                }
            }
        }
    }
    // Include the per-device dialog before closing the report so its geometry
    // participates in both the written findings and the language layout gates.
    {
        SyncSettingsDialog dialog(DeviceSyncPolicy{}, QJsonArray{}, english, {}, &window);
        dialog.show(); settle();
        shoot(&dialog, QStringLiteral("12-sync-settings"));
        out << "\n\n########## sync-settings ##########\n";
        dump(&dialog, out, 0, QString{});
        dialog.hide();
    }
    // One compact list of everything the walk found: a reviewer reads this first,
    // the tree above is only needed to locate an entry.
    out << "\n\n########## Befunde (" << findings.size() << ") ##########\n";
    if (findings.isEmpty()) out << "keine\n";
    for (const auto& finding : findings) out << "  " << finding << "\n";
    out.flush();
    report.close();
    if (!quiet) std::cout << (out_dir + QStringLiteral("/ui-dump.txt")).toStdString() << "\n";
    for (const auto& finding : findings)
        std::cout << "  BEFUND " << finding.toStdString() << "\n";
    // The pieces that carry most of the layout risk, on their own.
    if (auto* sidebar = window.findChild<QWidget*>(QStringLiteral("sidebar")))
        shoot(sidebar, QStringLiteral("07-sidebar"));
    if (auto* table = window.findChild<QTableView*>(QStringLiteral("trackTable")))
        shoot(table, QStringLiteral("08-track-table"));
    if (auto* tree = window.findChild<QTreeView*>(QStringLiteral("sourceTree")))
        shoot(tree, QStringLiteral("09-source-tree"));
    if (check) {
        // A finding appears once per page because the walk repeats the panes, so the
        // gate counts the distinct ones.
        const auto distinct = static_cast<int>(QSet<QString>(findings.begin(), findings.end()).size());
        std::cout << "ui-shots --check (" << (english ? "en" : "de") << "): " << distinct
                  << " finding(s)\n";
        return distinct == 0 ? 0 : 3;
    }
    return 0;
}

