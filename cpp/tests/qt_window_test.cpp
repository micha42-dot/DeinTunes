// SPDX-License-Identifier: MIT
#include "design.hpp"
#include "podcast_row_delegate.hpp"

#include "window.hpp"
#include "album_fixture.hpp"
#include "host_index_fixture.hpp"
#include "itunes_fixture.hpp"
#include "itunes_library.hpp"
#include "playback_fixture.hpp"
#include "library_sync_exec.hpp"
#include "playlist_store.hpp"
#include "podcast_store.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <QAbstractItemModelTester>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QMimeData>
#include <QUrl>
#include <QDateTimeEdit>
#include <QDialogButtonBox>
#include <QTimeZone>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHeaderView>
#include <QIcon>
#include <QImage>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QProgressBar>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QPixmap>
#include <QRegion>
#include <QFileInfo>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QSortFilterProxyModel>
#include <QComboBox>
#include <QStringList>
#include <QListWidget>
#include <QPointer>
#include <QMap>
#include <QTableView>
#include <QTableWidget>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QSlider>
#include <QToolButton>
#include <QTreeView>
#include <algorithm>
#include <iostream>
#include <source_location>

using namespace deintunes::ipod;
using namespace deintunes::desktop;
using namespace deintunes::desktop::qt;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value) { for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (i * 8)); }
Bytes header(const char* magic, std::size_t size) { Bytes bytes(size); std::copy_n(magic, 4, bytes.begin()); put(bytes, 4, static_cast<std::uint32_t>(size)); return bytes; }
// `extra_playlists` adds user playlists beside the "Manual" one; a test that wants to
// see the device page's playlist list (playlistBrowser.py:1795-1815) needs more than a
// single list, while every other check keeps the one playlist it knows.
Bytes database(std::size_t count, const std::vector<std::string>& extra_playlists = {}) {
    auto root = header("mhbd", 244); put(root, 12, 1); put(root, 16, 79); put(root, 20, 6);
    // The authoring pipeline needs the database's secondary identity (the 64-bit
    // id at offset 36); a zero id aborts with "Missing database secondary identity"
    // (media_addition.cpp:240, transfer_controller_test.cpp:52).
    put(root, 36, 3000); put(root, 40, 0);
    auto tracks = header("mhlt", 12); put(tracks, 8, static_cast<std::uint32_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        RecordDocument row; row.header = header("mhit", 212);
        set_record_unsigned(row, "track_id", i + 1); set_record_unsigned(row, "db_track_id", 0xfedcba9800000000ULL + i);
        set_record_unsigned(row, "length", i == 3 ? 3661000 : (i + 1) * 1000); set_record_unsigned(row, "media_type", i == 1 || i == 2 ? 4 : 1);
        row.metadata = {write_mhod_text(1, "Track " + std::to_string(i + 1)), write_mhod_text(4, i == 1 ? "Stra\xc3\x9f" "e" : "Artist"), write_mhod_text(3, "Album"),
                        // A real Location: removals resolve and delete exactly this file.
                        write_mhod_text(2, ":iPod_Control:Music:F00:Track " + std::to_string(i + 1) + ".mp3")};
        const auto bytes = write_record(row); tracks.insert(tracks.end(), bytes.begin(), bytes.end());
    }
    auto track_ds = header("mhsd", 16); put(track_ds, 12, 1); track_ds.insert(track_ds.end(), tracks.begin(), tracks.end()); put(track_ds, 8, static_cast<std::uint32_t>(track_ds.size()));
    RecordDocument playlist; playlist.header = header("mhyp", 108); set_record_unsigned(playlist, "playlist_id", 900);
    playlist.metadata = {write_mhod_text(1, "Manual")};
    if (count >= 3) for (const auto id : {3U, 1U, 3U}) { PlaylistEntryValues entry; entry.track_id = id; entry.position = static_cast<std::uint32_t>(playlist.entries.size()); playlist.entries.push_back(read_record(write_playlist_entry(entry))); }
    std::vector<RecordDocument> user_lists;
    user_lists.push_back(playlist);
    for (std::size_t index = 0; index < extra_playlists.size(); ++index) {
        RecordDocument extra; extra.header = header("mhyp", 108);
        set_record_unsigned(extra, "playlist_id", static_cast<std::uint32_t>(901 + index));
        extra.metadata = {write_mhod_text(1, extra_playlists[index])};
        PlaylistEntryValues entry; entry.track_id = 1; entry.position = 0;
        extra.entries.push_back(read_record(write_playlist_entry(entry)));
        user_lists.push_back(std::move(extra));
    }
    // The removal and authoring pipelines need the master playlist of dataset 2;
    // it lists every track in order, like a real device. It stays untitled so the
    // sidebar exercises the generic device-name fallback.
    RecordDocument master; master.header = header("mhyp", 108); set_record_unsigned(master, "playlist_id", 1);
    set_record_unsigned(master, "master_flag", 1);
    for (std::size_t i = 0; i < count; ++i) {
        PlaylistEntryValues entry; entry.track_id = static_cast<std::uint32_t>(i + 1);
        entry.position = static_cast<std::uint32_t>(master.entries.size());
        master.entries.push_back(read_record(write_playlist_entry(entry)));
    }
    auto lists = header("mhlp", 12); put(lists, 8, static_cast<std::uint32_t>(1 + user_lists.size()));
    const auto append_record = [&lists](const RecordDocument& source) {
        const auto bytes = write_record(source);
        lists.insert(lists.end(), bytes.begin(), bytes.end());
    };
    append_record(master);
    for (const auto& user : user_lists) append_record(user);
    auto playlist_ds = header("mhsd", 16); put(playlist_ds, 12, 2); playlist_ds.insert(playlist_ds.end(), lists.begin(), lists.end()); put(playlist_ds, 8, static_cast<std::uint32_t>(playlist_ds.size()));
    // An empty album container: the authoring and removal paths require the
    // track, playlist and album lists to exist (device_write.hpp).
    auto albums = header("mhla", 12); put(albums, 8, 0);
    auto album_ds = header("mhsd", 16); put(album_ds, 12, 4); album_ds.insert(album_ds.end(), albums.begin(), albums.end()); put(album_ds, 8, static_cast<std::uint32_t>(album_ds.size()));
    // The authoring pipeline needs the podcast list (dataset 3), the artist list
    // (dataset 8) and the music category (dataset 5) besides tracks, playlists
    // and albums (transfer_controller_test.cpp:44-59, media_addition.cpp:268).
    // The auxiliary master (dataset 3) must list every track as well; the
    // authoring pipeline rejects a master that covers only a subset
    // (media_addition.cpp:421-431, "Unsupported auxiliary master subset").
    auto podcasts = header("mhlp", 12); put(podcasts, 8, 1);
    {
        RecordDocument master_podcast; master_podcast.header = header("mhyp", 108);
        set_record_unsigned(master_podcast, "playlist_id", 101);
        set_record_unsigned(master_podcast, "master_flag", 1);
        for (std::size_t i = 0; i < count; ++i) {
            PlaylistEntryValues entry; entry.track_id = static_cast<std::uint32_t>(i + 1);
            entry.position = static_cast<std::uint32_t>(master_podcast.entries.size());
            master_podcast.entries.push_back(read_record(write_playlist_entry(entry)));
        }
        const auto bytes = write_record(master_podcast);
        podcasts.insert(podcasts.end(), bytes.begin(), bytes.end());
    }
    auto podcast_ds = header("mhsd", 16); put(podcast_ds, 12, 3); podcast_ds.insert(podcast_ds.end(), podcasts.begin(), podcasts.end()); put(podcast_ds, 8, static_cast<std::uint32_t>(podcast_ds.size()));
    auto artists = header("mhli", 12); put(artists, 8, 0);
    auto artist_ds = header("mhsd", 16); put(artist_ds, 12, 8); artist_ds.insert(artist_ds.end(), artists.begin(), artists.end()); put(artist_ds, 8, static_cast<std::uint32_t>(artist_ds.size()));
    RecordDocument category; category.header = header("mhyp", 108);
    set_record_unsigned(category, "playlist_id", 500); set_record_unsigned(category, "master_flag", 1);
    set_record_unsigned(category, "mhsd5_type", 4);
    category.metadata = {write_mhod_text(1, "Music")};
    auto categories = header("mhlp", 12); put(categories, 8, 1);
    { const auto bytes = write_record(category); categories.insert(categories.end(), bytes.begin(), bytes.end()); }
    auto category_ds = header("mhsd", 16); put(category_ds, 12, 5); category_ds.insert(category_ds.end(), categories.begin(), categories.end()); put(category_ds, 8, static_cast<std::uint32_t>(category_ds.size()));
    root.insert(root.end(), track_ds.begin(), track_ds.end()); root.insert(root.end(), playlist_ds.begin(), playlist_ds.end()); root.insert(root.end(), album_ds.begin(), album_ds.end());
    root.insert(root.end(), podcast_ds.begin(), podcast_ds.end()); root.insert(root.end(), artist_ds.begin(), artist_ds.end()); root.insert(root.end(), category_ds.begin(), category_ds.end());
    put(root, 8, static_cast<std::uint32_t>(root.size())); return root;
}
void settle(Window& window, const std::source_location caller = std::source_location::current()) {
    QElapsedTimer timer; timer.start();
    do { QApplication::processEvents(QEventLoop::AllEvents, 20); QThread::msleep(1); } while (window.busy() && timer.elapsed() < 10000);
    if (window.busy())
        throw std::runtime_error("Qt viewer operation timed out at line " + std::to_string(caller.line()));
}
bool has_sidebar_focus_border(QPushButton* row) {
    const auto image = row->grab().toImage();
    return image.pixelColor(image.width() / 2, 0) == QColor(style::accent());
}
bool has_sidebar_dot(QPushButton* row) {
    const auto image = row->grab().toImage();
    return image.pixelColor(qRound(8 * image.devicePixelRatio()), image.height() / 2) == QColor(style::accent());
}
void checks() {
    QTemporaryDir temporary(QDir::tempPath() + "/deintunes-qt-test-XXXXXX"); temporary.setAutoRemove(false);
    require(temporary.isValid() && QFileInfo(temporary.path()).dir().absolutePath() == QDir::tempPath(), "Unexpected Qt test directory");
    // The settings page writes settings.json; keep it inside the temporary tree.
    qputenv("PODSYNC_NATIVE_DATA_DIR", temporary.path().toUtf8());
    const auto file = temporary.path() + "/iTunesDB";
    const auto bad = temporary.path() + "/bad.db";
    const auto host = temporary.path() + "/media-index.sqlite3";
    // The device's playlists of the last check live in their own iPod tree, so the fixture
    // every other check knows stays exactly as it was.
    const auto playlists_device = temporary.path() + "/ipod-playlists";
    struct Cleanup { QString directory; ~Cleanup() { QDir(directory).removeRecursively(); } } cleanup{temporary.path()};
    { QFile out(file); require(out.open(QIODevice::WriteOnly), "Cannot create Qt database fixture"); const auto bytes = database(5); require(out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()) == static_cast<qint64>(bytes.size()), "Qt fixture write failed"); }
    { QFile out(bad); require(out.open(QIODevice::WriteOnly) && out.write("bad", 3) == 3, "Cannot create malformed fixture"); }
    // A scanned music folder for the library sync preview: one audio file without
    // readable tags, so the preview must report it instead of inventing metadata.
    const auto music_folder = temporary.path() + "/music";
    require(QDir().mkpath(music_folder), "Cannot create the music folder");
    { QFile out(music_folder + "/untagged.mp3"); require(out.open(QIODevice::WriteOnly) && out.write("x", 1) == 1, "Cannot create the untagged file"); }
    // A file whose tag structure is broken must be reported, never guessed.
    { QFile out(music_folder + "/broken.mp3");
      require(out.open(QIODevice::WriteOnly) && out.write("ID3\x09\x00\x00\x00\x00\x00\x0a", 10) == 10,
              "Cannot create the broken tag file"); }
    { const auto settings_dir = temporary.path() + "/settings";
      require(QDir().mkpath(settings_dir), "Cannot create the settings folder");
      QFile out(settings_dir + "/settings.json");
      require(out.open(QIODevice::WriteOnly | QIODevice::Truncate), "Cannot create settings.json");
      QJsonObject entry; entry.insert("directory", music_folder); entry.insert("recurse", true);
      entry.insert("media_types", QJsonArray{"music"});
      QJsonObject document; document.insert("media_folders", QJsonArray{entry});
      const auto bytes = QJsonDocument(document).toJson();
      require(out.write(bytes) == bytes.size(), "Cannot write settings.json"); }
    Window window; window.show();
    // settings_schema.py:271-272: without a stored size the schema's 1280x720 applies.
    require(window.width() == 1280 && window.height() == 720,
            "The window does not open with the reference's default size");
    auto table = window.findChild<QTableView*>("trackTable"); auto tree = window.findChild<QTreeView*>("sourceTree"); auto search = window.findChild<QLineEdit*>("librarySearch");
    require(table && tree && search && table->model()->rowCount() == 0, "Viewer fabricated initial rows");
    // The reference shows the artwork as a column of the list (show_art_in_tracklist,
    // MBListView.py:634-649). The port's own cover pane beside the table is gone.
    require(window.findChild<QWidget*>("coverPane") == nullptr &&
                window.findChild<QLabel*>("coverPreview") == nullptr,
            "The invented cover pane is still there");
    require(table->iconSize() == QSize(24, 24), "The artwork column lost its thumbnail size");
    // Without an open PC library no library action can act; they are visibly greyed
    // instead of looking clickable.
    require(!window.findChild<QAction*>("libraryRescanAction")->isEnabled() &&
                !window.findChild<QAction*>("libraryEditTagsAction")->isEnabled() &&
                !window.findChild<QAction*>("libraryRemoveAction")->isEnabled() &&
                !window.findChild<QAction*>("transferToIpodAction")->isEnabled(),
            "A library action is clickable without a PC library");
    // ── "Auf diesem PC" without an index opens its page with an empty state ──
    // The categories are not dead ends: the page names what is missing and offers the
    // action that creates it ("Musikordner hinzufügen", files, a playlist).
    {
        auto* pc_music = window.findChild<QPushButton*>("libraryLocal0");
        auto* pc_playlists = window.findChild<QPushButton*>("libraryLocal6");
        require(pc_music && pc_playlists && pc_music->isEnabled() && pc_playlists->isEnabled(),
                "The PC rows do not work without a library index");
        window.activateWindow();
        require(QTest::qWaitForWindowActive(&window), "The navigation window did not become active");
        QTest::mouseClick(pc_music, Qt::LeftButton); settle(window);
        require(window.currentPage() == kPageLibrary &&
                    window.findChild<QWidget*>("libraryEmpty")->isVisible() &&
                    !window.findChild<QWidget*>("libraryTrackList")->isVisible(),
                "An empty PC category shows no empty state");
        require(window.findChild<QPushButton*>("libraryEmptyMusicFolder")->isVisible() &&
                    window.findChild<QPushButton*>("libraryEmptyAddFiles")->isVisible() &&
                    window.findChild<QPushButton*>("libraryEmptyAddFolder")->isVisible(),
                "The empty music category does not offer adding media");
        require(window.findChild<QLabel*>("libraryEmptyTitle")->text().contains(
                    "musi", Qt::CaseInsensitive),
                "The empty state does not name the category");
        window.findChild<QAction*>("viewLocal2")->trigger(); settle(window);
        require(!pc_music->isChecked() && !has_sidebar_focus_border(pc_music),
                "The old PC category kept its mouse focus outline after changing views");
        QTest::mouseClick(pc_playlists, Qt::LeftButton); settle(window);
        require(window.findChild<QPushButton*>("libraryEmptyNewPlaylist")->isVisible() &&
                    window.findChild<QPushButton*>("libraryEmptyNewSmart")->isVisible(),
                "The empty playlists category does not offer creating a playlist");
        window.setPage(kPageDevice);
    }
    // ── PC podcasts need no device (podcasts/local_store.py) ────────────────
    // The reference keeps host subscriptions under <data>/library/podcasts and can
    // subscribe without an iPod; the port offered the catalogue only for a device.
    require(window.findChild<QAction*>("podcastSubscribeAction") != nullptr &&
                window.findChild<QAction*>("podcastSubscribeAction")->isEnabled() &&
                window.findChild<QPushButton*>("podcastSubscribe")->isEnabled() &&
                window.findChild<QPushButton*>("podcastPageSubscribe")->isEnabled(),
            "Subscribing to a podcast still needs an open device");
    require(window.findChild<QLabel*>("podcastPageHint") != nullptr &&
                window.findChild<QLabel*>("podcastPageHint")->text().contains("PC"),
            "The podcast page does not name the PC catalogue");
    // The page carries the status the dock used to show; without subscriptions it
    // reports that instead of staying silent.
    require(window.findChild<QLabel*>("podcastPageStatus") != nullptr &&
                !window.findChild<QLabel*>("podcastPageStatus")->text().isEmpty(),
            "The podcast page does not report the catalogue state");
    // A page without subscriptions offers to add one instead of showing an empty
    // tree: the feed address and the import of a subscription file (OPML or the XML
    // export of an iTunes library).
    window.setPage(kPagePodcasts);
    require(window.findChild<QWidget*>("podcastEmpty")->isVisible() &&
                window.findChild<QPushButton*>("podcastPageSubscribe")->isVisible() &&
                window.findChild<QPushButton*>("podcastEmptyRestore")->isVisible() &&
                !window.findChild<QTreeView*>("podcastPageTree")->isVisible(),
            "The empty podcast page does not offer adding a subscription");
    window.setPage(kPageDevice);
    require(window.findChild<QDockWidget*>("podcastDock") == nullptr &&
                !window.findChild<QWidget*>("podcastDataHost")->isVisible(),
            "The device podcast pane is shown without a device");
    // podcastTree.py:81 gives the podcast tree 32 px artwork, the show list of the browser
    // 36 px (podcastBrowser.py:1837). Without the size the style kept the icon's own
    // 64 px, taller than the 40 px show row, and the cover looked bitten off at its top
    // and bottom edge.
    require(window.findChild<QTreeView*>("podcastPageTree")->iconSize() == QSize(32, 32),
            "The podcast tree lost its 32 px artwork");
    require(window.findChild<QListWidget*>("libraryPodcastShows")->iconSize() == QSize(36, 36),
            "The subscription list lost the size of its cover");
    // Keep two pixels above and below each thumbnail in the compact list.
    const bool artwork_column = table->model()->columnCount() > 0 &&
                                table->model()->headerData(0, Qt::Horizontal).toString().isEmpty();
    require(table->verticalHeader()->defaultSectionSize() == (artwork_column ? table->iconSize().height() + 4 : 23),
            "The row height does not follow the artwork column");
    // ── the artwork of a podcast row ────────────────────────────────────────
    // A cover is drawn once, at the row's own size: the reference clears it from the
    // style option first (podcastShowDelegate.py:34-38), which the port did not, so the
    // style painted it again a few pixels off.
    {
        QImage art(64, 64, QImage::Format_RGB32);
        art.fill(QColor(220, 30, 30));
        const auto cover = style::cover_icon(QPixmap::fromImage(art));
        QStandardItemModel model;
        for (const bool with_notes : {false, true}) {
            auto* item = new QStandardItem(with_notes ? QStringLiteral("Episode")
                                                      : QStringLiteral("Show"));
            item->setData(QVariant::fromValue(cover), Qt::DecorationRole);
            if (with_notes)
                item->setData(QStringLiteral("Notes of the episode"),
                              PodcastRowDelegate::DescriptionRole);
            model.appendRow(item);
        }
        QTreeView view;
        view.setItemDelegate(new PodcastRowDelegate(&view));
        view.setIconSize(QSize(32, 32));
        view.setModel(&model);
        view.resize(360, 200);
        view.show();
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        const auto cover_box = [&view, &model](int row) {
            const auto rect = view.visualRect(model.index(row, 0));
            QImage shot(rect.size(), QImage::Format_ARGB32);
            shot.fill(Qt::transparent);
            view.viewport()->render(&shot, QPoint(), QRegion(rect));
            QRect box;
            for (int y = 0; y < shot.height(); ++y)
                for (int x = 0; x < shot.width(); ++x) {
                    const auto colour = QColor::fromRgba(shot.pixel(x, y));
                    if (colour.red() < 170 || colour.green() > 90 || colour.blue() > 90) continue;
                    box = box.isNull() ? QRect(x, y, 1, 1)
                                       : box.united(QRect(x, y, 1, 1));
                }
            return box;
        };
        for (const int row : {0, 1}) {
            const auto box = cover_box(row);
            require(box.width() >= 30 && box.width() <= 33,
                    "The podcast row paints its cover in the wrong width");
            require(box.height() >= 30 && box.height() <= 33,
                    "The podcast row cuts its cover at the top or bottom edge");
        }
        // Row 0 is the plain show row (the style draws its cover), row 1 the two-line
        // episode row that paints it itself, from the row's 6 px margin. A copy painted
        // by the style would show up left of that margin (podcastShowDelegate.py:34-38).
        require(cover_box(1).left() == 6, "The podcast row paints its cover twice");
    }
    // ── the description row below an episode ────────────────────────────────
    // podcastTree.py:15-57: the reference's box fits its wrapped notes between 48 px and
    // 220 px and scrolls the rest. The port's painted row keeps that band and grows past it
    // only for an explicit "mehr", so long notes are never cut without a way to read them.
    {
        QString notes;
        for (int line = 0; line < 120; ++line)
            notes += QStringLiteral("Zeile %1 mit etwas Text. ").arg(line);
        QStandardItemModel model;
        auto* episode = new QStandardItem(QStringLiteral("Episode"));
        episode->setData(QStringLiteral("Kurze Inhaltsangabe"),
                         PodcastRowDelegate::DescriptionRole);
        auto* detail = new QStandardItem(notes);
        detail->setData(true, PodcastRowDelegate::DetailRole);
        episode->appendRow(detail);
        model.appendRow(episode);
        QTreeView view;
        view.setItemDelegate(new PodcastRowDelegate(&view));
        view.setModel(&model);
        view.resize(600, 600);
        view.show();
        view.expandAll();
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        const auto detail_index = model.index(0, 0, model.index(0, 0));
        const auto boxed = view.visualRect(detail_index).height();
        require(boxed == 220, "The description row lost the reference's 220 px box");
        detail->setData(true, PodcastRowDelegate::ExpandedRole);
        view.doItemsLayout();
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        require(view.visualRect(detail_index).height() > 220,
                "The expanded description row does not show the rest of the notes");
    }
    QAbstractItemModelTester trackTester(table->model(), QAbstractItemModelTester::FailureReportingMode::Fatal);
    QAbstractItemModelTester sourceTester(tree->model(), QAbstractItemModelTester::FailureReportingMode::Fatal);
    int heartbeats = 0; QTimer heartbeat; heartbeat.setInterval(1); QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++heartbeats; }); heartbeat.start();
    window.openDatabase(file); settle(window);
    require(window.lastError().isEmpty() && table->model()->rowCount() == 5 && heartbeats > 0, "Viewer did not load real rows asynchronously");
    auto eject_action = window.findChild<QAction*>("ejectDevice");
    auto remove_action = window.findChild<QAction*>("removeTrack");
    auto edit_track_action = window.findChild<QAction*>("editTrackInfo");
    require(eject_action && remove_action && edit_track_action && !eject_action->isEnabled() &&
                !remove_action->isEnabled() && !edit_track_action->isEnabled(),
            "A loose database offered device actions");
    require(window.findChild<QAction*>("deviceIntegrity") &&
                !window.findChild<QAction*>("deviceIntegrity")->isEnabled(),
            "A loose database offered the device integrity check");
    require(window.findChild<QAction*>("protectITunes") &&
                !window.findChild<QAction*>("protectITunes")->isEnabled(),
            "A loose database offered iTunes protection");
    require(window.findChild<QAction*>("deviceInfo") && !window.findChild<QAction*>("deviceInfo")->isEnabled(),
            "A loose database offered device information");
    require(window.findChild<QLabel*>("viewTitle")->text() == "Alle Titel", "Viewer repeats the filename instead of naming its view");
    // The artwork column comes first (`show_art_in_tracklist`), so the title is column 1.
    const int title_column =
        table->model()->headerData(0, Qt::Horizontal).toString().isEmpty() ? 1 : 0;
    require(table->model()->data(table->model()->index(0, title_column)).toString() == "Track 1",
            "Visible title incorrect");
    // MBListView.py:563-587: the music column set, in the template's order; the empty
    // header in front is the artwork column (`show_art_in_tracklist` defaults to on).
    QStringList music_headers;
    for (int column = 0; column < table->model()->columnCount(); ++column)
        music_headers << table->model()->headerData(column, Qt::Horizontal).toString();
    require(music_headers ==
                QStringList({"", "Titel", "Interpret", "Album", "Genre", "Jahr", "Dauer", "Hinzugefügt"}),
            "The music columns do not follow the template");
    require(table->columnWidth(0) == 44, "The artwork column does not keep its 44px width");
    require(table->model()->index(3, music_headers.indexOf("Dauer")).data().toString() == "1:01:01",
            "Long duration is not formatted as hours");
    const auto root = tree->model()->index(0, 0);
    tree->setCurrentIndex(tree->model()->index(1, 0, root)); settle(window);
    require(table->model()->rowCount() == 2, "Podcast category filter failed");
    // MBListView.py:577-581: the podcast column set (release date instead of genre/year).
    QStringList podcast_headers;
    for (int column = 0; column < table->model()->columnCount(); ++column)
        podcast_headers << table->model()->headerData(column, Qt::Horizontal).toString();
    require(podcast_headers == QStringList({"", "Titel", "Interpret", "Album", "Dauer", "Veröffentlicht", "Hinzugefügt"}),
            "The podcast columns do not follow the template");
    require(window.findChild<QLabel*>("viewTitle")->text() == "Podcasts", "View heading is out of sync with the filter");
    tree->setCurrentIndex(tree->model()->index(0, 0, tree->model()->index(6, 0, root))); settle(window);
    // MBListView.py: playlist columns start with the play position, then the title.
    QStringList playlist_headers;
    for (int column = 0; column < table->model()->columnCount(); ++column)
        playlist_headers << table->model()->headerData(column, Qt::Horizontal).toString();
    require(playlist_headers.value(0) == "" && playlist_headers.value(1) == "#" &&
                playlist_headers.value(2) == "Titel",
            "The playlist columns do not follow the template");
    require(table->model()->rowCount() == 3 &&
                table->model()->index(0, playlist_headers.indexOf("Titel")).data().toString() == "Track 3",
            "Manual playlist order was lost");
    window.setEnglish(true);
    require(table->model()->headerData(playlist_headers.indexOf("Titel"), Qt::Horizontal).toString() == "Title" &&
            table->model()->rowCount() == 3 && window.windowTitle().startsWith(QFileInfo(file).fileName() + QStringLiteral(" — DeinTunes")),
            "Language switch changed the open database, data or column language");
    window.openDatabase(bad); settle(window); require(!window.lastError().isEmpty() && table->model()->rowCount() == 3, "Failed open discarded previous view");
    search->setText("STRASSE"); QElapsedTimer wait; wait.start();
    while (wait.elapsed() < 230) { QApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(1); } settle(window);
    require(table->model()->rowCount() == 0, "Playlist search returned an absent item");
    window.openDatabase(file); window.findChild<QAction*>("theme2")->trigger(); settle(window);
    require(table->model()->rowCount() == 5, "Theme change or new open damaged data");
    search->setText("STRASSE"); wait.restart(); while (wait.elapsed() < 230) { QApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(1); } settle(window);
    require(table->model()->rowCount() == 1 && window.trackModel()->track(0)->id == 2, "Cached Unicode search failed");
    window.openDatabase(bad); window.openDatabase(file); settle(window); require(window.lastError().isEmpty() && table->model()->rowCount() == 5, "Stale open changed latest view");
    // The guard is about per-row widgets: the shell builds a fixed number of
    // widgets, and 4096 tracks must not add any. So the count is taken right
    // before and after the large fixture is opened.
    const auto widgets_small = window.findChildren<QWidget*>().size();
    { QFile out(file); require(out.open(QIODevice::WriteOnly | QIODevice::Truncate), "Cannot expand fixture"); const auto bytes = database(4096); require(out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()) == static_cast<qint64>(bytes.size()), "Large fixture write failed"); }
    window.openDatabase(file); settle(window);
    const auto widget_count = window.findChildren<QWidget*>().size();
    require(table->model()->rowCount() == 4096 && widget_count == widgets_small,
            "Table is not virtual or was truncated to one page");
    require(window.trackModel()->track(4095), "End of virtual table is unavailable");
    // ── shell of DESKTOP-PLAN.md §2a: sidebar left, pages right ────────────
    auto sidebar = window.sidebar();
    auto stack = window.findChild<QStackedWidget*>(QStringLiteral("centralStack"));
    require(sidebar && stack, "The window is missing the sidebar or the page stack");
    require(window.pageCount() == 6 && stack->count() == 6, "The page stack does not carry the six pages");
    const char* page_names[] = {"pageDevice", "pageLibrary", "pagePodcasts", "pageSync", "pagePhotos", "pageSettings"};
    for (int index = 0; index < 6; ++index) {
        auto* page = window.findChild<QWidget*>(QString::fromLatin1(page_names[index]));
        require(page && stack->indexOf(page) == index, "A reference page is missing or out of order");
        require(page->property("available").toBool(),
                "A reference page does not report itself available");
    }
    require(window.findChild<QPushButton*>("librarySyncReview"),
            "The library sync preview is missing");
    require(window.currentPage() == kPageDevice, "The window does not start on the device page");
    require(sidebar->selectedCategory() == kSidebarDeviceCategory,
            "The window starts with a category selected");
    // The reference has no photo row (photos come from the View menu); its seven
    // device rows are locked without an iPod (library_navigation.py:17-20).
    require(!sidebar->categoryButton(kSidebarMusicCategory)->isEnabled() &&
                !sidebar->categoryButton(kSidebarPlaylistCategory)->isEnabled(),
            "The device categories are offered without a device");
    window.findChild<QPushButton*>("sidebarCategory0")->click(); settle(window);
    require(window.currentPage() == kPageDevice,
            "A locked device category changed the page");
    window.setPage(kPageLibrary);
    require(window.findChild<QLabel*>("libraryPageTitle")->text() == "Playlists",
            qPrintable(QStringLiteral("Library page title is '%1' instead of the expected active category")
                .arg(window.findChild<QLabel*>("libraryPageTitle")->text())));
    // The right sidebar's rows belong to the mounted iPod, so "Podcasts" is greyed
    // without one; the PC's subscriptions are the left pane's row (podsyncHeader.py:70).
    require(!window.findChild<QPushButton*>("sidebarCategory1")->isEnabled(),
            "The iPod's podcast row is offered without a device");
    window.findChild<QPushButton*>("libraryLocal1")->click(); settle(window);
    require(window.currentPage() == kPagePodcasts,
            "The PC podcast row did not open the podcast page");
    require(window.findChild<QLabel*>("podcastPageTitle")->text() == "Podcasts",
            "The podcast page is not labelled in the active language");
    // The feed poll sits directly under the subscription list of the left pane - that is
    // where the feeds it refreshes are listed. It keeps its own row, so the button stays at
    // its natural width and centred, where a bare widget stretched over the whole pane.
    {
        auto* refresh = window.findChild<QPushButton*>("podcastPageRefresh");
        auto* subscription_list = window.findChild<QListWidget*>("libraryPodcastShows");
        auto* poll_row = window.findChild<QWidget*>("feedPollRow");
        require(refresh && subscription_list && poll_row && refresh->parentWidget() == poll_row &&
                    poll_row->parentWidget() == subscription_list->parentWidget() &&
                    poll_row->y() > subscription_list->y() + subscription_list->height() - 1,
                qPrintable(QStringLiteral("The feed poll does not sit under the subscription "
                                          "list (button y %1 in %2 visible %3, list y %4 h %5)")
                               .arg(refresh ? refresh->y() : -1)
                               .arg(refresh && refresh->parentWidget()
                                        ? refresh->parentWidget()->objectName()
                                        : QStringLiteral("<none>"))
                               .arg(refresh ? (refresh->isVisible() ? 1 : 0) : -1)
                               .arg(subscription_list ? subscription_list->y() : -1)
                               .arg(subscription_list ? subscription_list->height() : -1)));
        // Centred and not stretched: the row spans the pane, the button keeps its width.
        const int offset = refresh->x() + refresh->width() / 2 - poll_row->width() / 2;
        require(poll_row->width() > refresh->width() + 20 && offset >= -2 && offset <= 2,
                qPrintable(QStringLiteral("The feed poll is not centred in its row (button "
                                          "%1..%2, row %3)")
                               .arg(refresh->x())
                               .arg(refresh->x() + refresh->width())
                               .arg(poll_row->width())));
        // Long show titles must not push the episode count out of the 248 px pane: the rows
        // fit the viewport and elide instead of growing a horizontal scrollbar.
        require(subscription_list->horizontalScrollBarPolicy() == Qt::ScrollBarAlwaysOff &&
                    subscription_list->horizontalScrollBar()->maximum() == 0,
                qPrintable(QStringLiteral("The subscription list scrolls sideways (%1 px)")
                               .arg(subscription_list->horizontalScrollBar()->maximum())));
        for (int row = 0; row < subscription_list->count(); ++row) {
            const auto rect = subscription_list->visualItemRect(subscription_list->item(row));
            require(rect.width() <= subscription_list->viewport()->width(),
                    qPrintable(QStringLiteral("Subscription row %1 is %2 px wide in a %3 px pane")
                                   .arg(row)
                                   .arg(rect.width())
                                   .arg(subscription_list->viewport()->width())));
        }
    }
    // The list has to fill the content area. A trailing stretch used to share the
    // remaining height with the tree, so the episodes ended in the middle of the page
    // while the lower half stayed empty.
    window.setPage(99);
    require(window.currentPage() == 5, "An out-of-range page was not clamped");
    window.setPage(-4);
    require(window.currentPage() == 0, "A negative page was not clamped");
    // Page and category survive a rebuild (app.py:1212-1217).
    window.findChild<QPushButton*>("libraryLocal1")->click(); settle(window);
    window.setPage(kPageSync);
    window.setEnglish(false);
    require(window.currentPage() == kPageSync, "A language switch dropped the page");
    require(window.findChild<QLabel*>("syncPageTitle")->text() == QStringLiteral("Sync"),
            "The sync page title is missing after switching language");
    // The photo page names what it really offers (import is ported, albums are not).
    require(window.findChild<QLabel*>("photoPageNote")->text().contains("Fotos hinzufügen") &&
                !window.findChild<QLabel*>("photoPageNote")->text().contains("Foto-Schreibweg"),
            "The photo page still claims the whole writer is missing");
    window.openDatabase(file); settle(window);
    // Opening a database rebuilds the window: the page in front survives (the device
    // category is checked in the device block below, where a row can be clicked).
    require(window.currentPage() == kPageSync, "A rescan dropped the page");
    // The pane's back entry returns to the "Auf diesem PC" categories for the rest of
    // the walk.
    window.findChild<QPushButton*>("libraryPodcastBack")->click(); settle(window);
    window.setEnglish(true);
    window.setPage(kPageDevice);
    require(window.findChild<QLabel*>("sidebarDeviceName")->text() == "iPod",
            "The sidebar does not provide a generic name for the opened device library");
    // "Auf diesem PC -> Podcasts" is the one PC row that needs no index: the host
    // subscriptions are the PC's own file (localCategoryReady). Every other row opens
    // the library page as well; its empty state offers the action that creates the
    // category (checked at the start of this test).
    auto* pc_podcasts = window.findChild<QPushButton*>("libraryLocal1");
    auto* pc_music = window.findChild<QPushButton*>("libraryLocal0");
    require(pc_podcasts && pc_music && pc_podcasts->isEnabled() && pc_music->isEnabled(),
            "The PC rows do not work without a library index");
    pc_music->click(); settle(window);
    require(window.currentPage() == kPageLibrary,
            "The PC music row did not open the library page");
    require(window.findChild<QWidget*>("libraryEmpty")->isVisible() &&
                !window.findChild<QWidget*>("libraryTrackList")->isVisible(),
            "A PC category without a PC index displays the iPod's rows under a new heading");
    require(!window.findChild<QAction*>("deleteSelection")->isEnabled(),
            "An empty PC page offers deleting a hidden device selection");
    pc_podcasts->click(); settle(window);
    require(window.currentPage() == kPagePodcasts,
            "The PC podcast row did not open the podcast page");
    auto* home = window.findChild<QPushButton*>("headerBrand");
    require(home && !home->icon().isNull(), "The home button has no music note");
    QTest::keyClick(home, Qt::Key_Space); settle(window);
    require(window.currentPage() == kPageLibrary && pc_music->isChecked(),
            "The DeinTunes button did not return to PC music");
    // The device categories belong to the right sidebar.
    require(window.findChild<QPushButton*>("libraryDevice0") == nullptr,
            "The left pane still repeats the device categories");
    // The pane row changes only the page; the reference's device root is "no category"
    // plus the device page, which is what the rest of the test expects here.
    sidebar->clearCategory();
    window.setPage(kPageDevice);
    require(window.currentPage() == kPageDevice && sidebar->selectedCategory() == kSidebarDeviceCategory,
            "The device root did not return to the device page");
    host_fixture::write(host);
    auto pc_tree = window.findChild<QTreeView*>("pcSourceTree"); require(pc_tree, "PC source tree is missing");
    QAbstractItemModelTester pcTester(pc_tree->model(), QAbstractItemModelTester::FailureReportingMode::Fatal);
    window.openHostIndex(host); settle(window);
    require(window.lastError().isEmpty() && table->model()->rowCount() == 1 && window.trackModel()->track(0)->title == "PC Track 1", "PC view did not start with music titles from its completed scan");
    // Repeated PC navigation must switch the visible page and its real rows,
    // including when Podcasts is picked while the previous query is pending.
    {
        auto* movie = window.findChild<QPushButton*>("libraryLocal4");
        auto* podcasts = window.findChild<QPushButton*>("libraryLocal1");
        auto* music = window.findChild<QPushButton*>("libraryLocal0");
        auto* audiobook = window.findChild<QPushButton*>("libraryLocal2");
        auto* back = window.findChild<QPushButton*>("libraryPodcastBack");
        for (int repeat = 0; repeat < 12; ++repeat) {
            movie->click();
            podcasts->click(); // intentionally do not wait for the movie query
            settle(window);
            require(window.currentPage() == kPagePodcasts &&
                        window.findChild<QWidget*>("pagePodcasts")->isVisible(),
                    "A pending PC category query replaced the chosen podcast page");
            back->click(); settle(window);
            music->click(); settle(window);
            require(window.currentPage() == kPageLibrary &&
                        window.findChild<QWidget*>("libraryTrackList")->isVisible() &&
                        window.trackModel()->rowCount() == 1 &&
                        window.trackModel()->track(0)->title == "PC Track 1",
                    "Repeated PC navigation changed the music label without restoring its rows");
            QTest::mouseClick(audiobook, Qt::LeftButton); settle(window);
            require(window.trackModel()->rowCount() == 1 &&
                        window.trackModel()->track(0)->title == "PC Track 3",
                    "Repeated PC navigation retained another category's rows");
        }
        QTest::mouseClick(music, Qt::LeftButton); settle(window);
        require(music->isChecked() && !audiobook->isChecked() && !has_sidebar_focus_border(audiobook) &&
                !has_sidebar_focus_border(podcasts), "A PC category kept an outline after clicking another category");
        // The shared track model must switch back from device data even when
        // its hidden PC tree already remembers this exact category.
        for (int repeat = 0; repeat < 3; ++repeat) {
            window.openDatabase(file); settle(window);
            music->click(); settle(window);
            require(window.currentPage() == kPageLibrary && window.trackModel()->rowCount() == 1 &&
                        window.trackModel()->track(0)->title == "PC Track 1",
                    "The PC category changed its heading but retained the active device source");
            require(music->isChecked(), "The active PC category is not marked");
            for (int category = 0; category < 7; ++category)
                require(!window.findChild<QPushButton*>(QStringLiteral("sidebarCategory%1").arg(category))->isChecked(),
                        "A PC page simultaneously highlights an inactive iPod category");
        }
    }
    // The opened PC collection is remembered so the next start does not ask for it
    // (infrastructure/local_index.py:69-74).
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "The settings file vanished");
        const auto document = QJsonDocument::fromJson(stored.readAll()).object();
        require(!document.value("podsync_host_collection").toString().isEmpty(),
                "The open PC collection was not remembered");
    }
    // Reading a music folder must not replace a chosen PC podcast catalogue: the
    // browser stays on the source the user opened (the reference keeps one browser).
    window.findChild<QPushButton*>("libraryLocal1")->click(); settle(window);
    require(window.findChild<QLabel*>("podcastPageHint")->text().contains("PC"),
            "The PC podcast row did not open the PC catalogue");
    window.openHostIndex(host); settle(window);
    require(window.findChild<QLabel*>("podcastPageHint")->text().contains("PC"),
            "Reading a music folder dropped the PC catalogue");
    window.setPage(kPageLibrary);
    settle(window);
    // ── "Neu > Playlist…" appears in the page's navigation (localPlaylists.py:165) ──
    // The command used to write the store and stop: no list showed the result, so it
    // looked as if creating a playlist was missing. The navigation list now carries the
    // stored playlists, and a pick filters the list to its members.
    {
        PlaylistStore store;
        std::string error;
        const auto open_error = std::string("The playlist store could not be opened: ") + error;
        require(store.open(error), open_error.c_str());
        const auto missing = (std::filesystem::path(temporary.path().toStdString()) /
                              "nicht-vorhanden.mp3")
                                 .generic_string();
        const auto json = std::string("{\"Title\":\"Testliste\",\"local_paths\":[\"") + missing +
                          "\"],\"sort_order\":1}";
        const auto save_error = std::string("The test playlist was not stored: ") + error;
        require(store.save(json, error) > 0, save_error.c_str());
    }
    window.openHostIndex(host);
    settle(window);
    auto* playlist_list = window.findChild<QListWidget*>(QStringLiteral("libraryPlaylists"));
    require(playlist_list && !playlist_list->isVisible(),
            "Stored playlists squeeze the Music title view into an extra navigation column");
    window.findChild<QPushButton*>(QStringLiteral("libraryLocal6"))->click();
    settle(window);
    require(playlist_list != nullptr && playlist_list->isVisible() && playlist_list->count() == 1,
            "A created playlist does not appear in the navigation list");
    require(playlist_list->item(0)->toolTip().startsWith(QStringLiteral("Playlist")),
            "The playlist row does not name its kind");
    playlist_list->setCurrentRow(0);
    settle(window);
    // The filtered list is the library page's own view (its proxy); the device table
    // shares the unfiltered model and stays out of this check.
    auto* library_view = window.findChild<QTableView*>(QStringLiteral("libraryTable"));
    require(library_view != nullptr && library_view->model()->rowCount() == 0,
            "Picking a playlist did not filter the list to its members");
    require(playlist_list->isVisible() && window.findChild<QPushButton*>("libraryPlaylistsNew")->isVisible(),
            "An empty playlist hides the navigator and prevents switching or creating playlists");
    playlist_list->setCurrentRow(-1);
    settle(window);
    require(library_view->model()->rowCount() == 3,
            "Clearing the playlist pick did not restore all media candidates");
    {
        PlaylistStore store; std::string error;
        require(store.open(error), "Cannot reopen the isolated playlist store");
        for (const int kind : {2, 4}) {
            QJsonObject payload{{"Title", QStringLiteral("Smart kind %1").arg(kind)},
                {"smart_playlist_data", QJsonObject{{"check_rules", true}, {"live_update", true}}},
                {"smart_playlist_rules", QJsonObject{{"conjunction", "AND"}, {"rules", QJsonArray{
                    QJsonObject{{"field_id", 0x3c}, {"action_id", 1}, {"from_value", kind}, {"to_value", kind}}}}}},
                // Deliberately stale stored membership must never be displayed.
                {"local_paths", QJsonArray{QStringLiteral("C:/stale/music.mp3")}}};
            require(store.save(QJsonDocument(payload).toJson(QJsonDocument::Compact).toStdString(), error) > 0,
                "Cannot store Smart Playlist UI regression");
        }
    }
    window.openHostIndex(host); settle(window);
    window.findChild<QPushButton*>("libraryLocal6")->click(); settle(window);
    auto* playlist_search = window.findChild<QLineEdit*>("libraryFilter");
    for (int repeat = 0; repeat < 3; ++repeat) {
        for (int row = 0; row < playlist_list->count(); ++row) {
            const auto title = playlist_list->item(row)->text();
            if (!title.startsWith("Smart kind")) continue;
            playlist_list->setCurrentRow(row); settle(window);
            require(library_view->model()->rowCount() == (title.endsWith('4') ? 1 : 0),
                "A Smart Playlist shows Music, stale membership, or all rows instead of its actual matches");
            if (title.endsWith('4')) require(library_view->model()->index(0, window.trackModel()->columnOf(TrackModel::Column::title)).data().toString() == "PC Track 2",
                "A Podcast smart playlist did not display the actual Podcast row");
            if (repeat == 0 && title.endsWith('4')) {
                playlist_search->setText("PC Track 1");
                auto* clear = window.findChild<QPushButton*>("libraryClearSearch");
                require(library_view->model()->rowCount() == 0 && clear->isVisible() && playlist_list->isVisible(),
                        "A title outside the smart playlist matched or hid its navigator");
                clear->click();
                require(playlist_list->currentRow() == row && library_view->model()->rowCount() == 1,
                        "Clearing a title search discarded smart playlist membership");
            }
        }
    }
    {
        PlaylistStore store;
        std::string error;
        if (store.open(error))
            for (const auto& playlist : store.all()) store.remove(playlist.id, error);
    }
    window.openHostIndex(host);
    settle(window);
    // ── a category without titles is not a dead end (empty state) ──────────
    // The fixture's snapshot carries music, a podcast and an audiobook; "Videos" has
    // no title, so it is the empty category this check needs.
    window.setPage(kPageLibrary);
    window.findChild<QPushButton*>("libraryLocal5")->click(); settle(window);
    {
        auto* empty = window.findChild<QWidget*>("libraryEmpty");
        auto* split = window.findChild<QWidget*>("libraryTrackList");
        auto* empty_title = window.findChild<QLabel*>("libraryEmptyTitle");
        auto* video_row = window.findChild<QPushButton*>("libraryLocal5");
        const auto detail =
            QStringLiteral("page %1, rows %2, videoRow %3, empty %4, emptyVisible %5, "
                           "splitVisible %6, title %7")
                .arg(window.currentPage())
                .arg(library_view->model()->rowCount())
                .arg(video_row && video_row->isEnabled() ? 1 : 0)
                .arg(empty ? QStringLiteral("found") : QStringLiteral("missing"))
                .arg(empty && empty->isVisible() ? 1 : 0)
                .arg(split && split->isVisible() ? 1 : 0)
                .arg(empty_title ? empty_title->text() : QStringLiteral("<none>"))
                .toStdString();
        require(window.currentPage() == kPageLibrary && empty && empty->isVisible() && split &&
                    !split->isVisible(),
                detail.c_str());
    }
    require(window.findChild<QPushButton*>("libraryEmptyAddFiles")->isVisible() &&
                window.findChild<QPushButton*>("libraryEmptyAddFolder")->isVisible() &&
                !window.findChild<QPushButton*>("libraryEmptyMusicFolder")->isVisible(),
            "The empty video category does not offer adding files");
    require(window.findChild<QLabel*>("libraryEmptyTitle")->text().contains("Videos"),
            "The empty state does not name the video category");
    window.findChild<QPushButton*>("libraryLocal0")->click(); settle(window);
    require(!window.findChild<QWidget*>("libraryEmpty")->isVisible() &&
                window.findChild<QWidget*>("libraryTrackList")->isVisible(),
            "The empty state stayed over the filled music category");
    // ── "Auf diesem PC → Podcasts" swaps the pane for the show list ─────────
    // Reference: the show list replaces the categories, "↩ Übersicht" returns, and the
    // page offers "Podcastreihen" / "Neueste Podcasts" with the range box beside them.
    window.findChild<QPushButton*>("libraryLocal1")->click(); settle(window);
    auto* pane_stack = window.findChild<QStackedWidget*>("libraryPaneStack");
    auto* pane_back = window.findChild<QPushButton*>("libraryPodcastBack");
    auto* pane_shows = window.findChild<QListWidget*>("libraryPodcastShows");
    require(pane_stack && pane_back && pane_shows && window.currentPage() == kPagePodcasts &&
                pane_stack->currentIndex() == 1 && pane_back->isVisible(),
            "The Podcasts row did not turn the pane into the subscription list");
    require(window.findChild<QLabel*>("locationBar") == nullptr,
            "The redundant breadcrumb bar is still part of the content pane");
    auto* mode_shows = window.findChild<QPushButton*>("podcastModeShows");
    auto* mode_latest = window.findChild<QPushButton*>("podcastModeLatest");
    auto* latest_range = window.findChild<QComboBox*>("podcastLatestRange");
    require(mode_shows && mode_latest && latest_range && mode_shows->isChecked() &&
                latest_range->isHidden(),
            "The podcast page lacks the mode buttons or shows the range box in series mode");
    mode_latest->click(); settle(window);
    require(mode_latest->isChecked() && !mode_shows->isChecked() && latest_range->isVisible() &&
                window.findChild<QAction*>("podcastLatest")->isChecked(),
            "The latest mode did not open its range box or the View entry");
    mode_shows->click(); settle(window);
    require(mode_shows->isChecked() && latest_range->isHidden(),
            "The series mode did not return to the show list");
    pane_back->click(); settle(window);
    require(pane_stack->currentIndex() == 0,
            "The back entry did not restore the \"Auf diesem PC\" categories");
    window.findChild<QPushButton*>("libraryLocal1")->click(); settle(window);
    require(pane_stack->currentIndex() == 1,
            "The Podcasts row did not reopen the show list");
    window.findChild<QPushButton*>("libraryPodcastBack")->click(); settle(window);
    require(pane_stack->currentIndex() == 0, "The pane stayed on the show list");
    window.findChild<QPushButton*>("libraryLocal0")->click(); settle(window);
    table->setCurrentIndex(table->model()->index(0, 0)); settle(window);
    // With a selected local row the same actions become clickable; without one they
    // stay greyed. The library table drives them, not the device list.
    library_view->setCurrentIndex(library_view->model()->index(0, 0)); settle(window);
    require(window.findChild<QAction*>("libraryRescanAction")->isEnabled() &&
                window.findChild<QAction*>("libraryEditTagsAction")->isEnabled() &&
                window.findChild<QAction*>("libraryRemoveAction")->isEnabled(),
            "The library actions stay greyed although a local row is selected");
    // ── status line under the list (localMusicBrowser.py:341) ──────────────
    auto* library_table = window.findChild<QTableView*>("libraryTable");
    for (int column = 0; column < window.trackModel()->columnCount(); ++column)
        if (window.trackModel()->columns()[static_cast<std::size_t>(column)].column == TrackModel::Column::year)
            require(library_table->columnWidth(column) >=
                        library_table->fontMetrics().horizontalAdvance(QStringLiteral("2026")) + 28,
                    "The year column clips four-digit years at the current text scale");
    auto* library_proxy = library_table ? qobject_cast<QSortFilterProxyModel*>(library_table->model()) : nullptr;
    require(library_proxy && library_proxy->sourceModel() == window.trackModel(),
            "The library page does not show the open collection");
    auto* library_status = window.findChild<QLabel*>("libraryStatus");
    require(library_status != nullptr &&
                library_status->text() == QString::number(library_proxy->rowCount()) + " tracks",
            "The library page does not report the visible title count");
    // The reference (localMusicBrowser.py) has no third column that repeats the
    // values of the selected track next to the list.
    require(window.findChild<QLabel*>("libraryDetailTitle") == nullptr &&
                window.findChild<QWidget*>("browserTrack") == nullptr,
            "The library page still carries the reference-less detail column");
    // ── album/artist list of the library page ──────────────────────────────
    auto* group_box = window.findChild<QComboBox*>("libraryView");
    auto* groups = window.findChild<QListView*>("libraryGroups");
    require(group_box && groups && window.findChild<QWidget*>("podsyncLibrary")->isAncestorOf(groups) &&
            window.findChild<QWidget*>("podsyncLibrary")->isAncestorOf(playlist_list) && group_box->count() == 4,
            "The library page lacks the album/artist/genre list");
    require(groups->isHidden(), "The grouping list is shown in the title view");
    group_box->setCurrentIndex(1); settle(window); // Albums
    require(groups->isHidden() && window.findChild<QListView*>("albumGallery")->isVisible() &&
                groups->model()->rowCount() > 0, "Albums did not open the full-width cover gallery");
    groups->setCurrentIndex(groups->model()->index(0, 0)); settle(window);
    require(library_table->model()->rowCount() > 0 &&
                library_table->model()->rowCount() <= window.trackModel()->rowCount(),
            "The album filter broke the table");
    // localMusicBrowser.py:361 puts the picked album in front of the count.
    require(library_status->text() ==
                QStringLiteral("PC Album · %1 tracks").arg(library_table->model()->rowCount()),
            "The status line does not name the selected album");
    group_box->setCurrentIndex(2); settle(window); // Artists
    require(groups->isVisible() && groups->model()->rowCount() > 0, "The artist list stays empty");
    group_box->setCurrentIndex(0); settle(window); // Titles
    require(groups->isHidden(), "The grouping list stays after the title view");
    require(library_table->model()->rowCount() == window.trackModel()->rowCount(),
            "The title view does not show the whole collection");
    auto playlist_add = window.findChild<QAction*>("playlistAdd");
    auto playlist_remove = window.findChild<QAction*>("playlistRemove");
    require(playlist_add && playlist_remove && playlist_add->isEnabled() && playlist_remove->isEnabled(),
            "A selected PC track does not offer local playlist editing");
    require(window.findChild<QAction*>("indexRemove")->isEnabled(),
            "A selected PC track does not offer PC index removal");
    // "Auswahl löschen…" follows the open view (podsyncHeader.py:296-311).
    require(window.findChild<QAction*>("deleteSelection")->isEnabled(),
            "A selected PC track does not offer deleting the selection");
    auto playback_play = window.findChild<QAction*>("playbackPlay");
    auto playback_pause = window.findChild<QAction*>("playbackPause");
    auto playback_stop = window.findChild<QAction*>("playbackStop");
    require(playback_play && playback_pause && playback_stop, "The playback actions are missing");
    // Previous/next only travel inside the queue of a started title
    // (app.py:966-972), so they stay disabled while nothing plays.
    require(window.findChild<QAction*>("playbackPrevious") &&
                window.findChild<QAction*>("playbackNext") &&
                !window.findChild<QAction*>("playbackPrevious")->isEnabled() &&
                !window.findChild<QAction*>("playbackNext")->isEnabled(),
            "The queue controls are offered without a queue");
    require(playback_play->isEnabled() && !playback_pause->isEnabled() && !playback_stop->isEnabled(),
            "A selected PC track does not offer playback");
    const auto pc_root = pc_tree->model()->index(0, 0);
    require(pc_tree->model()->data(pc_root).toString() == "On This PC" && tree->model()->data(tree->model()->index(0, 1)).toInt() == 4096, "PC/device navigation lost source identities");
    require(!pc_tree->model()->data(pc_tree->model()->index(6, 1, pc_root)).isValid(), "Unavailable PC playlist definitions were misrepresented as an empty collection");
    pc_tree->setCurrentIndex(pc_tree->model()->index(1, 0, pc_root)); settle(window);
    require(table->model()->rowCount() == 1 && window.trackModel()->track(0)->title == "PC Track 2", "PC podcast category mixed in device rows");
    window.openHostIndex(bad); settle(window);
    require(!window.lastError().isEmpty() && window.trackModel()->track(0)->title == "PC Track 2", "Failed PC open discarded the working PC view");
    tree->setCurrentIndex(tree->model()->index(1, 0, tree->model()->index(0, 0))); settle(window);
    require(table->model()->rowCount() == 2 && window.trackModel()->track(0)->title == "Track 2", "Switching to the retained device snapshot failed");
    pc_tree->setCurrentIndex(pc_tree->model()->index(0, 0, pc_root)); settle(window);
    require(table->model()->rowCount() == 1 && window.trackModel()->track(0)->local_path.has_value(), "Switching back to PC lost source file identities");
    window.setEnglish(false);
    require(pc_tree->model()->data(pc_tree->model()->index(0, 0)).toString() == "Auf diesem PC" && window.findChild<QLabel*>("viewTitle")->text() == "Musik", "PC language switch left labels or selection behind");
    require(window.findChild<QAction*>("language0")->isChecked(), "Language menu checkmark disagrees with active language");

    // A folder import writes the PC index into a portable data directory and
    // opens the resulting collection.
    {
        window.setEnglish(true);
        const auto portable = temporary.path() + "/portable";
        const auto library = portable + "/music";
        require(QDir().mkpath(library), "Cannot create the import fixture folder");
        QByteArray frames("\xff\xfb\x90\x00", 4);
        frames.resize(417);
        {
            QFile out(QDir(library).filePath("Imported.mp3"));
            require(out.open(QIODevice::WriteOnly), "Cannot create the import fixture");
            for (int i = 0; i < 120; ++i) require(out.write(frames) == 417, "Import fixture write failed");
        }
        qputenv("PODSYNC_NATIVE_DATA_DIR", portable.toUtf8());
        window.importFolder(library);
        QElapsedTimer timer; timer.start();
        while (window.importing() && timer.elapsed() < 20000) {
            QApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(1);
        }
        require(!window.importing(), "Folder import did not finish");
        settle(window);
        require(window.lastError().isEmpty(), "Folder import reported an error");
        require(table->model()->rowCount() == 1, "Imported track is missing");
        require(window.trackModel()->track(0)->title && *window.trackModel()->track(0)->title == "Imported",
            "Imported title was not derived from the file name");
        require(window.windowTitle().contains("PC Library Index"), "Imported collection was not opened");
        qunsetenv("PODSYNC_NATIVE_DATA_DIR");
        QDir(portable).removeRecursively();
        // The settings page keeps writing into the temporary tree.
        qputenv("PODSYNC_NATIVE_DATA_DIR", temporary.path().toUtf8());
    }
    // The podcast pane exists but stays inert without a device folder: no
    // invented subscriptions and no device action that could run. A subscription
    // itself is a PC matter now (podcasts/local_store.py), so offering it stays
    // correct - see the PC catalogue check above.
    auto dock = window.findChild<QWidget*>("podcastDataHost");
    auto feed_table = window.findChild<QTableView*>("podcastFeeds");
    auto episode_table = window.findChild<QTableView*>("podcastEpisodes");
    auto subscribe = window.findChild<QPushButton*>("podcastSubscribe");
    require(dock && feed_table && episode_table && subscribe, "Podcast pane is missing");
    require(feed_table->model()->rowCount() == 0 && episode_table->model()->rowCount() == 0,
            qPrintable(QStringLiteral("Podcast pane fabricated subscriptions: %1 shows, %2 "
                                      "episodes")
                           .arg(feed_table->model()->rowCount())
                           .arg(episode_table->model()->rowCount())));
    require(!dock->isVisible(), "The podcast pane must stay hidden without a device");
    auto podcast_menu = window.findChild<QMenu*>("podcastMenu");
    require(podcast_menu && podcast_menu->title().contains("Podcast"), "The podcast menu is missing");

    // A device folder with stored subscriptions fills the pane from the device.
    {
        const auto device = temporary.path() + "/ipod";
        QDir().mkpath(device + "/iPod_Control/Device");
        QDir().mkpath(device + "/iPod_Control/iTunes");
        { QFile info(device + "/iPod_Control/Device/SysInfo"); require(info.open(QIODevice::WriteOnly), "Cannot create SysInfo");
          info.write("FirewireGuid: 0011223344556677\nModelNumStr: xA623\n"); }
        { QFile out(device + "/iPod_Control/iTunes/iTunesDB"); require(out.open(QIODevice::WriteOnly), "Cannot create device database");
          const auto bytes = database(2); require(out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()) == static_cast<qint64>(bytes.size()), "Device fixture write failed"); }
        // The payload files the fixture database points at, so a removal really
        // deletes something instead of failing on a dangling Location.
        require(QDir().mkpath(device + "/iPod_Control/Music/F00"), "Cannot create the device music folder");
        for (const auto* name : {"/iPod_Control/Music/F00/Track 1.mp3", "/iPod_Control/Music/F00/Track 2.mp3"}) {
            QFile payload(device + name);
            require(payload.open(QIODevice::WriteOnly) && payload.write("audio", 5) == 5,
                    "Cannot create the device payload");
        }
        PodcastFeed feed;
        feed.feed_url = "https://example.invalid/feed.xml";
        feed.title = "Abgleich Sendung";
        // The episode really exists on disk, otherwise the reconciliation that
        // runs after opening the device would turn it back into "not downloaded".
        const auto local = temporary.path() + "/ep-1.mp3";
        { QFile out(local); require(out.open(QIODevice::WriteOnly) && out.write("audio", 5) == 5, "Cannot create episode"); }
        PodcastEpisode first, second, gone;
        first.guid = "ep-1"; first.title = "Folge 1"; first.audio_url = "https://example.invalid/ep-1.mp3";
        first.pub_date = 1700000000;
        first.status = std::string(podcast_status_downloaded);
        first.downloaded_path = local.toStdString();
        // Only episodes that carry local state reach the device file, so the
        // second episode needs a listening history to be stored.
        second.guid = "ep-2"; second.title = "Folge 2"; second.audio_url = "https://example.invalid/ep-2.mp3";
        second.play_count = 3; second.last_played = 1700000500; second.pub_date = 1700100000;
        // A path whose file disappeared has to be cleaned up by the device pass.
        gone.guid = "ep-3"; gone.title = "Folge 3"; gone.audio_url = "https://example.invalid/ep-3.mp3";
        gone.pub_date = 1699000000;
        gone.status = std::string(podcast_status_downloaded);
        gone.downloaded_path = (temporary.path() + "/gone.mp3").toStdString();
        feed.episodes = {first, second, gone};
        save_subscriptions(fs_path(device), std::vector<PodcastFeed>{feed});
        window.openDatabase(device + "/iPod_Control/iTunes/iTunesDB");
        settle(window);
        {
            QMimeData movie;
            movie.setUrls({QUrl::fromLocalFile(temporary.filePath("movie.mp4"))});
            auto* pane = dynamic_cast<Sidebar*>(window.findChild<QWidget*>("sidebar"));
            require(pane != nullptr, "The device sidebar is missing");
            const auto enter = [&](int category, const QMimeData& mime) {
                auto* target = pane->categoryButton(category);
                const auto point = pane->mapFromGlobal(target->mapToGlobal(target->rect().center()));
                QDragEnterEvent event(point, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(pane, &event);
                const bool accepted = event.isAccepted();
                QDragLeaveEvent leave;
                QApplication::sendEvent(pane, &leave);
                return accepted;
            };
            require(!enter(kSidebarMusicCategory, movie),
                    "The Music destination accepted an MP4 video");
            require(enter(kSidebarMovieCategory, movie) && enter(kSidebarSeriesCategory, movie),
                    "An empty Movies or TV Shows destination refused the video drag");
            QMimeData audio;
            audio.setUrls({QUrl::fromLocalFile(temporary.filePath("song.mp3"))});
            require(!enter(kSidebarMovieCategory, audio) && enter(kSidebarMusicCategory, audio),
                    "The sidebar accepted a media file in the wrong destination");
        }
        require(eject_action->isEnabled(), "A device view does not offer eject");
        require(window.findChild<QAction*>("deviceIntegrity")->isEnabled(),
                "An open device does not offer the integrity check");
        require(window.findChild<QAction*>("protectITunes")->isEnabled(),
                "An open device does not offer iTunes protection");
        require(window.findChild<QAction*>("deviceInfo")->isEnabled(),
                "An open device does not offer device information");
        // The track editor follows the selection, like the removal does.
        auto* device_table = window.findChild<QTableView*>(QStringLiteral("trackTable"));
        require(device_table != nullptr && !edit_track_action->isEnabled(),
                "The track editor must need a selected track");
        device_table->setCurrentIndex(device_table->model()->index(0, 0));
        settle(window);
        require(edit_track_action->isEnabled(),
                "A selected device track must offer the editor");
        // The removal sits in the list's own context menu and names the batch, like the
        // reference's "Remove N Track(s) from iPod" (trackContextMenu.py:261-272).
        require(remove_action->isEnabled(), "A selected device track must offer the removal");
        require(remove_action->text() == QStringLiteral("Titel vom iPod entfernen\u2026") ||
                    remove_action->text() == QStringLiteral("Remove track from iPod\u2026"),
                qPrintable(QStringLiteral("The removal action does not name a single track: ") +
                           remove_action->text()));
        {
            const auto model = device_table->model();
            auto* selection = device_table->selectionModel();
            selection->select(QItemSelection(model->index(0, 0), model->index(1, 0)),
                              QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            settle(window);
            require(remove_action->text() == QStringLiteral("2 Titel vom iPod entfernen\u2026") ||
                        remove_action->text() == QStringLiteral("Remove 2 tracks from iPod\u2026"),
                    qPrintable(QStringLiteral("The removal action does not count the selection: ") +
                               remove_action->text()));
            selection->clear();
            device_table->setCurrentIndex(model->index(0, 0));
            settle(window);
        }
        // The device podcast tree carries its own removal instead of the unsubscribe entry
        // (podcastTree.py:216-218); it is not part of the Podcast menu.
        {
            auto* device_remove =
                window.findChild<QAction*>(QStringLiteral("podcastDeviceRemoveAction"));
            require(device_remove != nullptr,
                    "The device podcast tree has no removal action");
            for (auto* action : window.findChild<QMenu*>(QStringLiteral("podcastMenu"))->actions())
                require(action != device_remove,
                        "The device removal does not belong to the Podcast menu");
        }
        // ── library sync row: stored mode, preview, honest refusals ─────────
        auto* library_mode = window.findChild<QComboBox*>("librarySyncMode");
        auto* library_review = window.findChild<QPushButton*>("librarySyncReview");
        auto* library_hint = window.findChild<QLabel*>("librarySyncHint");
        require(library_mode && library_review && library_hint,
                "The sync page lacks the library sync row");
        require(library_mode->count() == 3 && library_mode->isEnabled() && library_review->isEnabled(),
                "The library sync row is not usable with an open device");
        require(library_mode->currentIndex() == 0, "A fresh device does not start manual");
        require(library_hint->text().contains("firewire_guid:0011223344556677"),
                "The hint does not name the device key");
        // A manual policy plans nothing but still reports the device rows.
        QString preview_error;
        auto preview = window.librarySyncPreview(&preview_error);
        require(preview.has_value(), "The manual preview failed");
        require(preview_error.isEmpty(), "The manual preview reported an error");
        require(preview->review.empty() && preview->deviceRows == 2,
                "The manual preview invented rows");
        // Mirror without folders refuses with the reference's demand, but the
        // settings folder fills the policy in.
        library_mode->setCurrentIndex(1); settle(window);
        require(library_hint->text().contains("mirror"), "The stored mode is not shown");
        require(library_hint->text().contains("folders: 1"), "The folder of the settings is not used");
        preview = window.librarySyncPreview(&preview_error);
        require(preview.has_value(), "The mirror preview failed");
        require(preview_error.isEmpty(), "The mirror preview reported an error");
        require(preview->files == 2 && preview->unreadable.size() == 1,
                "The broken tag file was not reported as unreadable");
        require(preview->review.count(SyncAction::add) == 1,
                "The readable file without tags is not an addition");
        require(preview->review.count(SyncAction::remove) == 1,
                "The mirror did not propose removing the unmatched music row");
        // The confirmation copy of the reference is what the dialog shows.
        require(review_destructive_actions(preview->review, true) ==
                    QStringList({"Delete titles: 1"}),
                "The destructive copy differs from syncConfirmation.py");
        library_mode->setCurrentIndex(0); settle(window);
        require(library_hint->text().contains("manual"), "Switching back to manual was not stored");

        // ── applying the review as one device database change ──────────────
        require(QFile::remove(music_folder + "/untagged.mp3"),
                "Cannot drop the file that no probe would accept");
        QByteArray frames("\xff\xfb\x90\x00", 4);
        frames.resize(417);
        { QFile out(music_folder + "/Copy.mp3");
          require(out.open(QIODevice::WriteOnly), "Cannot create the copy fixture");
          for (int i = 0; i < 120; ++i)
            require(out.write(frames) == 417, "Copy fixture write failed"); }
        library_mode->setCurrentIndex(1); settle(window);
        preview = window.librarySyncPreview(&preview_error);
        require(preview.has_value() && preview_error.isEmpty(),
                "The mirror preview failed before applying");
        const auto actions = plan_library_sync_actions(preview->review);
        require(actions.remove_track_ids.size() == 1 && actions.add_files.size() == 1,
                "The plan is not one removal plus one copy");
        QString apply_error;
        QElapsedTimer applying;
        applying.start();
        qint64 tick = 0, longest_event_gap = 0;
        QTimer heartbeat;
        heartbeat.setTimerType(Qt::PreciseTimer);
        heartbeat.setInterval(5);
        QObject::connect(&heartbeat, &QTimer::timeout, [&] {
            const auto next = applying.elapsed();
            longest_event_gap = std::max(longest_event_gap, next - tick);
            tick = next;
        });
        heartbeat.start();
        const auto started = window.applyLibrarySync(actions, &apply_error);
        const auto kickoff = applying.elapsed();
        if (!started) std::cerr << "library sync: " << apply_error.toStdString() << '\n';
        require(started, "The library sync did not start");
        require(window.findChild<QLabel*>("transferDetail")->text().contains("Copy"),
                "The first transfer frame did not name the music file");
        // The transfer worker commits both actions and then reloads the database.
        // Wait for that reload instead
        // of trusting the row count, which is already 2 before anything happens.
        bool copied = false;
        std::string titles;
        QString transfer_error;
        // A failed transfer reports through a blocking QMessageBox::critical()
        // inside pollTransfer(); a timer fires in that nested loop and closes it,
        // so this wait loop observes the failure instead of hanging forever.
        QTimer modal_guard;
        QObject::connect(&modal_guard, &QTimer::timeout, [&transfer_error] {
            if (auto* modal = QApplication::activeModalWidget()) {
                if (auto* box = qobject_cast<QMessageBox*>(modal)) {
                    if (transfer_error.isEmpty())
                        transfer_error = box->text() + QStringLiteral(": ") + box->informativeText();
                    box->reject();
                }
            }
        });
        modal_guard.start(50);
        while (applying.elapsed() < 30000) {
            QApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(1);
            copied = false;
            titles.clear();
            for (std::size_t row = 0; row < static_cast<std::size_t>(table->model()->rowCount()); ++row)
                if (const auto* track = window.trackModel()->track(row); track) {
                    titles += (track->title ? *track->title : std::string("<none>")) + " | ";
                    if (track->title && *track->title == "Copy") copied = true;
                }
            if (copied) break;
        }
        heartbeat.stop();
        require(tick > 0, "The GUI event loop did not run during the reviewed transfer");
        std::cout << "Reviewed sync fixture: start returned in " << kickoff
                  << " ms, reloaded after " << applying.elapsed()
                  << " ms, longest GUI heartbeat gap " << longest_event_gap << " ms\n";
        modal_guard.stop();
        require(window.lastError().isEmpty(), "The library sync reported an error");
        require(table->model()->rowCount() == 2, "The library sync did not apply");
        if (!copied) std::cerr << "titles: " << titles << " transfer: " << transfer_error.toStdString() << '\n';
        require(copied, "The copied track was not named after its file");
        // The transfer strip names the outcome where the run started; the small bar in
        // the status bar was easy to miss (transferStatus.py: the TransferStatus block).
        {
            auto* panel = window.findChild<QWidget*>(QStringLiteral("transferPanel"));
            auto* heading = window.findChild<QLabel*>(QStringLiteral("transferHeading"));
            auto* detail = window.findChild<QLabel*>(QStringLiteral("transferDetail"));
            auto* bar = window.findChild<QProgressBar*>(QStringLiteral("transferBar"));
            auto* cancel = window.findChild<QPushButton*>(QStringLiteral("transferCancel"));
            require(panel && heading && detail && bar && cancel && panel->isVisible(),
                    "The transfer strip is not shown after a run");
            require(heading->text().contains(QStringLiteral("Übertragung")) ||
                        heading->text().contains(QStringLiteral("Transfer")),
                    qPrintable(QStringLiteral("The transfer strip names nothing: ") +
                               heading->text()));
            require(detail->text().contains("Copy") && detail->toolTip().contains("Copy"),
                    "The transfer strip did not identify the transferred track");
            require(bar->maximum() > 0 && bar->value() == bar->maximum(),
                    "The transfer strip does not end full");
            require(!cancel->text().isEmpty(), "The transfer strip has no cancel label");

            LibrarySyncActions duplicate;
            duplicate.add_files = actions.add_files;
            bool prompted = false;
            QTimer answer;
            QObject::connect(&answer, &QTimer::timeout, &window, [&] {
                auto* question = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!question) return;
                if (question->objectName() != "transferDuplicate") { question->reject(); return; }
                prompted = question->text().contains("Copy") && question->defaultButton() &&
                           question->defaultButton()->text() == "Skip" &&
                           question->escapeButton() == question->defaultButton();
                question->reject();
            });
            answer.start(30);
            require(window.applyLibrarySync(duplicate, &apply_error), "The repeat transfer did not start");
            require(QTest::qWaitFor([&] { return detail->text().contains("skipped"); }, 15000) &&
                    prompted && table->model()->rowCount() == 2,
                    "Closing the duplicate prompt did not safely skip the music file");
            answer.stop();
        }
        library_mode->setCurrentIndex(0); settle(window);
        require(window.findChild<QAction*>("storageManagement")->isEnabled(),
                "An open device does not offer the storage report");
        // The header reports the device and the iPod menu follows it
        // (podsyncHeader.py:313-317, :270).
        require(window.findChild<QLabel*>("headerConnection")->text() == "● CONNECTED",
                "The header does not report the open device");
        require(window.findChild<QAction*>("viewDevice0")->isEnabled(),
                "The device view menu does not follow the open device");
        // "Neu einlesen" and the manual transfer need the device
        // (podsyncHeader.py:97-104).
        require(window.findChild<QAction*>("rescanDevice")->isEnabled() &&
                    window.findChild<QAction*>("manualTransfer")->isEnabled(),
                "The iPod menu does not offer rescan and manual transfer");
        require(window.deviceSummary().contains("xA623") &&
                    window.deviceSummary().contains("0011223344556677"),
                "The device summary lacks identity data");
        // The summary follows the active language, so both variants are accepted.
        const auto summary_has = [&window](const char* german, const char* english) {
            return window.deviceSummary().contains(QString::fromUtf8(german)) ||
                   window.deviceSummary().contains(QString::fromUtf8(english));
        };
        require(summary_has("keine iTunesPrefs.plist", "no iTunesPrefs.plist"),
                "The device summary invented totals without an iTunesPrefs.plist");
        // The totals the device itself reports (itunes_prefs.py:65-102) show up.
        {
            QFile plist(device + "/iPod_Control/iTunes/iTunesPrefs.plist");
            require(plist.open(QIODevice::WriteOnly), "Cannot create iTunesPrefs.plist");
            const QByteArray xml =
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">\n<dict>\n"
                "\t<key>EstimatedDeviceTotals</key>\n\t<dict>\n"
                "\t\t<key>totalMusicTracks</key>\n\t\t<integer>7</integer>\n"
                "\t\t<key>totalVideoTracks</key>\n\t\t<integer>2</integer>\n"
                "\t\t<key>totalPodcastTracks</key>\n\t\t<integer>1</integer>\n"
                "\t\t<key>totalDiskBytes</key>\n\t\t<integer>1073741824</integer>\n"
                "\t\t<key>freeDiskBytes</key>\n\t\t<integer>536870912</integer>\n"
                "\t</dict>\n</dict>\n</plist>\n";
            require(plist.write(xml) == xml.size(), "Cannot write iTunesPrefs.plist");
        }
        require(summary_has("Gerätetotals", "Device totals") &&
                    summary_has("7 Musik", "7 music") &&
                    summary_has("1 Podcasts", "1 podcasts") &&
                    summary_has("0.5 GB", "0.5 GB"),
                "The device summary does not show the reported totals");
        // ── the sync page previews the storage rules (syncReview.py) ───────
        auto sync_action = window.findChild<QAction*>("syncPlan");
        require(sync_action && sync_action->isEnabled(), "An open device does not offer the sync plan");
        // The menu now opens per-device settings, not the legacy preview page.
        // Dismiss the real modal from its event loop so offscreen QA cannot hang.
        bool sync_settings_shown = false;
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QDialog*>(QStringLiteral("syncSettingsDialog"));
            sync_settings_shown = dialog && dialog->isVisible() &&
                dialog->findChild<QComboBox*>(QStringLiteral("syncMusicMode")) &&
                dialog->findChild<QComboBox*>(QStringLiteral("syncPodcastMode"));
            if (dialog) dialog->reject();
        });
        sync_action->trigger(); settle(window);
        require(sync_settings_shown, "The sync action did not open per-device settings");
        // A connected iPod remains configurable while browsing the PC library.
        window.openHostIndex(host); settle(window);
        const auto page_before_settings = window.currentPage();
        auto* sync_button = window.findChild<QPushButton*>("sidebarSyncSettings");
        require(sync_action->isEnabled() && sync_button && sync_button->isEnabled(),
                "PC navigation disables the connected iPod's sync settings");
        for (int entry = 0; entry < 2; ++entry) {
            sync_settings_shown = false;
            QTimer::singleShot(0, &window, [&] {
                auto* dialog = window.findChild<QDialog*>(QStringLiteral("syncSettingsDialog"));
                sync_settings_shown = dialog && dialog->isVisible();
                if (dialog) dialog->reject();
            });
            if (entry == 0) sync_button->click(); else sync_action->trigger();
            settle(window);
            require(sync_settings_shown && window.currentPage() == page_before_settings &&
                        window.trackModel()->track(0)->title == "PC Track 1",
                    "Sync settings from a PC page failed or replaced the active PC library");
        }
        window.openDatabase(device + "/iPod_Control/iTunes/iTunesDB"); settle(window);
        window.setPage(kPageSync); settle(window);
        auto sync_text = window.findChild<QLabel*>("syncPlanText");
        require(sync_text && !sync_text->text().isEmpty(), "The sync page shows no plan");
        require(sync_text->text().contains("Abgleich Sendung"),
                "The sync plan does not name the planned episode");
        require(window.deviceSummary().contains("iTunesPrefs.plist"), "The device summary lost its totals line");
        // ── the photo page follows photoBrowser.py: albums, grid, inspector ─
        auto photo_albums = window.findChild<QComboBox*>("photoAlbums");
        auto photo_grid = window.findChild<QListWidget*>("photoGrid");
        require(photo_albums && photo_grid, "The photo page lacks the albums pane or the grid");
        require(photo_albums->count() == 1, "The albums pane does not start with the all-photos entry");
        require(window.findChild<QLabel*>("photoViewerTitle")->text() == "No photo selected",
                "The photo inspector does not show the reference's empty state");
        require(!window.findChild<QPushButton*>("photoDelete")->isEnabled(),
                "The photo delete action is enabled without a photo");
        require(!window.findChild<QPushButton*>("photoNewAlbum")->isEnabled(),
                "The album action is enabled without a writable photo database");
        PhotoDatabaseModel photos;
        photos.photos.resize(2);
        photos.photos[0].image_id = 101;
        photos.photos[1].image_id = 102;
        PhotoAlbumRecord trip;
        trip.album_id = 8; trip.name = "Trip"; trip.members = {102};
        photos.albums.push_back(trip);
        const auto photo_root = fs_path(device);
        std::filesystem::create_directories(photo_root / "Photos");
        commit_photo_model(photo_root, photos);
        window.openDatabase(device + "/iPod_Control/iTunes/iTunesDB"); settle(window);
        window.setPage(kPagePhotos); settle(window);
        photo_albums->setCurrentIndex(photo_albums->findText("Trip"));
        require(photo_albums->currentIndex() > 0 && photo_grid->count() == 2 &&
                    photo_grid->item(0)->isHidden() && !photo_grid->item(1)->isHidden(),
                "The photo gallery did not filter the selected album");
        photo_grid->setCurrentItem(photo_grid->item(1));
        QTest::keyClick(photo_grid, Qt::Key_Return);
        auto* photo_back = window.findChild<QPushButton*>("photoBack");
        require(photo_back->isVisible() && !photo_grid->isVisible() &&
                window.findChild<QLabel*>("photoViewerTitle")->text() == "Photo 102" &&
                window.findChild<QPushButton*>("photoRemoveFromAlbum")->isEnabled(),
                "Opening a photo did not replace the grid with its actions");
        photo_back->click();
        require(photo_grid->isVisible() && photo_grid->currentRow() == 1 && photo_albums->currentText() == "Trip",
                "Returning from a photo lost its selection or album");
        window.setPage(kPageSync);
    // ── shell of window_layout.py: header, library pane, content, sidebar ──
    auto* header = window.findChild<QWidget*>("podsyncHeader");
    const auto* brand = window.findChild<QPushButton*>("headerBrand");
    require(header && header->height() == 38 && brand && !brand->icon().isNull() &&
                brand->text() == "DeinTunes",
            "The compact header lost its height or wordmark");
    const auto note = brand->icon().pixmap(QSize(24, 24), 1.0).toImage();
    require(note.size() == QSize(24, 24) && note.pixelColor(12, 12).alpha() == 0 &&
                note.pixelColor(0, 12).alpha() == 0 && brand->font().weight() <= QFont::Medium,
            "The DeinTunes wordmark has a filled badge, a frame or a heavy font");
    const auto* player_bar = window.findChild<QWidget*>("playbackBar");
    require(player_bar && player_bar->parentWidget() != header && !player_bar->isVisible(),
            "An idle player occupies the header or remains visible");
    const auto* volume = window.findChild<QSlider*>("playbackVolume");
    require(volume && !volume->isEnabled() && volume->value() == 70,
            "An idle volume control is interactive or has no initial level");
    for (const auto* name : {"playbackPrevious", "playbackToggle", "playbackNext"}) {
        const auto* transport = window.findChild<QToolButton*>(name);
        require(transport && !transport->icon().isNull(), "A transport button depends on a missing font glyph");
    }
    for (int category = 0; category < 7; ++category) {
        const auto* button = window.findChild<QPushButton*>(QStringLiteral("libraryLocal%1").arg(category));
        require(button && !button->icon().isNull(), "A PC navigation category has no vector icon");
    }
    // Both sections of the library pane carry the same seven media categories as
    // the View menu (podsyncHeader.py:66-71), not the sidebar's device categories.
    require(window.findChild<QWidget*>("podsyncLibrary") &&
                window.findChild<QLabel*>("librarySectionLocal") &&
                window.findChild<QLabel*>("librarySectionLocal")->text() == "ON THIS PC" &&
                window.findChild<QLabel*>("librarySectionDevice") == nullptr,
            "The library pane lacks the reference section header or has a second one");
    int local_rows = 0, device_rows = 0;
    for (int index = 0; index < 8; ++index) {
        auto* local = window.findChild<QPushButton*>(QStringLiteral("libraryLocal%1").arg(index));
        auto* device = window.findChild<QPushButton*>(QStringLiteral("libraryDevice%1").arg(index));
        if (local) ++local_rows;
        if (device) ++device_rows;
    }
    // The device categories belong to the right sidebar (podsyncShell
    // .add_device_shortcuts); the left pane lists the PC side once.
    require(local_rows == 7 && device_rows == 0,
            "The library pane lists the media categories twice");
    require(window.findChild<QPushButton*>("libraryCategory0") == nullptr,
            "The old device-category rows are still in the library pane");
    require(window.findChild<QWidget*>("contentPane") != nullptr,
            "The content pane is missing");
    // The sidebar sits in the scrollable device pane (window_layout.py:72-84).
    const auto* device_pane = window.findChild<QScrollArea*>("podsyncDevicePane");
    require(device_pane && device_pane->viewport()->width() >= sidebar->width(),
            "The device pane clips its content horizontally");
    // ── Local playlists of the reference store (application/local_playlists.py) ──
    auto* playlist_menu = window.findChild<QMenu*>("playlistMenu");
    auto* new_playlist = window.findChild<QAction*>("newPlaylist");
    auto* delete_playlist = window.findChild<QAction*>("playlistDelete");
    require(playlist_menu && new_playlist && new_playlist->isEnabled(),
            "Creating a playlist is not offered");
    QMetaObject::invokeMethod(playlist_menu, "aboutToShow");
    require(!delete_playlist->isEnabled(), "Deleting a playlist is offered without a stored one");
    {
        PlaylistStore store;
        std::string error;
        require(store.open(error), "cannot open the playlist store");
        require(store.save(R"({"Title":"Testliste","local_paths":[],"sort_order":1})", error) != 0,
                "cannot store a playlist");
        require(store.all().size() == 1, "the playlist was not stored");
    }
    QMetaObject::invokeMethod(playlist_menu, "aboutToShow");
    require(delete_playlist->isEnabled(), "Deleting a playlist stays disabled with a stored one");
    require(window.findChild<QAction*>("newSmartPlaylist") != nullptr &&
                window.findChild<QAction*>("newSmartPlaylist")->isEnabled(),
            "The smart playlist editor is not offered");
    require(window.findChild<QAction*>("playlistRules") != nullptr &&
                window.findChild<QAction*>("playlistRules")->isEnabled(),
            "Editing stored playlist rules is not offered");
    // "Lokale Titel für intelligente Playlists" needs a local index with a
    // selection (podsyncHeader.py:244): present, but gated - not dead.
    auto* marked_check = window.findChild<QAction*>("markedCheck");
    auto* marked_uncheck = window.findChild<QAction*>("markedUncheck");
    require(marked_check != nullptr && marked_uncheck != nullptr,
            "The local check-box entries are missing");
    require(!marked_check->isEnabled() && !marked_uncheck->isEnabled(),
            "The local check-box entries must wait for a local selection");
    // "Schnell-Buttons in Zeilen" (podsyncHeader.py:78-82) toggles the compact card's
    // play button; the entry mirrors the settings row and stores the choice in
    // settings.json (`podsync_quick_actions`).
    auto* quick_actions = window.findChild<QAction*>("viewQuickActions");
    require(quick_actions != nullptr && quick_actions->isCheckable() && quick_actions->isChecked(),
            "The quick-button switch is missing or off by default");
    // "Ausgewählte Playlist übertragen…" follows the open device exactly like the
    // playlist-sync button of the sidebar, because it opens the same review.
    auto* playlist_transfer = window.findChild<QAction*>("playlistTransfer");
    auto* playlist_sync_button =
        window.findChild<QPushButton*>(QStringLiteral("playlistSyncReview"));
    require(playlist_transfer != nullptr && playlist_sync_button != nullptr &&
                playlist_transfer->isEnabled() == playlist_sync_button->isEnabled(),
            "Transferring a playlist must follow the playlist-sync button");
    require(window.findChild<QAction*>("musicFolders")->isEnabled(),
            "Choosing music folders is not offered");
    require(window.findChild<QAction*>("addLibraryFiles") != nullptr &&
                window.findChild<QAction*>("addLibraryFiles")->isEnabled(),
            "Adding single files to the library is not offered");
    // Local library backups work without an open device (library_backup.hpp).
    require(window.findChild<QAction*>("libraryMaintenance") != nullptr &&
                window.findChild<QAction*>("libraryMaintenance")->isEnabled(),
            "The local library backup is not offered");
    // ── settings page (settings_store.hpp) ─────────────────────────────────
    auto* settings_language = window.findChild<QComboBox*>("settingsLanguage");
    auto* settings_theme = window.findChild<QComboBox*>("settingsTheme");
    window.findChild<QAction*>("theme2")->trigger(); settle(window);
    require(settings_theme && settings_theme->currentIndex() == 2,
            "Theme menu and settings control disagree");
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "Theme menu did not save its preference");
        require(QJsonDocument::fromJson(stored.readAll()).object().value("theme_mode").toString() == "dark",
                "Theme menu does not persist across restarts");
    }
    auto* settings_log = window.findChild<QLineEdit*>("settingsLogDir");
    require(settings_language && settings_theme && settings_log && settings_language->count() == 2 &&
                settings_theme->count() == 3,
            "The settings page lacks language, appearance or the log folder");
    require(window.findChild<QLabel*>("settingsPath")->text().endsWith("settings.json"),
            "The settings page does not name its file");
    // A change is written to the settings file of the data directory.
    settings_theme->setCurrentIndex(1); settle(window);
    {
        const auto* connection = window.findChild<QLabel*>("headerConnection");
        auto* menu_item = window.findChild<QAction*>("addLibraryFiles");
        auto* brand = window.findChild<QPushButton*>("headerBrand");
        require(style::active_theme == style::Theme::light &&
                    window.findChild<QAction*>("theme1")->isChecked() &&
                    (connection->styleSheet() == style::connection_style(true) ||
                     connection->styleSheet() == style::connection_style(false)) &&
                    brand->icon().cacheKey() == style::symbol_icon(style::Symbol::brand).cacheKey(),
                "The header or appearance menu kept the previous colour scheme");
        const auto icon = menu_item->icon().cacheKey();
        window.applyTheme(1);
        require(menu_item->icon().cacheKey() == icon,
                "Reapplying the current theme regenerated the menu icons");
    }
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "The settings file was not written");
        const auto document = QJsonDocument::fromJson(stored.readAll()).object();
        require(document.value("theme_mode").toString() == "light", "The appearance was not stored");
    }
    settings_theme->setCurrentIndex(0); settle(window);
    // Both language controls must agree and persist the choice.
    settings_language->setCurrentIndex(0); settle(window);
    window.findChild<QAction*>("language1")->trigger(); settle(window);
    require(settings_language->currentIndex() == 1, "Language menu and settings control disagree");
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "The settings file vanished");
        const auto document = QJsonDocument::fromJson(stored.readAll()).object();
        require(document.value("ui_language").toString() == "en", "The language was not stored");
    }
    settings_language->setCurrentIndex(0); settle(window);
    // ── the ported options of the reference's settings page ────────────────
    auto* settings_show_art = window.findChild<QCheckBox*>("settingsShowArt");
    auto* settings_quick = window.findChild<QCheckBox*>("settingsQuickActions");
    auto* settings_backup_dir = window.findChild<QLineEdit*>("settingsBackupDir");
    auto* settings_max_backups = window.findChild<QSpinBox*>("settingsMaxBackups");
    require(settings_show_art && settings_quick && settings_backup_dir && settings_max_backups &&
                settings_max_backups->minimum() == 1 && settings_max_backups->maximum() == 10,
            "The settings page lacks the ported options");
    require(settings_show_art->isChecked() && settings_quick->isChecked() &&
                window.trackModel()->artwork() && quick_actions->isChecked(),
            "The ported option defaults are wrong");
    settings_show_art->setChecked(false);
    settle(window);
    require(!window.trackModel()->artwork() &&
                window.trackModel()->columnOf(TrackModel::Column::artwork) < 0,
            "Turning the artwork column off did not change the list");
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "The settings file vanished");
        const auto document = QJsonDocument::fromJson(stored.readAll()).object();
        require(document.value("show_art_in_tracklist").isBool() &&
                    !document.value("show_art_in_tracklist").toBool(),
                "The artwork switch was not stored");
    }
    settings_show_art->setChecked(true);
    settle(window);
    require(window.trackModel()->artwork(), "The artwork column did not return");
    // The View entry and the settings row are one switch; the card delegate follows it.
    quick_actions->setChecked(false);
    settle(window);
    require(!settings_quick->isChecked(), "The view entry does not mirror the settings row");
    {
        auto* page_tree = window.findChild<QTreeView*>("podcastPageTree");
        require(page_tree && static_cast<PodcastRowDelegate*>(page_tree->itemDelegate())
                                ->quick_actions == false,
                "The card does not follow the quick-button switch");
    }
    settings_quick->setChecked(true);
    settle(window);
    require(quick_actions->isChecked(), "The settings row does not mirror the view entry");
    // Backup root and snapshots per device are stored like the reference's page does.
    settings_max_backups->setValue(3);
    settle(window);
    settings_backup_dir->setText(QStringLiteral("D:/Sicherungen"));
    QMetaObject::invokeMethod(settings_backup_dir, "editingFinished");
    settle(window);
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "The settings file vanished");
        const auto document = QJsonDocument::fromJson(stored.readAll()).object();
        require(document.value("max_backups").toInt() == 3 &&
                    document.value("backup_dir").toString() == QStringLiteral("D:/Sicherungen"),
                "The backup options were not stored");
    }
    settings_max_backups->setValue(5);
    settings_backup_dir->clear();
    QMetaObject::invokeMethod(settings_backup_dir, "editingFinished");
    settle(window);
    window.setEnglish(true); settle(window);
    // ── menu bar and connection indicator of the header (podsyncHeader.py) ──
    auto* menus = window.findChild<QMenuBar*>("headerMenus");
    require(menus && menus->parentWidget() == header && !menus->isNativeMenuBar(),
            "The menu bar is not part of the header");
    auto* connection = window.findChild<QLabel*>("headerConnection");
    require(connection && (connection->text() == "● CONNECTED" || connection->text() == "● DISCONNECTED"),
            "The header lacks the connection indicator");
    // Menu bar of the header: iTunes' order, reduced to what the port has (Datei,
    // Bearbeiten, Podcast, Anzeige, Steuerung), then the device menu and Hilfe.
    {
        QStringList bar;
        for (auto* action : menus->actions())
            bar << (action->menu() ? action->menu()->objectName() : action->text());
        require(bar == QStringList{"fileMenu", "editMenu", "podcastMenu", "viewMenu",
                                   "playbackMenu", "deviceMenu", "helpMenu"},
                (QStringLiteral("The menu bar does not follow the shell order: ") +
                 bar.join(QStringLiteral(", ")))
                    .toStdString()
                    .c_str());
    }
    // The bar names itself in the active language: "Anzeige" instead of the reference's
    // "Ansicht", plus the iTunes names for the podcast and device entries.
    const auto check_about = [&](const QString& title, const QString& product) {
        auto* action = window.findChild<QAction*>("aboutDeinTunes");
        require(window.findChild<QMenu*>("helpMenu")->actions().contains(action), "Missing About action in Help");
        bool credited = false;
        QTimer::singleShot(0, &window, [&] {
            if (auto* about = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                credited = about->windowTitle() == title && about->text().contains("Michael Förtsch") &&
                    about->informativeText().contains(product) && about->informativeText().contains("John Gibbons") &&
                    about->informativeText().contains("iOpenPod 1.68.1") && about->detailedText().contains("HASH72");
                about->accept();
            }
        });
        action->trigger();
        require(credited, "About did not describe the current application and credit its iOpenPod components");
    };
    window.setEnglish(false); settle(window);
    check_about(QStringLiteral("Über DeinTunes"), QStringLiteral("Musik- und Podcast-Mediathek"));
    require(window.findChild<QMenu*>("viewMenu")->title() == QStringLiteral("&Anzeige") &&
                window.findChild<QMenu*>("podcastMenu")->title() == QStringLiteral("&Podcast") &&
                window.findChild<QMenu*>("devicesMenu")->title() == QStringLiteral("Geräte") &&
                window.findChild<QMenu*>("libraryMenu")->title() == QStringLiteral("Mediathek"),
            "The menu titles do not follow the language");
    window.setEnglish(true); settle(window);
    check_about(QStringLiteral("About DeinTunes"), QStringLiteral("music and podcast library"));
    auto* new_menu = window.findChild<QMenu*>("newMenu");
    // Two playlist entries plus the template submenu (localPlaylists.py:363-367).
    require(new_menu && new_menu->actions().size() == 3,
            "The New submenu of the file menu is missing");
    auto* presets = window.findChild<QMenu*>("smartPlaylistPresets");
    require(presets && presets->actions().size() == 3,
            "The smart playlist templates are not offered");
    // "Datei" follows iTunes: Neu ▸, die beiden Wege in die Mediathek, Mediathek ▸,
    // Geräte ▸, Podcast abonnieren…, Beenden. Burning, Home sharing, streaming,
    // converting and printing have no counterpart in this port.
    {
        auto* file_menu = window.findChild<QMenu*>("fileMenu");
        auto* subscribe = window.findChild<QAction*>("podcastSubscribeAction");
        require(file_menu && subscribe && !file_menu->actions().isEmpty() &&
                    file_menu->actions().first()->menu() == new_menu &&
                    file_menu->actions().last() == window.findChild<QAction*>("quit"),
                "The file menu does not start with New and end with Quit");
        require(file_menu->actions().contains(subscribe) &&
                    subscribe->shortcut() == QKeySequence(Qt::CTRL | Qt::Key_U),
                "Podcast abonnieren… is not a file-menu entry with Strg+U");
        require(file_menu->findChild<QMenu*>("podcastMenu") == nullptr,
                "The podcast commands are still nested in the file menu");
    }
    // The port's own "Mediathek ▸" holds the maintenance commands and the two open
    // commands (the reference picks its sources up by itself, DESKTOP-PLAN.md §81);
    // "Geräte ▸" holds the sync preview and the device backups like iTunes.
    {
        auto* file_menu = window.findChild<QMenu*>("fileMenu");
        auto* library_menu = window.findChild<QMenu*>("libraryMenu");
        auto* devices_menu = window.findChild<QMenu*>("devicesMenu");
        require(file_menu && library_menu && library_menu->parentWidget() == file_menu &&
                    devices_menu && devices_menu->parentWidget() == file_menu,
                "The file menu lacks its Library or Devices submenu");
        QStringList entries;
        for (auto* action : library_menu->actions())
            if (!action->isSeparator()) entries << action->objectName();
        require(entries == QStringList{"musicFolders", "libraryRescanAction", "libraryMaintenance", "openDatabase", "openHostIndex"},
                (QStringLiteral("The Library submenu does not list maintenance and open commands: ") +
                 entries.join(QStringLiteral(", ")))
                    .toStdString()
                    .c_str());
        require(devices_menu->actions().size() == 2 &&
                    devices_menu->actions()[0] == window.findChild<QAction*>("syncPlan") &&
                    devices_menu->actions()[1] == window.findChild<QAction*>("deviceBackups"),
                "The Devices submenu does not list sync and backups");
        require(library_menu->title() == QStringLiteral("Library"),
                "The Library submenu does not follow the active language");
    }
    // "Podcast" is a menu bar entry of its own (iTunes); its commands come from the
    // reference's "Datei ▸ Podcasts ▸" (podsyncHeader.py:184-197), and the port's own
    // "Podcast-Abos anzeigen" dock toggle stays gone.
    {
        auto* podcast_menu = window.findChild<QMenu*>("podcastMenu");
        require(podcast_menu && window.findChild<QAction*>("podcastShow") == nullptr,
                "The podcast menu is missing (or offers a dead dock toggle)");
        auto* subscribe = window.findChild<QAction*>("podcastSubscribeAction");
        require(podcast_menu->actions().first() == subscribe &&
                    subscribe->text() == QStringLiteral("Subscribe to a new podcast…"),
                "The podcast menu does not start with adding a new subscription");
        QStringList order;
        for (auto* action : podcast_menu->actions())
            if (action->menu()) order << action->menu()->objectName();
            else if (!action->isSeparator()) order << action->objectName();
        require(order == QStringList{"podcastSubscribeAction", "podcastImport", "podcastRefreshAction", "podcastDownloadAction",
                                     "podcastDownloadsAction", "podcastFolderAction", "podcastSendAction",
                                     "podcastRemoveAction", "podcastApplyAction", "podcastViewMenu"},
                (QStringLiteral("The podcast menu order changed: ") + order.join(QStringLiteral(", ")))
                    .toStdString()
                    .c_str());
        require(window.findChild<QMenu*>("podcastViewMenu")->parentWidget() == podcast_menu,
                "The podcast presentation is not part of the podcast menu");
    }
    auto* device_menu = window.findChild<QMenu*>("deviceMenu");
    auto* tools_menu = window.findChild<QMenu*>("deviceToolsMenu");
    require(device_menu && tools_menu && tools_menu->parentWidget() == device_menu,
            "The iPod menu lacks its Management submenu");
    // The port has no "close all databases" entry any more (DESKTOP-PLAN.md §81).
    {
        auto* file_menu = window.findChild<QMenu*>("fileMenu");
        for (auto* action : file_menu->actions())
            require(!action->text().contains(QStringLiteral("schließen"), Qt::CaseInsensitive) &&
                        !action->text().contains(QStringLiteral("Close"), Qt::CaseInsensitive),
                    "The file menu still offers a close-all entry");
    }
    auto* local_views = window.findChild<QMenu*>("viewLocalMenu");
    auto* device_views = window.findChild<QMenu*>("viewDeviceMenu");
    require(local_views && device_views && local_views->actions().size() == 7 &&
                device_views->actions().size() == 7,
            "The view menu does not offer both libraries");
    // "iPod auswählen…" scans the machine, "Speicherverwaltung…" reports the sizes
    // of the open device and "Geräte-Backups…" lists its snapshots.
    require(window.findChild<QAction*>("selectDevice")->isEnabled() &&
                window.findChild<QAction*>("storageManagement")->isEnabled() &&
                window.findChild<QAction*>("deviceBackups")->isEnabled(),
            "The iPod menu does not offer the device scan, storage and backups");
    // Open the PC source through its navigation, rather than exposing the
    // shared device model by setting only the library page index.
    window.findChild<QPushButton*>("libraryLocal0")->click(); settle(window);
    // ── toolbar of the library page (localMusicBrowser.py:141-160) ─────────
    auto* library_filter = window.findChild<QLineEdit*>("libraryFilter");
    auto* library_view = window.findChild<QComboBox*>("libraryView");
    require(library_filter && library_view && library_view->count() == 4,
            "The library page lacks the search field or the view box");
    require(window.findChild<QPushButton*>("libraryRescan") == nullptr &&
                window.findChild<QPushButton*>("libraryEditTags") == nullptr &&
                window.findChild<QAction*>("libraryRescanAction") != nullptr &&
                window.findChild<QComboBox*>("librarySort") == nullptr,
            "Library maintenance commands are missing or still crowd the page toolbar");
    // localMusicBrowser.py:380-390: the library context menu carries its commands, and
    // the transfer entry is the access point for the reference's drop gesture
    // (app.py:3241-3327). The sidebar is the drop target of window_layout.py:72-81.
    require(window.findChild<QAction*>("libraryEditTagsAction") != nullptr &&
                window.findChild<QAction*>("libraryRemoveAction") != nullptr &&
                window.findChild<QAction*>("transferToIpodAction") != nullptr,
            "The library context menu is missing its commands");
    require(window.findChild<QWidget*>("sidebar")->acceptDrops(),
            "The sidebar does not accept drops");
    // The library search narrows the list by title (localMusicBrowser.py:212-220 with
    // MBGridView.setSearchFilter at :148-151); it is not the device page's search field.
    // The port used to mirror both fields into each other, so typing here started a
    // device query and filled that field.
    const auto unfiltered_rows = library_proxy->rowCount();
    require(unfiltered_rows > 0, "The library list is empty before the search");
    QStringList titles_before;
    for (int row = 0; row < unfiltered_rows; ++row)
        titles_before << library_proxy->index(row, 1).data().toString();
    const auto first_title = titles_before.value(0);
    // The device page's search field must keep its own text, whatever it was.
    const auto device_search_before = search->text();
    library_filter->setText(first_title);
    require(library_proxy->rowCount() >= 1 && search->text() == device_search_before,
            "The library search ran through the device search field");
    library_filter->setText("no such title");
    require(library_proxy->rowCount() == 0,
            "The library search does not narrow the list by title");
    library_filter->clear();
    require(library_proxy->rowCount() == unfiltered_rows,
            "Clearing the library search kept the list filtered");
    // The commands act on the selection of the view in front; the library page shows
    // the proxy, so copy, delete and the marked entries map back to the model
    // (podsyncHeader.py:169-311). Reading only the device table made them no-ops here.
    window.setPage(kPageLibrary);
    settle(window);
    library_table->setCurrentIndex(library_proxy->index(0, 0));
    settle(window);
    {
        const auto detail = QStringLiteral("page %1, selection %2, rows %3, delete %4")
                                .arg(window.currentPage())
                                .arg(library_table->selectionModel()->hasSelection() ? 1 : 0)
                                .arg(library_proxy->rowCount())
                                .arg(window.findChild<QAction*>("deleteSelection")->isEnabled() ? 1 : 0)
                                .toStdString();
        require(window.findChild<QAction*>("deleteSelection")->isEnabled(), detail.c_str());
    }
    window.findChild<QAction*>("copySelection")->trigger();
    require(QApplication::clipboard()->text().contains(first_title),
            "Copying a library selection copied nothing");
    search->clear();
    // The podcast page must offer a manual feed poll next to the dock button.
    // The podcast page must offer a manual feed poll next to the dock button.
    require(window.findChild<QPushButton*>("podcastPageRefresh") != nullptr,
            "The podcast page has no refresh button");
    // podsyncHeader.py:196-197: the downloads list and its folder are part of the menu.
    require(window.findChild<QAction*>("podcastDownloadsAction") != nullptr &&
                window.findChild<QAction*>("podcastFolderAction") != nullptr,
            "The podcast menu does not offer the downloads list and its folder");
    // The left pane lists the PC side only; the device categories are the right
    // sidebar's (podsyncShell.add_device_shortcuts). The local rows stay clickable
    // without an index: their page explains the missing PC library and offers to add
    // one (the device library is the right sidebar's business).
    auto* local_row = window.findChild<QPushButton*>("libraryLocal0");
    require(local_row && local_row->isEnabled() && local_row->text() == "Music",
            "The library pane does not follow the open source");
    require(window.findChild<QPushButton*>("libraryDevice0") == nullptr,
            "The left pane still repeats the device categories");
    // The right sidebar belongs to the iPod even while a PC index is open: its
    // "Musik" opens the device library. The PC index rows carry a local file path,
    // the iPod's rows do not - that is the difference the check needs (both sides
    // happen to have one music title here).
    require(sidebar->categoryButton(kSidebarMusicCategory)->isEnabled(),
            "The music category is locked although a device is open");
    // The reference has no device row: clearing the category is the device root, and a
    // click on "Musik" is what opens the iPod's music from there.
    sidebar->clearCategory();
    require(sidebar->selectedCategory() == kSidebarDeviceCategory,
            "Clearing the category left a row selected");
    auto* device_music = sidebar->categoryButton(kSidebarMusicCategory);
    window.activateWindow();
    require(QTest::qWaitForWindowActive(&window), "The navigation window did not become active");
    QTest::mouseClick(local_row, Qt::LeftButton); settle(window);
    require(has_sidebar_dot(local_row) && !has_sidebar_dot(device_music), "Missing or duplicate PC selection dot");
    QTest::mouseClick(device_music, Qt::LeftButton); settle(window);
    require(device_music->isChecked() && !local_row->isChecked(), "The category selection did not move to the iPod");
    const auto device_image = device_music->grab().toImage();
    require(has_sidebar_dot(device_music) && !has_sidebar_dot(local_row) &&
            device_image.pixelColor(0, device_image.height() / 2) != QColor(style::accent()),
            "The iPod selection did not replace the PC dot or still draws a side border");
    for (int i = 0; i < kSidebarCategoryCount; ++i) {
        auto* row = window.findChild<QPushButton*>(QStringLiteral("libraryLocal%1").arg(i));
        require(!has_sidebar_focus_border(row), qPrintable(QStringLiteral("Mouse navigation left a focus border on %1").arg(row->objectName())));
    }
    QTest::mouseClick(local_row, Qt::LeftButton); settle(window);
    local_row->setFocus(Qt::OtherFocusReason);
    QTest::keyClick(local_row, Qt::Key_Tab);
    require(pc_podcasts->hasFocus() && has_sidebar_focus_border(pc_podcasts) && local_row->isChecked(),
            "Tab did not visibly focus the next PC category independently of the selection");
    QTest::mouseClick(device_music, Qt::LeftButton); settle(window);
    require(!has_sidebar_focus_border(pc_podcasts) && !has_sidebar_focus_border(device_music),
            "Mouse navigation retained a keyboard focus border on a sidebar category");
    const auto* shown = window.trackModel()->track(0);
    require(window.currentPage() == kPageDevice && shown != nullptr && !shown->local_path &&
                window.findChild<QLabel*>("viewTitle")->text() == "Music",
            "The sidebar showed the PC library instead of the iPod's music");
    // The category tree is navigation state, not a column of the view. Showing it put
    // a second column labelled with the database file name next to the list.
    require(!window.findChild<QTreeView*>("sourceTree")->isVisible() &&
                !window.findChild<QTreeView*>("pcSourceTree")->isVisible(),
            "A source tree appeared next to the device list");
    // The sidebar's "Playlists" row opens the device's playlist instead of the whole
    // library. Only a device with real playlists shows the difference, so the row's
    // behaviour is checked by hand (the fixture's playlist is empty).
    require(window.findChild<QPushButton*>("sidebarCategory6") != nullptr &&
                window.findChild<QPushButton*>("sidebarCategory6")->isEnabled(),
            "The playlists row is missing");
    window.setPage(kPageDevice);
        table->setCurrentIndex(table->model()->index(0, 0)); settle(window);
        require(remove_action->isEnabled(), "A selected device track cannot be removed");
        require(window.findChild<QAction*>("deleteSelection")->isEnabled(),
                "A selected device track does not offer deleting the selection");
        require(!playlist_add->isEnabled() && !playlist_remove->isEnabled(),
                "A device view offered local playlist editing");
        require(!playback_play->isEnabled(), "A device view offered local playback");
        require(!window.findChild<QAction*>("indexRemove")->isEnabled(),
                "A device view offered PC index removal");
        // The dock never opens by itself: the reference has one podcast browser and
        // it is a page. Connecting a device must not stack a second button row and
        // two more tables under the track list.
        require(!dock->isVisible(), "The podcast pane opened without being asked for");
        // The pane lists the device's catalogue: the subscription the fixture wrote and
        // the show the device carries without one (its podcast track "Track 2", album
        // "Album"). Nothing was invented - the derived show has no feed address.
        require(feed_table->model()->rowCount() == 2,
                qPrintable(QStringLiteral("The device catalogue lists %1 shows instead of the "
                                          "subscription and the show it carries")
                               .arg(feed_table->model()->rowCount())));
        require(episode_table->model()->rowCount() == 3,
                "The stored episodes are missing from the pane");
        // The reference keeps one action button in its podcast toolbar
        // (localPodcastBrowser.py:59-89); the rest lives in the menu, which the page
        // tree feeds because its selection moves the dock's tables.
        require(window.findChild<QPushButton*>("podcastPageSubscribe")->isEnabled() &&
                    window.findChild<QPushButton*>("podcastPageDownload") == nullptr,
                "The podcast page carries actions the reference keeps in the menu");
        // "Nur ungespielte Folgen" hides the episode with a listening history
        // (localPodcastBrowser.py:53-55, :211-212).
        auto* unplayed = window.findChild<QAction*>("podcastUnplayed");
        require(unplayed && unplayed->isEnabled(), "The unplayed filter is not offered");
        unplayed->setChecked(true); settle(window);
        require(episode_table->model()->rowCount() == 2,
                "The unplayed filter did not hide the listened episode");
        unplayed->setChecked(false); settle(window);
        require(episode_table->model()->rowCount() == 3,
                "The unplayed filter did not restore the list");
        // "Zähler bei Podcastreihen" (podsyncHeader.py:208-214): the last column
        // counts unheard episodes or episodes that are not on the device.
        auto* badge_unplayed = window.findChild<QAction*>("podcastBadgeUnplayed");
        auto* badge_transferred = window.findChild<QAction*>("podcastBadgeNotTransferred");
        require(badge_unplayed && badge_transferred, "The badge modes are missing");
        require(feed_table->model()->index(0, 4).data().toString() == "2 unplayed episodes",
                "The unheard counter is wrong");
        badge_transferred->trigger(); settle(window);
        require(feed_table->model()->index(0, 4).data().toString() == "3 not on this iPod",
                "The device counter is wrong");
        {
            QFile stored(window.findChild<QLabel*>("settingsPath")->text());
            require(stored.open(QIODevice::ReadOnly), "The settings file vanished");
            const auto document = QJsonDocument::fromJson(stored.readAll()).object();
            require(document.value("podsync_podcast_badge").toString() == "not_transferred",
                    "The badge mode was not stored");
        }
        badge_unplayed->trigger(); settle(window);
        require(feed_table->model()->index(0, 4).data().toString() == "2 unplayed episodes",
                "The counter did not return to the unheard mode");
        // "Neueste Podcasts" sorts the episodes by date, "Podcastreihen" keeps the
        // feed's own order (podsyncHeader.py:201-202).
        auto* latest = window.findChild<QAction*>("podcastLatest");
        auto* series = window.findChild<QAction*>("podcastSeries");
        require(latest && series && latest->isEnabled() && series->isEnabled(),
                "The podcast presentations are missing");
        latest->trigger(); settle(window);
        require(latest->isChecked() && !series->isChecked(),
                "The presentation entries are not exclusive");
        require(episode_table->model()->index(0, 0).data().toString() == "Folge 2",
                "The newest episode is not first");
        series->trigger(); settle(window);
        require(series->isChecked() && !latest->isChecked(),
                "The presentation entries kept both modes checked");
        require(episode_table->model()->index(0, 0).data().toString() == "Folge 1",
                "The feed order was not restored");
        const auto podcast_hint = [&window] {
            return window.findChild<QLabel*>("podcastPageHint")->text();
        };
        require(podcast_hint().contains("Gerät") || podcast_hint().contains("device"),
                "The podcast page does not name the device's catalogue");
        // The dock's feed list shows the show artwork in its first column
        // (podcastTree.py:188-194). The fixture has no artwork file, so the port must
        // not invent one - the role stays empty.
        require(feed_table->model()->data(feed_table->model()->index(0, 0), Qt::DecorationRole)
                    .value<QIcon>().isNull(),
                "A feed without artwork invented a picture");
        window.findChild<QPushButton*>("sidebarCategory1")->click(); settle(window);
        // The device page keeps "Auf diesem PC" as its sidebar; the device's shows and
        // episodes are the content area's plain list. The feed poll sits under that list.
        require(window.findChild<QStackedWidget*>("libraryPaneStack")->currentIndex() == 0,
                "The device podcast page does not keep the category sidebar");
        // The podcast page shows the same catalogue as a grouped tree: one show
        // row whose three episodes appear when it is expanded (podcastTree.py).
        auto* page_tree = window.findChild<QTreeView*>(QStringLiteral("podcastPageTree"));
        require(page_tree != nullptr && page_tree->model() != nullptr,
                "The podcast page tree is missing");
        require(page_tree->model()->rowCount() == 2,
                "The podcast page does not list the subscription and the show the device carries");
        // Both sources share the artwork path. Missing artwork remains an empty
        // icon; the delegate supplies its neutral podcast symbol, not a fake cover.
        require(page_tree->model()->index(0, 0).data(Qt::DecorationRole).isValid(),
                "The iPod podcast view does not support the same cover gutter as the PC view");
        {
            auto* search = window.findChild<QLineEdit*>("podcastFilter");
            require(search && search->isVisible(), "The iPod podcast view has no visible search field");
            window.findChild<QAction*>("findInView")->trigger();
            require(window.focusWidget() == search, "Find does not focus the search of the active podcast view");
            search->setText("there is no matching episode");
            QElapsedTimer timer; timer.start();
            while (timer.elapsed() < 240) { QApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(1); }
            require(page_tree->model()->rowCount() == 0, "The real iPod podcast search did not filter its view");
            search->clear(); timer.restart();
            while (timer.elapsed() < 240) { QApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(1); }
            require(page_tree->model()->rowCount() > 0, "Clearing the real iPod podcast search lost its catalogue");
        }
        // Nothing on the device page is paged or polled: the device holds a finite number
        // of episodes, so the page lists all of them at once, offers no "Mehr laden"/
        // "alle Folgen laden" and no feed poll (that one belongs to the PC's list).
        {
            auto* model = static_cast<PodcastTreeModel*>(page_tree->model());
            require(model->episodeLimit() == 0,
                    qPrintable(QStringLiteral("The device page keeps a %1-episode page")
                                   .arg(model->episodeLimit())));
            auto* more = window.findChild<QPushButton*>("podcastMoreEpisodes");
            auto* all = window.findChild<QPushButton*>("podcastAllEpisodes");
            auto* poll = window.findChild<QPushButton*>("podcastPageRefresh");
            require(more && all && poll && !more->isVisible() && !all->isVisible() &&
                        !poll->isVisible(),
                    qPrintable(QStringLiteral("The device page still offers paging or the feed "
                                              "poll (more %1, all %2, poll %3 in %4)")
                                   .arg(more && more->isVisible() ? 1 : 0)
                                   .arg(all && all->isVisible() ? 1 : 0)
                                   .arg(poll && poll->isVisible() ? 1 : 0)
                                   .arg(poll && poll->parentWidget()
                                            ? poll->parentWidget()->objectName()
                                            : QStringLiteral("<none>"))));
        }
        // Device presentation choices live in the menu; the PC-only mode pills
        // stay hidden. Downloaded lists the episodes already on this iPod.
        {
            auto* loaded_button = window.findChild<QPushButton*>("podcastModeLoaded");
            auto* shows_button = window.findChild<QPushButton*>("podcastModeShows");
            auto* loaded_action = window.findChild<QAction*>("podcastLoaded");
            require(loaded_button && shows_button && !loaded_button->isVisible() &&
                        loaded_action && loaded_action->isEnabled(),
                    "The device does not offer its downloaded view through the menu");
            auto* model = static_cast<PodcastTreeModel*>(page_tree->model());
            loaded_action->trigger();
            settle(window);
            require(model->presentation() == PodcastPresentation::loaded,
                    "The downloaded view did not switch the list");
            require(loaded_action->isChecked() && !series->isChecked(),
                    "The downloaded menu item does not mark the active view");
            const auto loaded_row =
                model->data(model->index(0, 0), PodcastTreeModel::ShowTitleRole).toString();
            require(model->rowCount() > 0 && !loaded_row.isEmpty(),
                    "The downloaded view lists no episode of the device");
            series->trigger();
            settle(window);
            require(model->presentation() == PodcastPresentation::shows,
                    "The series view did not come back");
        }
        // The device list fills the content area as well.
        {
            auto* podcast_page = window.findChild<QWidget*>(QStringLiteral("pagePodcasts"));
            std::cout << "device podcast page " << podcast_page->width() << 'x'
                      << podcast_page->height() << ", list " << page_tree->width() << 'x'
                      << page_tree->height() << '\n';
            require(page_tree->height() >= podcast_page->height() - 220,
                    qPrintable(QStringLiteral("The device podcast list does not fill the page: "
                                              "tree %1x%2, page %3x%4")
                                   .arg(page_tree->width()).arg(page_tree->height())
                                   .arg(podcast_page->width()).arg(podcast_page->height())));
        }
        // The list fills the content area. A trailing stretch used to share the remaining
        // height with the tree, so the episodes ended in the middle of the page and the
        // lower half stayed empty.
        {
            auto* podcast_page = window.findChild<QWidget*>(QStringLiteral("pagePodcasts"));
            require(podcast_page && page_tree->isVisible(),
                    "The podcast list is not shown on the podcast page");
            const auto tree_width = page_tree->width(), tree_height = page_tree->height();
            const auto page_width = podcast_page->width(), page_height = podcast_page->height();
            // Title, hint, toolbar, status row and margins take ~150 px plus the
            // page's own margins; a list that only reaches the middle of the page
            // (239 px in 622) fails here.
            const int margin = style::design::PAGE_MARGIN;
            require(tree_width >= page_width - 2 * margin && tree_height >= page_height - 220 - 2 * margin,
                    qPrintable(QStringLiteral("The podcast list does not fill the page: tree "
                                              "%1x%2, page %3x%4")
                                   .arg(tree_width).arg(tree_height).arg(page_width)
                                   .arg(page_height)));
            // Keeps the measured layout in the test log: the regression above is only
            // visible as a number, not as a broken invariant.
            std::cout << "podcast page " << page_width << 'x' << page_height << ", list "
                      << tree_width << 'x' << tree_height << '\n';
        }
        const auto show_row = page_tree->model()->index(0, 0);
        // The pane's pick opens the show with its newest page of episodes, so the three
        // stored rows are materialised already; a show with more episodes keeps
        // canFetchMore true and continues with "Mehr laden".
        page_tree->expand(show_row);
        settle(window);
        // The view fetches the children when its deferred layout runs; ask the
        // model too, so the check does not depend on painting.
        page_tree->model()->fetchMore(show_row);
        require(page_tree->model()->rowCount(show_row) == 3,
                "The podcast page does not list the stored episodes");
        // "Nur ungespielte Folgen" switches the page to the flat "Ungespielt" card
        // list: one row per unheard episode, with the table columns replaced by the
        // card (show name, date, notes, length inside the row).
        auto* unplayed_view = window.findChild<QAction*>("podcastUnplayed");
        require(unplayed_view && unplayed_view->isEnabled(),
                "The unplayed view is not offered on the page");
        // The derived show is the second row: the device's own podcast track, whose
        // show name is the album field. It carries no artwork and no feed address.
        {
            const auto derived_row = page_tree->model()->index(1, 0);
            require(page_tree->model()->data(derived_row).toString() == QStringLiteral("Album"),
                    qPrintable(QStringLiteral("The device show is not named: ") +
                               page_tree->model()->data(derived_row).toString()));
        }
        unplayed_view->setChecked(true); settle(window);
        require(page_tree->model()->rowCount() == 3,
                "The unplayed view did not switch the page tree to the flat list");
        require(page_tree->isColumnHidden(1) && page_tree->isColumnHidden(2) &&
                    page_tree->isColumnHidden(3),
                "The unplayed card still shows the table columns");
        unplayed_view->setChecked(false); settle(window);
        require(page_tree->model()->rowCount() == 2,
                "The grouped tree did not return after leaving the unplayed view");
        // The window is in English here, so the stored state is shown as such.
        require(episode_table->model()->index(0, 3).data().toString() == "downloaded",
                "The episode status is not shown");
        // Typing in the search field must not rebuild the podcast catalogue. The publish
        // path used to run the whole retranslate() per keystroke - sidebar re-selection,
        // photo page, podcast reconcile, window title - which made every text in the
        // window flicker. A filter change of the same source now only touches the list,
        // its count line, the heading and the actions.
        auto* device_search = window.findChild<QLineEdit*>(QStringLiteral("librarySearch"));
        require(device_search != nullptr, "The device page has no search field");
        int podcast_resets = 0;
        const auto reset_connection = QObject::connect(
            page_tree->model(), &QAbstractItemModel::modelReset, [&podcast_resets] { ++podcast_resets; });
        device_search->setText(QStringLiteral("x"));
        {
            QElapsedTimer typing;
            typing.start();
            do {
                QApplication::processEvents(QEventLoop::AllEvents, 20);
                QThread::msleep(2);
            } while (typing.elapsed() < 600);
        }
        settle(window);
        QObject::disconnect(reset_connection);
        device_search->clear();
        settle(window);
        require(podcast_resets == 0, "A search keystroke rebuilt the podcast catalogue");

        require(window.findChild<QPushButton*>("podcastSettings")->isEnabled(),
                "A device subscription does not offer the storage settings");
        require(window.findChild<QPushButton*>("podcastApply")->isEnabled(),
                "A device subscription does not offer applying the storage rules");
        // "Podcast-Reiheneinstellungen" (podsyncHeader.py:54-55, :198-199) toggles the
        // settings strip of the selected show - the reference has neither a dialog nor a
        // view of its own for it. The page strip belongs to the PC catalogue, the dock's
        // to the device's.
        auto* page_strip = window.findChild<QFrame*>(QStringLiteral("podcastFeedSettings"));
        auto* dock_strip = window.findChild<QFrame*>(QStringLiteral("podcastDockFeedSettings"));
        require(page_strip != nullptr && page_strip->isHidden() && dock_strip != nullptr &&
                    dock_strip->isHidden(),
                "The settings strips must start hidden");
        auto* row_settings = window.findChild<QAction*>(QStringLiteral("podcastRowSettings"));
        require(row_settings != nullptr && row_settings->isEnabled(),
                "An open subscription must offer its show settings");
        row_settings->setChecked(true);
        settle(window);
        require(!page_strip->isHidden() &&
                    window.findChild<QStackedWidget*>(QStringLiteral("centralStack"))->currentIndex() ==
                        kPagePodcasts,
                "The entry does not show the settings strip on the podcast page");
        window.setPage(kPageDevice);
        settle(window);
        // The dock's strip edits the device's show and saves at once (:2012-2017).
        window.findChild<QPushButton*>("podcastSettings")->click();
        settle(window);
        require(!dock_strip->isHidden(), "The dock button does not show the device strip");
        require(dock_strip->findChild<QSpinBox*>(QStringLiteral("podcastDockFeedSettings/slots"))->value() == 3 &&
                    dock_strip->findChild<QComboBox*>(QStringLiteral("podcastDockFeedSettings/fill"))
                            ->currentData().toString() == "newest" &&
                    dock_strip->findChild<QComboBox*>(QStringLiteral("podcastDockFeedSettings/clearOlder"))
                            ->currentData().toString() == "never",
                "The strip does not show the stored show settings");
        dock_strip->findChild<QSpinBox*>(QStringLiteral("podcastDockFeedSettings/slots"))->setValue(7);
        settle(window);
        require(load_subscriptions(fs_path(device)).front().episode_slots == 7,
                "A change in the strip was not stored");
        window.findChild<QPushButton*>("podcastSettings")->click();
        settle(window);
        require(dock_strip->isHidden(), "The dock button does not hide the strip again");
        // The device pass cleaned up the path whose file is gone.
        require(episode_table->model()->index(2, 3).data().toString() == "not downloaded",
                "A missing download was not reconciled with the device");
        require(subscribe->isEnabled(), "Subscribing must be possible on an open device");
        // The device pass stored what it cleaned up, and nothing else.
        const auto after = load_subscriptions(fs_path(device));
        require(after.size() == 1, "The pane lost the subscription");
        require(after[0].episodes.size() == 2, "The cleaned-up episode is still stored");
        require(after[0].episodes[0].downloaded_path == local.toStdString(),
                "The existing download was not stored");
        // The device row shows the iPod's catalogue, the PC row the PC's
        // (sidebar.py:1062 vs podsyncHeader.py:70).
        window.findChild<QPushButton*>("libraryLocal1")->click(); settle(window);
        require(window.currentPage() == kPagePodcasts && podcast_hint().contains("PC"),
                "The PC podcast row opened the device catalogue");
        window.findChild<QPushButton*>("sidebarCategory1")->click(); settle(window);
        require(window.currentPage() == kPagePodcasts &&
                    (podcast_hint().contains("Gerät") || podcast_hint().contains("device")),
                "The sidebar's podcast row opened the PC catalogue");
        // The View menu's "Auf diesem iPod" rows open the category and mark the
        // sidebar row (podsyncHeader.py:71, library_navigation.py:54-57/75-76). The
        // Podcasts entry used to fall through to the plain device page.
        window.findChild<QAction*>("viewDevice0")->trigger(); settle(window);
        require(window.currentPage() == kPageDevice &&
                    sidebar->selectedCategory() == kSidebarMusicCategory,
                "The device menu does not follow or mark its category");
        window.findChild<QAction*>("viewDevice1")->trigger(); settle(window);
        require(window.currentPage() == kPagePodcasts,
                "The device menu's Podcasts entry did not open the podcast page");
        require(sidebar->selectedCategory() == kSidebarPodcastCategory,
                "The device menu's Podcasts entry did not mark the sidebar row");
        require(podcast_hint().contains("Gerät") || podcast_hint().contains("device"),
                "The device menu's Podcasts entry opened the PC catalogue");
        // Page and category survive a rebuild (app.py:1212-1217): with a device the row
        // was really clicked, so its selection belongs to the state.
        window.setEnglish(false); settle(window);
        require(window.currentPage() == kPagePodcasts, "A language switch dropped the page");
        require(sidebar->selectedCategory() == kSidebarPodcastCategory,
                "A language switch dropped the category");
        window.setEnglish(true); settle(window);
        // The card of the reference: cover, both meters, the technical rows and the
        // command group follow the open device (sidebar.py:159-320, :970-1021). The
        // window speaks English here, so the meters use its wording.
        require(sidebar->ejectAvailable() &&
                    window.findChild<QPushButton*>("sidebarEject")->isEnabled(),
                "The card's eject button is not enabled for the open device");
        require(window.findChild<QWidget*>("sidebarCapacity")->isVisible(),
                "The storage block of the card stays hidden");
        require(window.findChild<QLabel*>("sidebarStorageValue")->text().contains("GB free"),
                "The storage value does not quote the free space (sidebar.py:731)");
        require(window.findChild<QLabel*>("sidebarDatabaseValue")->text().contains("% used"),
                "The database meter of the card is missing (sidebar.py:815)");
        require(sidebar->technicalValue("Model #") == "MA623",
                "The technical details do not list the canonical model number");
        require(sidebar->technicalValue("DB Limit") == "32.0 MB",
                "The technical details do not list the reference's database limit");
        require(sidebar->technicalValue("FW GUID").contains("0011223344556677"),
                "The technical details do not list the FireWire GUID");
        require(!window.findChild<QScrollArea*>("sidebarTechDetails")->isVisible(),
                "The technical details start expanded (sidebar.py:343)");
        // Reading a PC music folder must not look like a disconnect: the iPod stays
        // mounted, so the browser keeps the catalogue it shows (syncPodcasts).
        window.openHostIndex(host); settle(window);
        require(podcast_hint().contains("Gerät") || podcast_hint().contains("device"),
                "Reading a music folder replaced the device catalogue");
        // The PC row still opens the PC's own file afterwards.
        window.findChild<QPushButton*>("libraryLocal1")->click(); settle(window);
        require(podcast_hint().contains("PC"),
                "The PC row no longer opens the PC catalogue after a folder read");
        QDir(device).removeRecursively();
    }

    // ── Podcast tree rows: the notes belong to the episode row ───────────────
    {
        // podcastShowDelegate.py:52-59 paints the title on the first line and the show
        // notes on the second; a row below the episode exists only when the notes say
        // more than the title (podcastTree.py:159-182). Without this the port repeated
        // the episode name below the episode whenever a feed repeats its title.
        PodcastFeed feed;
        feed.title = "Sendung";
        PodcastEpisode repeated_episode, detailed_episode;
        repeated_episode.title = "Folge 1";
        repeated_episode.description = "<p>Folge 1</p>";
        detailed_episode.title = "Folge 2";
        detailed_episode.description = "<p>Mehr als der Titel sagt.</p>";
        feed.episodes = {repeated_episode, detailed_episode};
        PodcastTreeModel model;
        model.replace({feed});
        QTreeView view;
        view.setItemDelegate(new PodcastRowDelegate(&view));
        view.setModel(&model);
        const auto show = model.index(0, 0);
        model.fetchMore(show);
        require(model.rowCount(show) == 2, "The tree hides the stored episodes");
        const auto row_of = [&](const QString& title) {
            for (int row = 0; row < model.rowCount(show); ++row) {
                const auto candidate = model.index(row, 0, show);
                if (candidate.data().toString() == title) return candidate;
            }
            return QModelIndex{};
        };
        const auto repeated = row_of(QStringLiteral("Folge 1"));
        require(model.data(repeated, PodcastTreeModel::DescriptionRole).toString() == "Folge 1",
                "The episode row does not carry its notes");
        require(!model.hasChildren(repeated),
                "Notes that repeat the title still open a row below the episode");
        const auto episode_height = view.sizeHintForIndex(repeated).height();
        require(episode_height >= 2 * view.fontMetrics().height() + 4 &&
                    episode_height < 2 * view.fontMetrics().height() + 16,
                "The compact episode row must fit two lines with modest padding");
        const auto detailed = row_of(QStringLiteral("Folge 2"));
        require(model.hasChildren(detailed),
                "Notes that say more than the title are not expandable");
        model.fetchMore(detailed);
        require(model.rowCount(detailed) == 1 &&
                    model.index(0, 0, detailed).data().toString() == "Mehr als der Titel sagt.",
                "The full notes are not readable below the episode");
        // The show's artwork reaches the row (podcastTree.py:176/:188-194); an episode
        // shows the icon of its show.
        QTemporaryDir artwork_dir;
        const auto picture = artwork_dir.path() + "/cover.png";
        {
            QImage image(8, 8, QImage::Format_RGB32);
            image.fill(Qt::red);
            require(image.save(picture), "Cannot write the artwork fixture");
        }
        feed.artwork_path = picture.toStdString();
        feed.episodes = {repeated_episode};
        model.replace({feed});
        model.artwork_for = [](const PodcastFeed& entry) {
            const QPixmap pixmap(QString::fromStdString(entry.artwork_path));
            return pixmap.isNull() ? QIcon{} : QIcon(pixmap);
        };
        const auto show_with_art = model.index(0, 0);
        require(!model.data(show_with_art, Qt::DecorationRole).value<QIcon>().isNull(),
                "The show artwork does not reach the row");
        model.fetchMore(show_with_art);
        require(!model.data(model.index(0, 0, show_with_art), Qt::DecorationRole)
                     .value<QIcon>()
                     .isNull(),
                "The episode row does not carry the show's artwork");
    }

    // ── Layout invariant of the whole visible window ───────────────────────
    // A label or button that is smaller than its own `sizeHint()` cuts its text,
    // and a wrapping label whose height is below `heightForWidth()` does the same.
    // Both are invisible in the running app: nothing warns, the text simply loses
    // its end. The walk below turns that class of defect into a failing test; the
    // `ui-shots` developer tool runs the same comparison and names the path.
    window.resize(1200, 800);
    for (int i = 0; i < 20; ++i) QApplication::processEvents(QEventLoop::AllEvents, 20);
    // Columns fit when possible; narrow layouts keep readable headers and offer
    // horizontal scrolling rather than squeezing duration/date cells to 44 px.
    {
        window.setPage(kPageLibrary);
        for (int i = 0; i < 10; ++i) QApplication::processEvents(QEventLoop::AllEvents, 20);
        auto* list = window.findChild<QTableView*>(QStringLiteral("libraryTable"));
        require(list != nullptr && list->model() != nullptr, "The library list is missing");
        int sum = 0;
        QString layout;
        for (int column = 0; column < list->model()->columnCount(); ++column) {
            sum += list->columnWidth(column);
            layout += QStringLiteral("%1 ").arg(list->columnWidth(column));
        }
        const auto message = QStringLiteral("The library columns run past the visible list (%1 > %2: %3)")
                                 .arg(sum)
                                 .arg(list->viewport()->width())
                                 .arg(layout)
                                 .toStdString();
        require(sum <= list->viewport()->width() + 4 ||
                    (list->horizontalScrollBar()->maximum() > 0 && list->horizontalScrollBar()->isVisible()),
                message.c_str());
    }
    {
        QStringList squeezed;
        const auto visit = [&](auto&& self, QWidget* widget) -> void {
            const auto* label = qobject_cast<QLabel*>(widget);
            const auto* button = qobject_cast<QPushButton*>(widget);
            const auto* check = qobject_cast<QCheckBox*>(widget);
            const auto text = label != nullptr ? label->text()
                            : button != nullptr ? button->text()
                            : check != nullptr ? check->text() : QString{};
            if (widget->isVisible() && !text.isEmpty() && widget->width() > 0) {
                const auto hint = widget->sizeHint();
                QString problem;
                if (label != nullptr && label->wordWrap()) {
                    const auto needed = label->heightForWidth(widget->width());
                    if (needed > widget->height() + 2)
                        problem = QStringLiteral("height %1 < %2").arg(widget->height()).arg(needed);
                } else if (hint.width() > widget->width() + 2 || hint.height() > widget->height() + 2) {
                    problem = QStringLiteral("%1x%2 < hint %3x%4")
                                  .arg(widget->width()).arg(widget->height())
                                  .arg(hint.width()).arg(hint.height());
                }
                if (!problem.isEmpty()) {
                    const auto name = widget->objectName().isEmpty()
                                          ? QString::fromLatin1(widget->metaObject()->className())
                                          : widget->objectName();
                    squeezed << name + QStringLiteral(" (") + problem + QStringLiteral(")");
                }
            }
            for (auto* child : widget->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
                self(self, child);
        };
        // Every page, not only the one on top: a stack page that is never shown is
        // never measured either, and that is exactly where a squeezed label hides.
        for (const auto page : {kPageDevice, kPageLibrary, kPageSync, kPagePhotos,
                                kPageSettings, kPagePodcasts}) {
            window.setPage(page);
            for (int i = 0; i < 10; ++i) QApplication::processEvents(QEventLoop::AllEvents, 20);
            visit(visit, &window);
        }
        const auto message = std::string("A visible text is cut off: ") +
                             squeezed.join(QStringLiteral(", ")).toStdString();
        require(squeezed.isEmpty(), message.c_str());
    }
    // settings_schema.py:271-272: the size of the window is stored on the way out.
    window.resize(1024, 704);
    // §94/§95: the device's podcast page belongs to the iPod even while a PC collection is
    // on screen. It lists the shows the device carries without a subscription, and with
    // every episode materialised it offers neither "Mehr laden" nor "Alle Folgen laden".
    {
        const auto root = temporary.path() + "/iPod_Control";
        require(QDir().mkpath(root + "/iTunes") && QDir().mkpath(root + "/iOpenPodPodcasts"),
                "Cannot create the device tree");
        const auto device_db = root + "/iTunes/iTunesDB";
        require(QFile::copy(file, device_db), "Cannot copy the device database");
        {
            QFile subscriptions(root + "/iOpenPodPodcasts/subscriptions.json");
            require(subscriptions.open(QIODevice::WriteOnly), "Cannot write subscriptions.json");
            subscriptions.write(R"({"version":1,"feeds":[{"feed_url":"https://example.invalid/t.xml","title":"Testshow","episodes":[]}]})");
        }
        // The PC index keeps the shown collection while the iPod becomes a destination.
        const auto host_index = temporary.path() + "/host-index.sqlite3";
        host_fixture::write(host_index, {
            {"PC Track 1", "Band", "Album", {}, 1000},
            {"PC Track 2", "Band", "Album", {}, 2000},
            {"PC Track 3", "Autor", "Buch", {}, 3000, false, true}});
        window.openHostIndex(host_index); settle(window);
        auto* books = window.findChild<QPushButton*>("libraryLocal2");
        books->click(); settle(window);
        auto* library = window.findChild<QTableView*>("libraryTable");
        auto* filter = window.findChild<QLineEdit*>("libraryFilter");
        filter->setText("PC Track 3");
        library->selectRow(0);
        const QPersistentModelIndex selected(library->currentIndex());
        const auto verify_pc = [&] {
            require(window.currentPage() == kPageLibrary && books->isChecked() &&
                    filter->text() == "PC Track 3" && selected.isValid() && library->currentIndex() == selected &&
                    window.trackModel()->rowCount() == 1 && window.trackModel()->track(0)->title == "PC Track 3" &&
                    window.findChild<QAction*>("transferToIpodAction")->isEnabled(),
                    "Attaching an iPod replaced the filtered PC selection or left transfers unavailable");
        };
        window.selectDeviceDatabase(device_db); settle(window);
        verify_pc();
        window.findChild<QAction*>("rescanDevice")->trigger(); settle(window);
        verify_pc();
        window.selectDeviceDatabase(device_db + ".absent"); settle(window);
        require(!window.lastError().isEmpty(), "A missing iPod database was accepted");
        verify_pc();
        filter->clear();
        window.findChild<QPushButton*>("libraryLocal0")->click(); settle(window);
        library->selectAll();
        auto* send = window.findChild<QAction*>("transferToIpodAction");
        require(send->isEnabled() && send->text().contains("2"), "The transfer command lost the music selection");
        bool both_songs = false;
        QTimer::singleShot(0, &window, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                both_songs = box->detailedText().contains("PC Track 1") && box->detailedText().contains("PC Track 2");
                box->reject();
            }
        });
        send->trigger();
        require(both_songs, "The music selection did not reach a single transfer preview");
        // The iPod's "Podcasts" row of the sidebar (the same click the user makes).
        window.findChild<QPushButton*>("sidebarCategory1")->click(); settle(window);
        auto* tree_view = window.findChild<QTreeView*>("podcastPageTree");
        require(tree_view && tree_view->model() != nullptr, "The podcast page tree is missing");
        QStringList titles;
        for (int row = 0; row < tree_view->model()->rowCount(); ++row)
            titles << tree_view->model()->index(row, 0).data().toString();
        require(titles.contains(QStringLiteral("Testshow")) &&
                    titles.contains(QStringLiteral("Album")),
                qPrintable(QStringLiteral("The device page does not list the shows it carries "
                                          "(%1)")
                               .arg(titles.join(QStringLiteral(", ")))));
        auto* more = window.findChild<QPushButton*>("podcastMoreEpisodes");
        auto* all = window.findChild<QPushButton*>("podcastAllEpisodes");
        require(more && all && !more->isVisible() && !all->isVisible(),
                "The device podcast page still offers the paging buttons");
        // The poll button doubles as the progress bar of the run it starts: it names the
        // share and the running time, and returns to its label when the run ends.
        auto* poll = window.findChild<QPushButton*>("podcastPageRefresh");
        require(poll && poll->property("progressPerMille").toInt() == -1,
                "The feed poll reports progress without a run");
        poll->click();
        window.findChild<QPushButton*>("libraryLocal1")->click();
        require(window.findChild<QStackedWidget*>("libraryPaneStack")->currentIndex() == 0,
                "A pending device refresh exposed the PC podcast pane");
        require(poll->property("progressPerMille").toInt() >= 0 &&
                    poll->text().contains(QStringLiteral("/1")),
                qPrintable(QStringLiteral("The feed poll shows no progress (%1, '%2')")
                               .arg(poll->property("progressPerMille").toInt())
                               .arg(poll->text())));
        // The feed cannot be reached (example.invalid), so the run ends quickly.
        for (int wait = 0; wait < 400 && poll->property("progressPerMille").toInt() != -1; ++wait) {
            QApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(5);
        }
        require(poll->property("progressPerMille").toInt() == -1 &&
                    (poll->text() == QStringLiteral("Aktualisieren") ||
                     poll->text() == QStringLiteral("Refresh")),
                qPrintable(QStringLiteral("The feed poll kept its progress ('%1')")
                               .arg(poll->text())));
    }
    // ── the device's playlists are a list, not one auto-opened playlist ────────
    // playlistBrowser.py:1795-1815: the reference's playlist browser puts every playlist
    // of the device in a list panel beside the track list. The port opened whichever
    // playlist its hidden category tree listed first, so the other playlists of an iPod
    // stayed unreachable (reported for a device with four of them).
    {
        {
            // A device tree of its own: the device page only opens categories of a
            // database that sits in an iPod_Control folder (deviceRootOf).
            require(QDir().mkpath(playlists_device + "/iPod_Control/iTunes"),
                    "Cannot create the playlist device");
            QFile out(playlists_device + "/iPod_Control/iTunes/iTunesDB");
            require(out.open(QIODevice::WriteOnly), "Cannot create the playlist fixture");
            const auto bytes = database(5, {"Letzte Musik", "Letzte Podcasts", "Oft gespielt"});
            require(out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()) ==
                        static_cast<qint64>(bytes.size()),
                    "The playlist fixture write failed");
        }
        window.openDatabase(playlists_device + "/iPod_Control/iTunes/iTunesDB"); settle(window);
        window.findChild<QPushButton*>("sidebarCategory6")->click(); settle(window);
        auto* list = window.findChild<QListWidget*>("devicePlaylists");
        require(list && list->isVisible() && window.findChild<QWidget*>("sidebar")->isAncestorOf(list),
                "The device page shows no playlist list");
        QStringList names;
        for (int row = 0; row < list->count(); ++row)
            if (list->item(row)->data(Qt::UserRole).isValid()) names << list->item(row)->text();
        require(names == QStringList({"Manual", "Letzte Musik", "Letzte Podcasts", "Oft gespielt"}),
                qPrintable(QStringLiteral("The device's playlist list shows '%1'")
                               .arg(names.join(QStringLiteral("', '")))));
        require(list->currentItem() != nullptr &&
                    list->currentItem()->text() == QStringLiteral("Manual") &&
                    window.findChild<QLabel*>("viewTitle")->text() == QStringLiteral("Manual"),
                "The playlist list did not open the first playlist");
        for (const bool edit : {false, true}) {
            bool inspected = false;
            QTimer::singleShot(0, &window, [&] {
                auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* members = dialog->findChild<QListWidget*>("devicePlaylistMembers");
                auto* name = dialog->findChild<QLineEdit*>("devicePlaylistName");
                inspected = members && members->count() == 3 && name && name->isReadOnly() == !edit;
                dialog->reject();
            });
            auto* action = window.findChild<QAction*>(edit ? "devicePlaylistEdit" : "devicePlaylistInspect");
            require(action && action->isEnabled(), "The selected iPod playlist has no inspection/edit command");
            action->trigger();
            require(inspected, "The real iPod playlist inspector/editor did not open or lost repeated entries");
        }
        // Every playlist of the list opens its own titles.
        int target = -1;
        for (int row = 0; row < list->count(); ++row)
            if (list->item(row)->text() == QStringLiteral("Oft gespielt")) target = row;
        require(target >= 0, "The playlist list dropped a playlist");
        list->setCurrentRow(target); settle(window);
        require(window.findChild<QLabel*>("viewTitle")->text() == QStringLiteral("Oft gespielt") &&
                    table->model()->rowCount() == 1,
                qPrintable(QStringLiteral("Opening a playlist shows '%1' with %2 titles")
                               .arg(window.findChild<QLabel*>("viewTitle")->text())
                               .arg(table->model()->rowCount())));
        // The list belongs to the playlists category: the iPod's music keeps the list alone.
        window.findChild<QPushButton*>("sidebarCategory0")->click(); settle(window);
        require(!list->isVisible(), "The playlist list stayed open in the device's music category");
    }
    window.close();
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "The settings file vanished at close");
        const auto document = QJsonDocument::fromJson(stored.readAll()).object();
        require(document.value("window_width").toInt() == 1024 &&
                    document.value("window_height").toInt() == 704,
                "The window size was not remembered");
    }
}

void playlist_sync_confirmation_workflow() {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create the isolated playlist sync profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    const auto folder = profile.filePath("PC");
    const auto device = profile.filePath("device/iPod_Control/iTunes");
    require(QDir().mkpath(folder) && QDir().mkpath(device), "Cannot create the playlist sync fixture");
    const auto write = [](const QString& name, const QByteArray& bytes) {
        QFile file(name);
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
    };
    const auto read = [](const QString& name) {
        QFile file(name);
        if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot read the playlist sync fixture");
        return file.readAll();
    };
    for (int i = 1; i <= 3; ++i)
        require(write(folder + QStringLiteral("/Track %1.mp3").arg(i), "playlist reference"),
                "Cannot create a referenced PC file");
    const auto playlist_file = folder + "/Reviewed.m3u8";
    const auto database_file = device + "/iTunesDB";
    const auto initial = database(5);
    const auto initial_bytes = QByteArray(reinterpret_cast<const char*>(initial.data()), initial.size());
    require(write(playlist_file, "#EXTM3U\nTrack 1.mp3\n") && write(database_file, initial_bytes),
            "Cannot write the playlist sync inputs");
    SettingsStore settings;
    settings.load();
    settings.setMediaFolders(QJsonArray{QJsonObject{{"directory", folder}, {"recurse", true},
        {"media_types", QJsonArray{"music", "playlists"}}}});
    QString settings_error;
    require(settings.save(settings_error), qPrintable(settings_error));
    Window window(false);
    window.show(); window.openDatabase(database_file); settle(window);
    auto* action = window.findChild<QAction*>("playlistTransfer");
    auto* scope = window.findChild<QComboBox*>("playlistSyncScope");
    require(action && action->isEnabled() && scope, "Playlist sync is unavailable for an isolated device");
    scope->setCurrentIndex(0);

    // Exercise the production menu, review dialog and worker, including changes
    // made by another program while the review is visible.
    for (int attempt = 0; attempt < 4; ++attempt) {
        scope->setCurrentIndex(attempt == 0 ? 1 : 0);
        if (attempt == 2) {
            require(QDir().mkpath(folder + "/Other") && write(folder + "/Other/Track 2.mp3", "another PC file") &&
                        write(playlist_file, "#EXTM3U\nTrack 2.mp3\nOther/Track 2.mp3\nMissing.mp3\n"),
                    "Cannot create unmatched and ambiguous playlist entries");
        }
        if (attempt == 3)
            require(write(playlist_file, "#EXTM3U\nTrack 2.mp3\nTrack 3.mp3\n"), "Cannot restore the complete playlist");
        const auto before_review = read(database_file);
        bool preview_seen = false, worker_seen = false, mutation_done = false;
        bool held_only = false;
        QString warning, details;
        QByteArray external_database;
        QTimer driver;
        QObject::connect(&driver, &QTimer::timeout, &window, [&] {
            auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!modal) return;
            if (modal->objectName() == QLatin1String("playlistSyncSelectDialog")) {
                mutation_done = write(playlist_file, "#EXTM3U\nTrack 3.mp3\n");
                if (auto* accept = modal->findChild<QPushButton*>("playlistSyncSelectAccept")) accept->click();
                else modal->reject();
                return;
            }
            if (modal->objectName() == QLatin1String("backgroundOperationDialog")) {
                worker_seen = window.busy();
                return;
            }
            if (auto* message = qobject_cast<QMessageBox*>(modal)) {
                warning = message->text();
                message->reject();
                return;
            }
            if (modal->objectName() != QLatin1String("playlistSyncDialog") || preview_seen) return;
            preview_seen = true;
            if (auto* rows = modal->findChild<QPlainTextEdit*>("playlistSyncRows")) details = rows->toPlainText();
            if (attempt == 2) {
                held_only = !modal->findChild<QPushButton*>("playlistSyncApply");
                modal->reject();
                return;
            }
            if (attempt == 0) { modal->reject(); return; }
            if (attempt == 1) {
                // The approved one-track plan must not be silently rebuilt as
                // this two-track version after Apply is pressed.
                mutation_done = write(playlist_file, "#EXTM3U\nTrack 2.mp3\nTrack 3.mp3\n");
            } else {
                const auto external = database(6);
                external_database = QByteArray(reinterpret_cast<const char*>(external.data()), external.size());
                mutation_done = write(database_file, external_database);
            }
            if (auto* apply = modal->findChild<QPushButton*>("playlistSyncApply")) apply->click();
            else modal->reject();
        });
        driver.start(5);
        action->trigger();
        driver.stop();
        require(preview_seen, "Playlist sync bypassed its review dialog");
        if (attempt == 0) {
            require(mutation_done && details.contains("Track 1") && !details.contains("Track 3") &&
                        !worker_seen && read(database_file) == initial_bytes,
                    "The selection was rescanned or cancelling the preview wrote a database");
            require(write(playlist_file, "#EXTM3U\nTrack 1.mp3\n"), "Cannot restore the playlist after selection");
            continue;
        }
        if (attempt == 2) {
            require(held_only && !worker_seen && warning.isEmpty() && read(database_file) == before_review &&
                        details.contains("Missing.mp3", Qt::CaseInsensitive) &&
                        details.contains("Other", Qt::CaseInsensitive) &&
                        details.count("Track 2.mp3", Qt::CaseInsensitive) == 2,
                    "An incomplete playlist was writable or its missing/ambiguous references were hidden");
            continue;
        }
        require(mutation_done && worker_seen, "The playlist sync mutation/GUI heartbeat check did not run");
        if (attempt == 1) {
            require(warning.isEmpty(), qPrintable(warning));
            settle(window);
            const auto saved = read_database_file(fs_path(database_file));
            bool reviewed = false;
            for (const auto& playlist : saved.playlists) {
                if (playlist.dataset_type != 2) continue;
                bool title = false;
                for (const auto& object : playlist.record.metadata)
                    if (object.type == 1 && object.text == "Reviewed") title = true;
                if (!title) continue;
                reviewed = playlist.entries.size() == 1 &&
                    std::get<std::uint64_t>(*saved.field(playlist.entries[0].record.chunk, "track_id")) == 1;
            }
            require(reviewed, "Playlist sync wrote the changed source file instead of the approved plan");
        } else {
            require(details.contains("1. Track 2") && details.contains("2. Track 3") && details.contains("Track 1") &&
                        warning.contains(QStringLiteral("database changed")) && !window.busy() &&
                        read(database_file) == external_database,
                    "A stale playlist preview overwrote another writer or left the GUI busy");
        }
    }
    window.close();
}

#ifdef _WIN32
void playback_queue_workflow() {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create isolated playback profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    const auto index = profile.filePath("media-index.sqlite3");
    host_fixture::write(index);
    {
        host_fixture::Connection connection(index);
        QSqlQuery query(connection.database);
        for (int id = 1; id <= 4; ++id) {
            const auto file = profile.filePath(QStringLiteral("Musikstück %1.wav").arg(id));
            playback_fixture::write_silent_wav(file, 20);
            query.prepare("UPDATE tracks SET path=?, metadata=json_set(metadata,'$.path',?,"
                          "'$.is_podcast',json('false'),'$.disc_number',?,'$.track_number',?) WHERE id=?");
            query.addBindValue(host_fixture::key(file));
            query.addBindValue(QDir::toNativeSeparators(file));
            query.addBindValue(id == 1 ? 2 : 1);
            query.addBindValue(id == 2 ? 2 : 1);
            query.addBindValue(id);
            require(query.exec(), "Cannot index WAV fixture");
        }
        host_fixture::sql(query, "UPDATE snapshots SET paths=(SELECT json_group_array(path) "
                                 "FROM (SELECT path FROM tracks ORDER BY id))");
    }
    Window window(false);
    window.show();
    window.openHostIndex(index);
    settle(window);
    window.findChild<QPushButton*>("libraryLocal0")->click();
    settle(window);
    auto* table = window.findChild<QTableView*>("libraryTable");
    auto* title = window.findChild<QLabel*>("playbackTitle");
    auto* next = window.findChild<QAction*>("playbackNext");
    auto* previous = window.findChild<QAction*>("playbackPrevious");
    auto* enqueue_next = window.findChild<QAction*>("playbackEnqueueNext");
    auto* enqueue_last = window.findChild<QAction*>("playbackEnqueueLast");
    auto* toggle = window.findChild<QAction*>("playbackPlay");
    auto* stop = window.findChild<QAction*>("playbackStop");
    QString error;
    QTimer dismiss;
    QObject::connect(&dismiss, &QTimer::timeout, &window, [&] {
        if (auto* warning = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            error = warning->text();
            warning->reject();
        }
    });
    dismiss.start(20);
    const auto expect = [&](int id) {
        require(error.isEmpty(), qPrintable(error));
        require(title->accessibleName() == QStringLiteral("PC Track %1").arg(id),
                qPrintable(QStringLiteral("Expected PC Track %1, player shows %2").arg(id).arg(title->accessibleName())));
    };
    require(table->model()->rowCount() == 3, "Expected three music tracks");
    auto* view = window.findChild<QComboBox*>("libraryView");
    view->setCurrentIndex(1);
    auto* groups = window.findChild<QListView*>("libraryGroups");
    groups->setCurrentIndex(groups->model()->index(0, 0));
    auto* search = window.findChild<QLineEdit*>("libraryFilter");
    search->setText("Track 4");
    auto* album_play = window.findChild<QPushButton*>("albumPlay");
    require(table->model()->rowCount() == 1 && album_play->isVisible() && album_play->isEnabled(),
            "The album cannot be played from its filtered track list");
    album_play->click();
    expect(4);
    next->trigger();
    expect(2);
    next->trigger();
    expect(1);
    require(!next->isEnabled() && search->text() == "Track 4", "Playing the album changed the search or queued other music");
    stop->trigger();
    search->clear();
    view->setCurrentIndex(0);
    table->selectRow(0);
    toggle->trigger();
    expect(1);
    toggle->trigger(); // Append and browse while paused.
    table->selectRow(2);
    table->selectionModel()->select(table->model()->index(1, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    require(enqueue_next->isEnabled(), "Cannot queue selected tracks");
    enqueue_next->trigger();
    expect(1);
    window.findChild<QPushButton*>("libraryLocal2")->click();
    settle(window);
    require(table->model()->rowCount() == 1, "Audiobook view did not replace music rows");
    table->selectRow(0);
    require(enqueue_last->isEnabled(), "Cannot append from the new view");
    enqueue_last->trigger();
    expect(1);
    require(window.findChild<QToolButton*>("playbackToggle")->accessibleName() != "Pause",
            "Editing the queue resumed a paused track");
    {
        host_fixture::Connection connection(index);
        QSqlQuery query(connection.database);
        host_fixture::sql(query, "UPDATE tracks SET metadata=json_set(metadata,'$.title','Renamed') WHERE id=4");
    }
    window.openHostIndex(index);
    settle(window);
    // The two selected rows play in displayed order, followed by the original tail.
    for (int id : {2, 4, 2, 4}) {
        require(next->isEnabled(), "Browsing discarded the queue");
        next->trigger();
        expect(id);
    }
    previous->trigger();
    expect(2);
    next->trigger();
    expect(4);
    auto* timeline = window.findChild<QSlider*>("playbackTimeline");
    timeline->setValue(995);
    timeline->sliderReleased();
    QElapsedTimer wait;
    wait.start();
    while (title->accessibleName() == "PC Track 4" && wait.elapsed() < 5000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    expect(3);
    require(!next->isEnabled(), "Appended track is not last");
    stop->trigger();
    require(!previous->isEnabled() && !next->isEnabled(), "Stop retained the queue");
    window.findChild<QPushButton*>("libraryLocal2")->click();
    settle(window);
    table->selectRow(0);
    enqueue_last->trigger();
    expect(3);
    require(!previous->isEnabled() && !next->isEnabled(), "Idle enqueue played unselected tracks");
    stop->trigger();
    window.findChild<QPushButton*>("libraryLocal0")->click();
    settle(window);
    table->selectRow(0);
    toggle->trigger();
    expect(1);
    toggle->trigger();
    auto* queue = window.findChild<QListView*>("playbackQueueList");
    auto* show = window.findChild<QToolButton*>("playbackQueueButton");
    require(queue && show && show->isEnabled(), "Queue is not accessible from the player");
    show->click();
    require(queue->isVisible() && queue->model()->rowCount() == 2, "Unexpected upcoming tracks");
    const auto first = [&] { return queue->model()->index(0, 0).data().toString(); };
    require(first().startsWith("PC Track 2"), "The current title is in the editable queue");
    window.findChild<QPushButton*>("queueDown")->click();
    require(first().startsWith("Renamed"), "Queue did not move the selected row down");
    window.findChild<QPushButton*>("queueUp")->click();
    require(first().startsWith("PC Track 2"), "Queue did not move the selected row up");
    window.findChild<QPushButton*>("queueRemove")->click();
    require(queue->model()->rowCount() == 1 && first().startsWith("Renamed"), "Queue removed the wrong row");
    table->selectRow(1);
    enqueue_next->trigger();
    require(first().startsWith("PC Track 2") && queue->model()->rowCount() == 2,
            "The open list did not reflect Play Next");
    expect(1);
    require(window.findChild<QToolButton*>("playbackToggle")->accessibleName() != "Pause",
            "Queue changes resumed playback");
    // Saving a checkpoint can fail independently of the queue file.
    // The warning must be visible and the next session must retain the queue.
    {
        host_fixture::Connection db(profile.filePath("data/library/playback.sqlite3"));
        QSqlQuery query(db.database);
        host_fixture::sql(query, "CREATE TRIGGER reject_progress BEFORE INSERT ON playback "
                                 "BEGIN SELECT RAISE(ABORT, 'checkpoint refused'); END");
        window.close();
        require(!error.isEmpty(), "A failed checkpoint was silently discarded");
        host_fixture::sql(query, "DROP TRIGGER reject_progress");
        error.clear();
    }
    require(QFile::rename(profile.filePath("Musikstück 2.wav"), profile.filePath("moved.wav")),
            "Cannot simulate a missing file");
    Window restored(false);
    restored.show(); settle(restored);
    auto* restored_list = restored.findChild<QListView*>("playbackQueueList");
    auto* restored_title = restored.findChild<QLabel*>("playbackTitle");
    require(restored_list->model()->rowCount() == 3 && !restored.findChild<QAction*>("playbackPause")->isEnabled(),
            "Restart lost the pending queue or started playback automatically");
    restored.findChild<QToolButton*>("playbackToggle")->click();
    require(restored_title->accessibleName() == "PC Track 1", "Restart did not resume the saved title");
    restored.findChild<QAction*>("playbackNext")->trigger();
    require(restored_title->accessibleName() == "Renamed", "The missing file stopped queue playback");
    restored.findChild<QAction*>("playbackPrevious")->trigger();
    require(restored_title->accessibleName() == "PC Track 1", "Previous did not skip a missing file");
    restored.findChild<QAction*>("playbackQueue")->trigger();
    restored.findChild<QPushButton*>("queueClear")->click();
    require(restored_list->model()->rowCount() == 0 && restored_title->accessibleName() == "PC Track 1" &&
            !restored.findChild<QAction*>("playbackNext")->isEnabled(), "Clear interrupted the current title");
    restored.findChild<QAction*>("playbackStop")->trigger();
    restored.close();
    Window empty(false);
    require(empty.findChild<QListView*>("playbackQueueList")->model()->rowCount() == 0,
            "Stopped playback reappeared after a restart");
}
#endif

void mixed_playlist_window_workflow() {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create isolated mixed playlist profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    const auto index = profile.filePath("media-index.sqlite3");
    host_fixture::write(index);
    PodcastFeed feed;
    feed.feed_url = "https://example.test/series";
    feed.title = "Show";
    PodcastEpisode episode;
    episode.guid = "archived";
    episode.title = "Archive";
    episode.archived = true;
    auto downloaded = episode;
    downloaded.guid = "downloaded";
    downloaded.title = "Download";
    QFile file(profile.filePath("download.mp3"));
    require(file.open(QIODevice::WriteOnly), "Cannot create local episode");
    file.close();
    downloaded.downloaded_path = file.fileName().toStdString();
    downloaded.status = podcast_status_downloaded;
    feed.episodes = {episode, downloaded};
    const auto library = fs_path(profile.filePath("data/library"));
    save_local_subscriptions(library, std::vector<PodcastFeed>{feed});
    const auto key = QString::fromStdString(itunes_episode_key(feed, episode));
    const auto download_key = QString::fromStdString(itunes_episode_key(feed, downloaded));
    const auto song = profile.filePath(QStringLiteral("Straße 1.mp3"));
    const auto book = profile.filePath(QStringLiteral("Straße 3.mp3"));
    QJsonArray expected{book, key, download_key, song, book, key};
    QJsonArray local{book, song, book};
    const QJsonObject payload{{"Title", "Mixed"}, {"local_paths", local},
                              {"itunes_members", expected}};
    PlaylistStore store;
    std::string error;
    require(store.open(error) && store.save(QJsonDocument(payload).toJson().toStdString(), error),
            "Cannot save the mixed iTunes playlist");

    Window window(false); window.show(); window.openHostIndex(index); settle(window);
    window.findChild<QPushButton*>("libraryLocal6")->click(); settle(window);
    auto* table = window.findChild<QTableView*>("libraryTable");
    const auto title = window.trackModel()->columnOf(TrackModel::Column::title);
    const auto titles = [&] {
        QStringList result;
        for (int row = 0; row < table->model()->rowCount(); ++row)
            result << table->model()->index(row, title).data().toString();
        return result;
    };
    require(titles() == QStringList{"PC Track 3", "Archive", "Download", "PC Track 1", "PC Track 3", "Archive"},
            "The playlist did not retain repeated music or podcast entries in order");
    auto* remove = window.findChild<QAction*>("playlistRemove");
    const auto remove_row = [&](int row, QMessageBox::StandardButton answer) {
        table->selectRow(row);
        require(remove && remove->isEnabled(), "Cannot remove an entry from a local playlist");
        bool confirmed = false;
        QTimer driver;
        QObject::connect(&driver, &QTimer::timeout, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto* box = qobject_cast<QMessageBox*>(dialog);
            if (!box || !box->button(answer)) { dialog->reject(); return; }
            confirmed = true;
            box->button(answer)->click();
        });
        driver.start(15);
        remove->trigger();
        driver.stop(); settle(window);
        require(confirmed, "Removing a playlist member skipped confirmation");
    };
    auto* filter = window.findChild<QLineEdit*>("libraryFilter");
    for (const auto& query : {QStringLiteral("PC Track 3"), QStringLiteral("Archive")}) {
        filter->setText(query);
        require(titles() == QStringList{query, query}, "Search hid a repeated playlist member");
        remove_row(1, QMessageBox::Yes);
        expected.removeAt(4);
        if (query == "PC Track 3") local.removeAt(2);
        const auto saved = QJsonDocument::fromJson(QByteArray::fromStdString(store.all().at(0).payload)).object();
        require(saved.value("itunes_members").toArray() == expected && saved.value("local_paths").toArray() == local &&
                    titles() == QStringList{query},
                "Removing a filtered duplicate changed a different occurrence");
        filter->clear();
    }
    require(titles() == QStringList{"PC Track 3", "Archive", "Download", "PC Track 1"},
            "Removing duplicates changed the order of the remaining entries");
    for (const auto answer : {QMessageBox::No, QMessageBox::Yes, QMessageBox::Yes}) {
        remove_row(1, answer);
        if (answer == QMessageBox::Yes) expected.removeAt(1);
        const auto saved = QJsonDocument::fromJson(QByteArray::fromStdString(store.all().at(0).payload)).object();
        require(saved.value("itunes_members").toArray() == expected &&
                saved.value("local_paths").toArray() == QJsonArray{book, song} &&
                table->model()->rowCount() == expected.size(),
                "The playlist edit lost another member, ignored cancellation or left stale rows");
    }
    require(titles() == QStringList{"PC Track 3", "PC Track 1"} &&
            load_local_subscriptions(library).at(0).episodes.size() == 2 && file.exists(),
            "Removing a playlist member changed track order or removed the episode from the library");
    // A plain playlist has only local_paths. An unavailable member still
    // occupies its stored position even though the table cannot display it.
    const auto missing = profile.filePath("missing.mp3");
    const QJsonObject plain{{"Title", "Plain"}, {"local_paths", QJsonArray{song, missing, book, song}}};
    const auto plain_id = store.save(QJsonDocument(plain).toJson().toStdString(), error);
    require(plain_id != 0, "Cannot store the plain playlist with repeated entries");
    window.findChild<QPushButton*>("libraryLocal6")->click(); settle(window);
    auto* list = window.findChild<QListWidget*>("libraryPlaylists");
    list->setCurrentRow(1); settle(window);
    require(titles() == QStringList{"PC Track 1", "PC Track 3", "PC Track 1"},
            "A plain playlist lost a repeated file on switching lists");
    remove_row(2, QMessageBox::Yes);
    require(titles() == QStringList{"PC Track 1", "PC Track 3"},
            "Removing a repeated file changed the first occurrence");
    for (const auto& playlist : store.all()) if (playlist.id == plain_id) {
        const auto saved = QJsonDocument::fromJson(QByteArray::fromStdString(playlist.payload)).object();
        require(saved.value("local_paths").toArray() == QJsonArray{song, missing, book} &&
                    !saved.contains("itunes_members"), "An unavailable playlist member was incorrectly removed");
    }
    list->setCurrentRow(-1);
    require(table->model()->rowCount() == 5, "Clearing a repeated playlist did not restore all source rows");
    window.close();
}

void smart_playlist_window_workflow() {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create isolated Smart Playlist profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    const auto index = profile.filePath("media-index.sqlite3");
    host_fixture::write(index);
    const auto now = QDateTime::currentSecsSinceEpoch();
    {
        host_fixture::Connection connection(index);
        QSqlQuery query(connection.database);
        host_fixture::sql(query, "UPDATE tracks SET metadata=json_set(metadata,'$.is_podcast',json('true'),'$.is_audiobook',json('false')) WHERE id IN (3,4)");
        host_fixture::sql(query, "UPDATE snapshots SET paths=(SELECT json_group_array(path) FROM tracks)");
        const int days[]{1, 2, 10, 18};
        for (int i = 0; i < 4; ++i) {
            query.prepare("UPDATE tracks SET added=? WHERE id=?");
            query.addBindValue(now - days[i] * 86400); query.addBindValue(i + 1);
            require(query.exec(), "Cannot set distinct addition dates");
        }
    }
    Window window(false); window.show(); window.openHostIndex(index); settle(window);
    auto* list = window.findChild<QListWidget*>("libraryPlaylists");
    auto* table = window.findChild<QTableView*>("libraryTable");
    const auto edit = [&](const char* command, int days, bool absolute) {
        bool configured = false;
        QTimer guard;
        QObject::connect(&guard, &QTimer::timeout, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            if (configured || dialog->objectName() != "smartPlaylistDialog") { dialog->reject(); return; }
            auto* title = dialog->findChild<QLineEdit*>("smartPlaylistTitle");
            auto* media = dialog->findChild<QComboBox*>("smartMediaKind");
            auto* field = dialog->findChild<QComboBox*>("smartRuleField");
            auto* action = dialog->findChild<QComboBox*>("smartRuleAction");
            auto* buttons = dialog->findChild<QDialogButtonBox*>("smartPlaylistButtons");
            if (!title || !media || !field || !action || !buttons) { dialog->reject(); return; }
            if (title->text().isEmpty()) title->setText("Podcast-Zeitraum");
            if (days != 7 && media->currentData().toULongLong() != 4) { dialog->reject(); return; }
            media->setCurrentIndex(media->findData(QVariant::fromValue<qulonglong>(4)));
            field->setCurrentIndex(field->findData(0x10u));
            action->setCurrentIndex(action->findData(absolute ? 1u : 0x200u));
            if (absolute) {
                auto* date = dialog->findChild<QDateTimeEdit*>("smartRuleValue");
                if (!date) { dialog->reject(); return; }
                date->setDate(QDateTime::fromSecsSinceEpoch(now - 10 * 86400, QTimeZone::UTC).date());
            } else {
                auto* count = dialog->findChild<QSpinBox*>("smartRuleValue");
                if (!count) { dialog->reject(); return; }
                count->setValue(days);
            }
            configured = true;
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        guard.start(15);
        window.findChild<QAction*>(command)->trigger();
        guard.stop(); settle(window);
        require(configured, "The real Smart Playlist editor did not expose the requested criteria");
        require(list->currentItem() && list->currentItem()->text() == "Podcast-Zeitraum" && list->isVisible(),
            "Saving Smart Playlist rules did not open the saved playlist");
    };
    const auto expect = [&](const QStringList& expected) {
        QStringList actual;
        const auto title = window.trackModel()->columnOf(TrackModel::Column::title);
        for (int row = 0; row < table->model()->rowCount(); ++row) actual << table->model()->index(row, title).data().toString();
        require(actual == expected, qPrintable(QStringLiteral("Expected Smart Playlist '%1', got '%2'").arg(expected.join(", "), actual.join(", "))));
    };
    edit("newSmartPlaylist", 7, false); expect({"PC Track 2"});
    edit("playlistRules", 14, false); expect({"PC Track 2", "PC Track 3"});
    edit("playlistRules", 1, false); expect({});
    edit("playlistRules", 10, true); expect({"PC Track 3"});
    window.close();
}

void itunes_locations_workflow() {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create relocation profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    const auto library = profile.filePath("data/library");
    const auto moved = profile.filePath("Moved");
    require(QDir().mkpath(library) && QDir().mkpath(moved), "Cannot create relocation folders");
    const auto index = library + "/media-index.sqlite3";
    host_fixture::write(index);
    {
        host_fixture::Connection db(index);
        QSqlQuery query(db.database);
        host_fixture::sql(query, "UPDATE snapshots SET configuration='itunes:test'");
    }
    const auto target = moved + QStringLiteral("/Straße 1.mp3");
    QFile file(target);
    require(file.open(QIODevice::WriteOnly), "Cannot create moved track");
    file.close();
    Window window(false); window.show(); settle(window);
    auto* locate = window.findChild<QAction*>("locateItunesMusic");
    require(locate, "Missing relocation menu action");
    for (const bool confirm : {false, true}) {
        bool chose_folder = false, previewed = false;
        QString failure;
        QElapsedTimer elapsed; elapsed.start();
        QTimer driver;
        QObject::connect(&driver, &QTimer::timeout, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) return;
            if (auto* message = qobject_cast<QMessageBox*>(dialog)) {
                failure = message->text();
                dialog->reject();
                return;
            }
            if (elapsed.elapsed() > 30000) {
                failure = QStringLiteral("Timeout in %1 (%2)").arg(dialog->metaObject()->className(), dialog->windowTitle());
                dialog->reject();
                return;
            }
            if (auto* picker = qobject_cast<QFileDialog*>(dialog); picker && !chose_folder) {
                // Avoid racing the asynchronous directory model when the
                // initial folder is far from the isolated test profile.
                picker->setDirectory(moved);
                if (picker->selectedFiles() != QStringList{moved}) return;
                chose_folder = true;
                QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
            } else if (auto* table = dialog->findChild<QTableWidget*>("itunesLocationPreview")) {
                previewed = table->rowCount() == 1 && table->item(0, 0) && table->item(0, 0)->checkState() == Qt::Checked &&
                            table->item(0, 1) && QDir::fromNativeSeparators(table->item(0, 1)->text()) == target;
                auto* buttons = dialog->findChild<QDialogButtonBox*>();
                for (auto* button : buttons->buttons())
                    if (buttons->buttonRole(button) == (confirm ? QDialogButtonBox::AcceptRole : QDialogButtonBox::RejectRole)) {
                        button->click(); break;
                    }
            }
        });
        driver.start(25);
        locate->trigger();
        driver.stop();
        require(failure.isEmpty(), qPrintable(failure));
        require(chose_folder, "The relocation menu did not accept the new folder");
        require(previewed, "The relocation preview did not preselect the unique match");
        host_fixture::Connection db(index);
        QSqlQuery query(db.database);
        host_fixture::sql(query, "SELECT path FROM tracks WHERE id=1");
        require(query.next() && query.value(0).toString() == host_fixture::key(confirm ? target : library + "/Straße 1.mp3"),
                "The relocation dialog did not respect the user's confirmation");
    }
}

void local_cover_workflow() {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create isolated cover profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    const auto index = profile.filePath("media-index.sqlite3");
    auto entries = album_fixture::tracks;
    entries[1].date_released += 86400;
    entries[5].artist = "Mira";
    entries[5].genre = "Jazz";
    entries[5].duration_ms = 0;
    host_fixture::write(index, entries);
    const auto media = profile.filePath(QStringLiteral("Straße 1.mp3"));
    const auto write_cover = [&media](const QColor& color) {
        QImage image(240, 240, QImage::Format_RGB32);
        image.fill(color);
        album_fixture::write_cover(media, image);
    };
    const QColor first("#a53972"), second("#185f90");
    write_cover(first);
    Window window(false);
    window.show();
    const auto expect_cover = [&](const QColor& color) {
        window.openHostIndex(index);
        settle(window);
        window.findChild<QPushButton*>("libraryLocal0")->click();
        settle(window);
        const auto* model = window.trackModel();
        const auto row = model->index(0, model->columnOf(TrackModel::Column::artwork));
        QElapsedTimer timer;
        timer.start();
        QIcon icon;
        do {
            icon = row.data(Qt::DecorationRole).value<QIcon>();
            QApplication::processEvents(QEventLoop::AllEvents, 10);
            QThread::msleep(1);
        } while (icon.isNull() && timer.elapsed() < 3000);
        require(!icon.isNull(), "Embedded PC cover never reached the track list");
        const auto image = icon.pixmap(QSize(32, 32), 1.0).toImage();
        require(image.pixelColor(16, 16) == color && image.pixelColor(0, 0).alpha() == 0,
                "The PC cover is stale or its corners are square");
    };
    expect_cover(first);
    write_cover(second);
    expect_cover(second);
    auto* view = window.findChild<QComboBox*>("libraryView");
    auto* groups = window.findChild<QListView*>("libraryGroups");
    auto* table = window.findChild<QTableView*>("libraryTable");
    auto* search = window.findChild<QLineEdit*>("libraryFilter");
    const auto select_group = [&](int mode, const QString& name, int count) {
        view->setCurrentIndex(mode);
        const auto* model = groups->model();
        const auto matches = model->match(model->index(0, 0), Qt::DisplayRole, name, 1, Qt::MatchExactly);
        require(matches.size() == 1, "Missing library group");
        groups->setCurrentIndex(matches.front());
        require(table->model()->rowCount() == count, "A group included a similarly named group or lost a member");
        require(matches.front().data(Qt::AccessibleTextRole).toString() == name + QStringLiteral(" · %1 Titel").arg(count),
                "The accessible group label did not include its title count");
        return matches.front();
    };
    auto* gallery = window.findChild<QListView*>("albumGallery");
    auto* albums_search = window.findChild<QLineEdit*>("albumFilter");
    auto* back = window.findChild<QPushButton*>("albumBack");
    view->setCurrentIndex(1);
    settle(window);
    require(gallery->isVisible() && !table->isVisible() && albums_search->isVisible() && !search->isVisible(),
            "The album gallery shares its page with the track table or the wrong search field");
    const auto original_size = window.size();
    window.resize(1400, 900);
    settle(window);
    const auto first_album = gallery->model()->index(0, 0);
    const auto wide_tile = gallery->visualRect(first_album);
    window.resize(1344, 900);
    settle(window);
    const auto resized_tile = gallery->visualRect(first_album);
    require(resized_tile.width() != wide_tile.width() && resized_tile.height() != wide_tile.height() &&
            resized_tile.width() > 0 && gallery->viewport()->width() % resized_tile.width() < 12,
            "Album covers did not fit evenly across the resized viewport");
    window.resize(original_size);
    settle(window);
    window.findChild<QAction*>("findInView")->trigger();
    require(albums_search->hasFocus(), "Find did not focus the gallery search");
    albums_search->setText("no such album");
    require(!gallery->model()->rowCount() && window.findChild<QLabel*>("albumNoMatches")->isVisible(),
            "An empty album search lacks feedback");
    albums_search->setText("nAcHtZuG");
    require(gallery->model()->rowCount() == 2, "Gallery search did not match album names");
    settle(window);
    const auto first_tile = gallery->model()->index(0, 0);
    QTest::mouseClick(gallery->viewport(), Qt::LeftButton, Qt::NoModifier, gallery->visualRect(first_tile).center());
    const auto album = groups->currentIndex();
    require(album.data().toString() == "Nachtzug" && back->isVisible() && !gallery->isVisible() &&
            groups->isHidden() && table->isVisible(), "A single click did not open a full-width album");
    auto* header = window.findChild<QWidget*>("albumHeader");
    auto* artist = window.findChild<QLabel*>("albumArtist");
    auto* facts = window.findChild<QLabel*>("albumDetails");
    require(header->isVisible() && window.findChild<QLabel*>("albumHeading")->text() == "Nachtzug" &&
            artist->text() == "Westend" && facts->text() == QStringLiteral("2023 · Electronic · 4 Titel · 15 Min."),
            "The album header lost shared tags or its total running time");
    const auto artist_column = window.trackModel()->columnOf(TrackModel::Column::artist);
    const auto genre_column = window.trackModel()->columnOf(TrackModel::Column::genre);
    require(table->isColumnHidden(artist_column) && table->isColumnHidden(genre_column),
            "The album table repeats metadata already shown in its header");
    const auto album_column = window.trackModel()->columnOf(TrackModel::Column::album);
    const auto cover_column = window.trackModel()->columnOf(TrackModel::Column::artwork);
    require(table->isColumnHidden(album_column) && table->isColumnHidden(cover_column),
            "The album table repeated the selected name and cover on every track");
    require(groups->model()->rowCount() == 3, "Whitespace split a single album");
    const auto group_icon = album.data(Qt::DecorationRole).value<QIcon>();
    require(!group_icon.isNull() && group_icon.pixmap(QSize(32, 32), 1.0).toImage().pixelColor(16, 16) == second,
            "The album row did not display the updated embedded cover");
    search->setText("abfahrt");
    const int title = window.trackModel()->columnOf(TrackModel::Column::title);
    require(table->model()->rowCount() == 1 && table->model()->index(0, title).data().toString() == "Abfahrt",
            "Title search included a track from another album");
    search->setText(QStringLiteral("  STRASSE  "));
    require(table->model()->rowCount() == 1 && table->model()->index(0, title).data().toString() == QStringLiteral("Morgenstraße"),
            "The library did not find a Unicode title using its folded spelling");
    search->setText(QString(24000, QChar(0x754C)));
    require(table->model()->rowCount() == 0, "A long pasted Unicode search matched an unrelated title");
    search->setText("Spiegelung");
    auto* clear_search = window.findChild<QPushButton*>("libraryClearSearch");
    require(table->model()->rowCount() == 0 && clear_search->isVisible() && back->isVisible(),
            "An unsuccessful title search hid album navigation or its clear action");
    QTest::keyClick(table, Qt::Key_Left, Qt::AltModifier);
    require(QTest::qWaitFor([gallery] { return gallery->isVisible(); }, 1500),
            "Alt+Left did not return to the album gallery");
    require(gallery->hasFocus() && gallery->currentIndex() == first_tile &&
            albums_search->text() == "nAcHtZuG", "Going back lost the gallery filter, keyboard focus or selected cover");
    albums_search->setText("Glas");
    gallery->setCurrentIndex(gallery->model()->index(0, 0));
    QTest::keyClick(gallery, Qt::Key_Return);
    require(table->model()->rowCount() == 1 && search->text() == "Spiegelung" && !clear_search->isVisible(),
            "Switching albums did not reapply the current title search");
    groups->setCurrentIndex(album);
    clear_search->click();
    require(search->text().isEmpty() && groups->currentIndex() == album && table->model()->rowCount() == 4,
            "Clearing a failed search lost the selected album");
    search->setText("Spiegelung");
    auto* all_music = window.findChild<QPushButton*>("librarySearchAllMusic");
    require(all_music->isVisible(), "A failed album search cannot be expanded to all music");
    all_music->click();
    require(view->currentIndex() == 0 && search->text() == "Spiegelung" && table->model()->rowCount() == 1 &&
                table->model()->index(0, title).data().toString() == "Spiegelung",
            "Expanding the search failed to find the song in a different album");
    for (const auto* term : {"lina WINTER", "stadt aus glas"}) {
        search->setText(term);
        require(table->model()->rowCount() == 1 && table->model()->index(0, title).data().toString() == "Spiegelung",
                "The library search did not match the artist or album");
    }
    search->clear();
    select_group(1, QStringLiteral("Nachtzug – Live"), 2);
    require(artist->text() == QStringLiteral("Verschiedene Interpreten") && !table->isColumnHidden(artist_column) &&
            !table->isColumnHidden(genre_column) && facts->text() == QStringLiteral("2023 · 2 Titel"),
            "The compilation header hid varying credits or presented an incomplete duration as the album total");
    window.findChild<QAction*>("language1")->trigger();
    require(artist->text() == "Various artists" && facts->text() == QStringLiteral("2023 · 2 tracks") &&
            window.findChild<QPushButton*>("albumPlay")->text() == "Play album",
            "Changing language did not translate the selected album");
    window.findChild<QAction*>("language0")->trigger();
    auto* show_art = window.findChild<QCheckBox*>("settingsShowArt");
    auto* cover_tile = window.findChild<QWidget*>("albumArtwork");
    show_art->setChecked(false);
    require(header->isVisible() && !cover_tile->isVisible() && groups->currentIndex().data().toString() == QStringLiteral("Nachtzug – Live"),
            "Disabling covers lost the selected album or kept its artwork tile");
    back->click();
    settle(window);
    const auto text_tile = gallery->visualRect(gallery->currentIndex());
    require(gallery->isVisible() && text_tile.isValid() && text_tile.height() < text_tile.width(),
            "Disabling artwork left a cover-sized gap above the gallery captions");
    QTest::keyClick(gallery, Qt::Key_Return);
    show_art->setChecked(true);
    require(cover_tile->isVisible(), "Enabling covers did not restore the album artwork tile");
    select_group(2, "Westend", 4);
    require(!header->isVisible(), "The album header stayed visible in artist view");
    select_group(3, "Electronic", 4);
    view->setCurrentIndex(0);
    require(table->model()->rowCount() == static_cast<int>(album_fixture::tracks.size()) && !groups->isVisible(),
            "Titles did not restore the full collection");
    require(!table->isColumnHidden(album_column) && !table->isColumnHidden(cover_column),
            "The flat list did not restore its album and cover columns");
    select_group(1, "Nachtzug", 4);
    view->setCurrentIndex(0);
    {
        host_fixture::Connection connection(index);
        QSqlQuery query(connection.database);
        host_fixture::sql(query, "UPDATE tracks SET metadata=json_set(metadata,'$.album','Einzelaufnahme') WHERE id=1");
    }
    window.openHostIndex(index);
    settle(window);
    select_group(1, "Nachtzug", 3);
    require(facts->text() == QStringLiteral("2023 · Electronic · 3 Titel · 12 Min."),
            "Reopening the index from Titles reused stale album membership or duration");
    window.close();
}

void podcast_series_window_workflow() {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create isolated podcast profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    const auto library = profile.filePath("data/library");
    std::vector<PodcastFeed> feeds(3);
    for (int show = 0; show < 3; ++show) {
        auto& feed = feeds[show];
        feed.title = show == 0 ? "Werkstattgespräche über Musik und Technik" : "Show 2";
        feed.feed_url = "https://example.invalid/" + std::to_string(show);
        for (int row = 0; row < (show == 0 ? 51 : show); ++row) {
            PodcastEpisode episode;
            episode.guid = std::to_string(row);
            episode.title = feed.title + " Episode " + std::to_string(row + 1);
            episode.description = "Notes about the episode.";
            feed.episodes.push_back(std::move(episode));
        }
    }
    const auto artwork = profile.filePath(QStringLiteral("Hörspiel-東京.png"));
    QImage cover(48, 48, QImage::Format_RGB32);
    cover.fill(Qt::red);
    require(cover.save(artwork), "Cannot write Unicode artwork fixture");
    feeds[1].artwork_path = artwork.toStdString();
    const auto cache = library + "/podcasts/downloads";
    require(QDir().mkpath(cache), "Cannot create isolated download cache");
    QFile download(cache + QStringLiteral("/Grüße aus 東京.mp3"));
    require(download.open(QIODevice::WriteOnly) && download.write("test audio") > 0,
            "Cannot create isolated podcast download");
    download.close();
    auto& local_episode = feeds[1].episodes[0];
    local_episode.downloaded_path = download.fileName().toStdString();
    local_episode.audio_url = "https://example.invalid/episode.mp3";
    local_episode.pub_date = QDateTime::currentSecsSinceEpoch();
    // A previous iPod carried this file. Attaching the new one updates the
    // status while keeping the local episode selected.
    local_episode.status = podcast_status_on_ipod;
    local_episode.ipod_db_track_id = 99999;
    auto& other_episode = feeds[2].episodes[0];
    const auto other_path = cache + QStringLiteral("/Zweite Folge 東京.mp3");
    require(QFile::copy(download.fileName(), other_path), "Cannot create the second episode");
    other_episode.title = "Another download";
    other_episode.downloaded_path = other_path.toStdString();
    other_episode.status = podcast_status_downloaded;
    other_episode.pub_date = local_episode.pub_date - 60;
    feeds[2].episodes[1].pub_date = local_episode.pub_date - 120;
    const auto imported_path = profile.filePath("iTunes Original.mp3");
    require(QFile::copy(download.fileName(), imported_path), "Cannot create an imported episode");
    feeds[0].episodes[0].downloaded_path = imported_path.toStdString();
    feeds[0].episodes[1].downloaded_path = other_path.toStdString();
    save_local_subscriptions(std::filesystem::path(library.toStdWString()), feeds);
    Window window(false);
    window.show();
    const auto device_dir = profile.filePath("iPod_Control/iTunes");
    require(QDir().mkpath(device_dir), "Cannot create the test iPod");
    QFile device_db(device_dir + "/iTunesDB");
    require(device_db.open(QIODevice::WriteOnly), "Cannot write the test iPod database");
    const auto bytes = database(5);
    device_db.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    device_db.close();
    window.findChild<QPushButton*>("libraryLocal1")->click();
    settle(window);
    auto* tree = window.findChild<QTreeView*>("podcastPageTree");
    auto* list = window.findChild<QListWidget*>("libraryPodcastShows");
    auto* subscribe = window.findChild<QPushButton*>("podcastPageSubscribe");
    require(window.findChild<QLabel*>("libraryPodcastSection")->text() == QStringLiteral("PODCASTS") &&
                window.findChild<QPushButton*>("podcastModeShows")->text() == QStringLiteral("Podcasts"),
            "The podcast list and grouped view should both use the same label");
    require(subscribe && subscribe->isVisible() && subscribe->text() == QStringLiteral("Neues Podcast-Abo…") &&
                subscribe->parentWidget() == list->parentWidget() &&
                subscribe->geometry().bottom() < list->geometry().top(),
            "The new subscription button belongs above the sidebar list");
    auto* model = static_cast<PodcastTreeModel*>(tree->model());
    // The title should render exactly as it would in a row without an episode count.
    const auto show_index = list->model()->index(0, 0);
    QStandardItemModel title_only(1, 1);
    const auto reference = title_only.index(0, 0);
    title_only.setData(reference, show_index.data());
    title_only.setData(reference, show_index.data(Qt::DecorationRole), Qt::DecorationRole);
    const auto render_row = [&](const QModelIndex& index) {
        QStyleOptionViewItem option;
        option.initFrom(list);
        option.state = QStyle::State_Enabled;
        option.rect = QRect(QPoint(), list->visualRect(show_index).size());
        QImage image(option.rect.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        list->itemDelegate()->paint(&painter, option, index);
        return image;
    };
    auto* heading = window.findChild<QLabel*>("podcastSeriesCover");
    auto* overview = window.findChild<QPushButton*>("libraryPodcastBack");
    require(list->visualRect(show_index).height() == 44 && heading && heading->isVisible(),
            "Series view lost the compact show list or selected cover");
    for (const auto* theme : {"theme1", "theme2"}) {
        window.findChild<QAction*>(theme)->trigger();
        settle(window);
        const auto expected = PodcastRowDelegate::fallbackArtwork().pixmap(
            heading->size(), heading->devicePixelRatioF());
        require(heading->pixmap().toImage() == expected.toImage() &&
                    overview->icon().cacheKey() == style::symbol_icon(style::Symbol::back).cacheKey(),
                "The podcast placeholder or overview arrow retained the previous theme");
    }
    const auto row = render_row(show_index);
    const auto plain = render_row(reference);
    require(!row.isNull() && row != plain &&
                row.copy(0, 0, row.width(), row.height() / 2) ==
                    plain.copy(0, 0, plain.width(), plain.height() / 2),
            "The episode count must appear below the full-width podcast title");
    const auto verify = [&](int show, int episodes) {
        const auto root = tree->rootIndex();
        require(root.isValid() && model->location(root).feed == show &&
                    model->rowCount(root) == episodes,
                qPrintable(QStringLiteral("PC podcast series expects show %1 with %2 episodes, got %3 with %4")
                    .arg(show).arg(episodes).arg(model->location(root).feed).arg(model->rowCount(root))));
        const auto first = model->index(0, 0, root);
        require(model->location(first).episode == 0 &&
                    tree->visualRect(first).isValid() && !tree->visualRect(root).isValid(),
                "The selected show's parent row is still visible");
        require(tree->header()->length() == tree->viewport()->width(),
                "The episode columns do not reach the edge of the list");
    };
    verify(0, 50);
    const auto episode = model->index(0, 0, tree->rootIndex());
    tree->expand(episode);
    settle(window);
    require(tree->isFirstColumnSpanned(0, episode) &&
                tree->visualRect(model->index(0, 0, episode)).right() >= tree->viewport()->width() - 2,
            "Expanded episode notes stop before the right edge");
    window.findChild<QPushButton*>("podcastMoreEpisodes")->click();
    settle(window);
    verify(0, 51);
    list->setCurrentRow(1);
    settle(window);
    verify(1, 1);
    const auto selected_cover = heading->pixmap().toImage();
    require(!selected_cover.isNull() && selected_cover.pixelColor(selected_cover.rect().center()) == Qt::red,
            "The selected podcast artwork was lost on a Unicode path");
    auto* latest = window.findChild<QPushButton*>("podcastModeLatest");
    auto* back = window.findChild<QPushButton*>("podcastLibraryBack");
    auto* library_pane = window.findChild<QWidget*>("podsyncLibrary");
    auto* device_pane = window.findChild<QWidget*>("podsyncDevicePane");
    const int series_width = tree->viewport()->width();
    latest->click();
    settle(window);
    require(!window.findChild<QLabel*>("podcastSeriesCover")->isVisible(),
            "The previous show's cover leaked into Latest");
    require(!tree->rootIndex().isValid() && back->isVisible() &&
                back->text() == QStringLiteral("Zur Mediathek-Ansicht") &&
                !library_pane->isVisible() && device_pane->isVisible() &&
                tree->viewport()->width() > series_width,
            "Latest must keep the device sidebar and return button visible");
    tree->setCurrentIndex(model->index(0, 0));
    const QPersistentModelIndex picked_episode(tree->currentIndex());
    window.selectDeviceDatabase(device_db.fileName());
    settle(window);
    require(window.currentPage() == kPagePodcasts && back->isVisible() && !library_pane->isVisible() &&
            device_pane->isVisible() && list->currentRow() == 1 && picked_episode.isValid() &&
            tree->currentIndex() == picked_episode && window.findChild<QPushButton*>("sidebarCategory0")->isEnabled(),
            "Picking an iPod left the local Latest page or lost its current show/episode");
    require(model->feed(1) && model->feed(1)->episodes.front().ipod_db_track_id == 0 &&
            model->feed(1)->episodes.front().status == podcast_status_downloaded,
            "The local episode still reports a link to the previous iPod");
    auto newest = model->index(0, 0);
    require(newest.data(PodcastTreeModel::PlayableRole).toBool() &&
                !newest.data(PodcastTreeModel::DownloadableRole).toBool(),
            "Latest did not recognize the local episode download");
    require(list->selectionMode() == QAbstractItemView::ExtendedSelection &&
            tree->selectionMode() == QAbstractItemView::ExtendedSelection, "Multiple selection is disabled");
    tree->selectionModel()->select(model->index(1, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    tree->selectionModel()->select(model->index(2, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
    bool both_episodes = false;
    QTimer::singleShot(0, &window, [&] {
        if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            both_episodes = box->text().contains("2 Folgen") && box->informativeText().contains("1") &&
                            box->detailedText().contains("Show 2 Episode 1") &&
                            box->detailedText().contains("Another download");
            box->reject();
        }
    });
    window.findChild<QAction*>("podcastSendAction")->trigger();
    require(both_episodes, "Latest did not preview both downloads and report the unavailable episode");
    tree->selectionModel()->select(newest, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    bool removal_triggered = false;
    QTimer::singleShot(0, &window, [&] {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        if (!menu) return;
        for (auto* action : menu->actions()) {
            if (action->text() == QStringLiteral("Download entfernen…") && action->isEnabled()) {
                action->trigger();
                removal_triggered = true;
                break;
            }
        }
        menu->close();
    });
    tree->customContextMenuRequested(tree->visualRect(newest).center());
    auto* device_podcasts = window.findChild<QPushButton*>("sidebarCategory1");
    require(device_podcasts->isEnabled(), "The fixture iPod cannot be selected");
    device_podcasts->click();
    require(!device_podcasts->isChecked(), "A pending PC podcast operation switched catalogues");
    require(removal_triggered && QTest::qWaitFor([&] {
                auto updated = model->index(0, 0);
                return !download.exists() && updated.data(PodcastTreeModel::DownloadableRole).toBool() &&
                       !updated.data(PodcastTreeModel::PlayableRole).toBool();
            }, 5000), "Removing a download must restore its cloud in the open Latest list");
    back->click();
    settle(window);
    verify(1, 1);
    require(!back->isVisible() && latest->isVisible() && library_pane->isVisible() && device_pane->isVisible() &&
                list->currentRow() == 1, "Back must restore the series panes and selection");
    latest->click();
    window.setPage(kPageSettings);
    settle(window);
    require(library_pane->isVisible() && device_pane->isVisible(),
            "Navigating away from Latest must restore the navigation panes");
    window.setPage(kPagePodcasts);
    settle(window);
    require(back->isVisible() && !library_pane->isVisible() && device_pane->isVisible(),
            "Reopening Latest lost the device sidebar");
    // The offscreen backend can leave the window inactive after the context menu closes.
    window.activateWindow();
    tree->setFocus();
    require(QTest::qWaitForWindowActive(&window), "The podcast window did not regain keyboard focus");
    require(QTest::qWaitFor([&] { return tree->hasFocus() && !QApplication::activePopupWidget(); }),
            "The podcast list did not regain focus after closing its context menu");
    QTest::keyClick(tree, Qt::Key_Left, Qt::AltModifier);
    require(QTest::qWaitFor([back] { return !back->isVisible(); }, 1500),
            "Alt+Left did not return to the library");
    verify(1, 1);
    auto* feed_table = window.findChild<QTableView*>("podcastFeeds");
    feed_table->setCurrentIndex(feed_table->model()->index(0, 0));
    bool offered_retention = false;
    QTimer::singleShot(0, &window, [&] {
        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!box) return;
        for (auto* button : box->buttons()) {
            if (button->text() == QStringLiteral("Downloads behalten")) offered_retention = true;
        }
        for (auto* button : box->buttons()) {
            if (button->text() == QStringLiteral("Downloads löschen")) {
                button->click();
                return;
            }
        }
        box->reject();
    });
    window.findChild<QAction*>("podcastRemoveAction")->trigger();
    require(offered_retention && QTest::qWaitFor([&] { return list->count() == 2; }, 5000),
            "The earlier subscription did not offer to keep its episodes or remove the entry");
    verify(0, 1);
    require(list->currentItem()->text() == "Show 2", "Removing another subscription changed the selected show");
    require(QFile::exists(other_path) && QFile::exists(imported_path),
            "Unsubscribing removed a shared download or imported episode");

    const auto podcast_menu_action = [&](const QString& name, const QString& answer) {
        bool entry_found = false, confirmation_found = false;
        QTimer::singleShot(0, &window, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            for (auto* action : menu->actions()) {
                if (action->text() != name || !action->isEnabled()) continue;
                entry_found = true;
                QTimer::singleShot(0, &window, [&] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    if (!box) return;
                    auto* cancel = box->button(QMessageBox::Cancel);
                    auto* chosen = cancel;
                    if (!answer.isEmpty()) {
                        chosen = nullptr;
                        for (auto* button : box->buttons())
                            if (button->text() == answer) chosen = button;
                    }
                    confirmation_found = box->text().contains("Show 2") &&
                        box->defaultButton() == cancel && chosen;
                    if (chosen) chosen->click();
                    else box->reject();
                });
                menu->close();
                action->trigger();
                return;
            }
            menu->close();
        });
        list->customContextMenuRequested(list->visualItemRect(list->item(1)).center());
        require(entry_found && confirmation_found, "The podcast command did not offer the expected confirmation");
    };
    const auto unsubscribe = QStringLiteral("Abo beenden…");
    podcast_menu_action(unsubscribe, {});
    require(list->count() == 2 && QFile::exists(other_path), "Cancelling unsubscribe removed a feed or file");
    podcast_menu_action(unsubscribe, QStringLiteral("Downloads behalten"));
    require(QTest::qWaitFor([&] {
                return list->item(1) && list->item(1)->toolTip().contains(QStringLiteral("Abo beendet"));
            }, 5000), "The retained podcast does not show its ended subscription");
    const auto retained = load_local_subscriptions(fs_path(library));
    require(retained.size() == 2 && !retained[1].subscribed && retained[1].episodes.size() == 1 &&
                retained[1].episodes.front().downloaded_path == other_path.toStdString() &&
                QFile::exists(other_path),
            "Keeping downloads lost the file or failed to persist the unsubscribed podcast");
    list->setCurrentRow(1);
    verify(1, 1);
    window.findChild<QPushButton*>("podcastModeLoaded")->click();
    settle(window);
    require(model->rowCount() == 1 && model->index(0, 0).data(PodcastTreeModel::PlayableRole).toBool() &&
                !model->index(0, 0).data(PodcastTreeModel::DownloadableRole).toBool(),
            "A retained download cannot be played in the Downloaded Podcasts view");
    window.findChild<QPushButton*>("podcastModeShows")->click();
    settle(window);
    const auto remove = QStringLiteral("Aus Mediathek entfernen");
    podcast_menu_action(remove + QChar(0x2026), remove);
    require(QTest::qWaitFor([&] { return list->count() == 1 && !QFile::exists(other_path); }, 5000),
            "Removing the retained podcast did not remove the download and the entry");
    const auto remaining = load_local_subscriptions(fs_path(library));
    require(remaining.size() == 1 && remaining.front().feed_url == feeds[1].feed_url &&
                QFile::exists(artwork) && device_db.open(QIODevice::ReadOnly),
            "Removing a series modified another subscription or its files");
    require(device_db.readAll() == QByteArray(reinterpret_cast<const char*>(bytes.data()), bytes.size()),
            "Local unsubscribe modified the iPod");
    window.close();
}

void podcast_parallel_workflow() {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create isolated queue profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    QTcpServer server;
    require(server.listen(QHostAddress::LocalHost), "Cannot start queue fixture");
    QMap<int, QPointer<QTcpSocket>> held;
    QList<int> requests;
    QObject::connect(&server, &QTcpServer::newConnection, [&] {
        while (auto* socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                const auto data = socket->property("request").toByteArray() + socket->readAll();
                socket->setProperty("request", data);
                if (!data.contains("\r\n\r\n")) return;
                const auto id = data.split(' ').at(1).mid(1).split('.').first().toInt();
                requests.append(id);
                held.insert(id, socket);
                socket->write("HTTP/1.0 200 OK\r\nContent-Type: audio/mpeg\r\nContent-Length: 5\r\n\r\na");
            });
        }
    });
    const auto release = [&](int id) {
        auto socket = held.take(id);
        require(socket && socket->isOpen(), "Queued download closed prematurely");
        socket->write("udio");
        socket->disconnectFromHost();
    };
    PodcastFeed feed;
    feed.title = "Nachrichten";
    feed.feed_url = "https://example.invalid/queue";
    for (int id = 0; id < 22; ++id) {
        PodcastEpisode ep;
        ep.guid = std::to_string(id);
        ep.title = "Folge " + ep.guid + " · Der Tag im Überblick";
        ep.audio_url = "http://127.0.0.1:" + std::to_string(server.serverPort()) + "/" + ep.guid + ".mp3";
        feed.episodes.push_back(ep);
    }
    const auto library = fs_path(profile.filePath("data/library"));
    save_local_subscriptions(library, std::vector<PodcastFeed>{feed});
    Window window(false);
    window.resize(1250, 900);
    window.show();
    window.findChild<QPushButton*>("libraryLocal1")->click();
    settle(window);
    auto* tree = window.findChild<QTreeView*>("podcastPageTree");
    auto* action = window.findChild<QAction*>("podcastDownloadAction");
    auto* queue = window.findChild<QListWidget*>("sidebarDownloads");
    auto* counts = window.findChild<QLabel*>("sidebarDownloadCounts");
    auto* status = window.findChild<QLabel*>("podcastPageStatus");
    require(queue && counts && !queue->isVisible(), "Idle queue takes up space");
    auto row = [&](int id) { return tree->model()->index(id, 0, tree->rootIndex()); };
    const auto submit = [&](int id) {
        tree->setCurrentIndex(row(id));
        require(action->isEnabled(), "A running transfer disabled a new download");
        action->trigger();
    };
    submit(0);
    require(QTest::qWaitFor([&] { return requests.size() == 1; }, 10000), "First download never started");
    for (int i = 1; i < 20; ++i) submit(i);
    require(QTest::qWaitFor([&] { return held.size() == 20; }, 15000),
            "The downloader did not fill all twenty slots");
    submit(20);
    submit(21);
    submit(20);
    require(QTest::qWaitFor([&] {
        return queue->isVisible() && queue->count() == 22 && counts->text() == "20 aktiv · 2 warten" &&
               row(0).data(PodcastTreeModel::ProgressRole).toInt() == 200 &&
               row(19).data(PodcastTreeModel::ProgressRole).toInt() == 200 &&
               row(20).data(PodcastTreeModel::ProgressRole).toInt() == -3;
    }, 5000) && requests.size() == 20, "Queue count, deduplication or per-episode progress is incorrect");
    if (qEnvironmentVariableIsSet("DEINTUNES_QUEUE_SCREENSHOT"))
        window.grab().save(qEnvironmentVariable("DEINTUNES_QUEUE_SCREENSHOT"));
    release(7);
    require(QTest::qWaitFor([&] { return requests.size() == 21 && held.contains(20); }, 10000),
            "The oldest waiting download did not take the first free slot");
    release(4);
    require(QTest::qWaitFor([&] { return requests.size() == 22 && held.contains(21); }, 10000),
            "The second waiting download did not start");
    for (int id : held.keys()) release(id);
    require(QTest::qWaitFor([&] { return !queue->isVisible() && status->text().contains("22 von 22"); }, 15000),
            "Completed queue did not disappear or lost a transfer");
    const auto saved = load_local_subscriptions(library);
    require(saved.size() == 1 && saved.front().episodes.size() == 22, "Queue lost catalogue entries");
    for (const auto& ep : saved.front().episodes)
        require(QFileInfo(QString::fromStdString(ep.downloaded_path)).size() == 5,
                "A parallel download was not stored");
    window.close();

    // Cancelling must wake stalled connections and discard the waiting tail.
    save_local_subscriptions(library, std::vector<PodcastFeed>{feed});
    PodcastCatalog catalog;
    std::string error;
    require(catalog.open_local(library, error), "Cannot open the cancellation fixture");
    std::vector<PodcastEpisodeIndex> batch;
    for (int i = 0; i < 22; ++i) batch.push_back({0, i});
    catalog.download_many(batch, library / "cancelled");
    require(QTest::qWaitFor([&] { return held.size() == 20; }, 15000), "Cancellation fixture did not start");
    catalog.cancel();
    std::optional<PodcastProgress> stopped;
    require(QTest::qWaitFor([&] { stopped = catalog.take_finished(); return stopped.has_value(); }, 5000) &&
            stopped->cancelled && requests.size() == 42 && stopped->completed == 0,
            "Cancelling started waiting jobs or left stalled transfers active");
}

void podcast_import_workflow() {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create isolated subscription profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    QTcpServer server;
    require(server.listen(QHostAddress::LocalHost), "Cannot start the subscription fixture");
    const auto base = QStringLiteral("http://127.0.0.1:%1/").arg(server.serverPort());
    QStringList requests;
    QObject::connect(&server, &QTcpServer::newConnection, [&] {
        while (auto* socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                if (!socket->canReadLine()) return;
                requests << QString::fromLatin1(socket->readLine().split(' ').value(1));
                socket->readAll();
                socket->write("HTTP/1.0 200 OK\r\nContent-Type: application/rss+xml\r\n\r\n"
                              "<rss version='2.0'><channel><title>Chosen</title></channel></rss>");
                socket->disconnectFromHost();
            });
        }
    });
    const auto library = fs_path(profile.filePath("data/library"));
    PodcastFeed feed;
    feed.title = "Existing";
    feed.feed_url = (base + "existing").toStdString();
    save_local_subscriptions(library, std::vector<PodcastFeed>{feed});
    QFile opml(profile.filePath("data/library/shows.opml"));
    require(opml.open(QIODevice::WriteOnly), "Cannot write OPML fixture");
    opml.write(QStringLiteral("<opml><body><outline xmlUrl='%1existing'/><outline xmlUrl='%1skip'/>"
                              "<outline xmlUrl='%1chosen'/></body></opml>").arg(base).toUtf8());
    opml.close();
    Window window(false);
    window.show();
    window.findChild<QPushButton*>("libraryLocal1")->click();
    settle(window);
    bool confirmed = false;
    QElapsedTimer elapsed;
    elapsed.start();
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        if (elapsed.elapsed() > 30000) { dialog->reject(); return; }
        if (auto* picker = qobject_cast<QFileDialog*>(dialog)) {
            picker->selectFile(opml.fileName());
            QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
            return;
        }
        auto* table = dialog->findChild<QTableWidget*>("podcastImportTable");
        auto* start = dialog->findChild<QPushButton*>("podcastImportStart");
        if (!table || !start || table->rowCount() != 3 ||
            table->item(0, 0)->flags().testFlag(Qt::ItemIsUserCheckable) ||
            table->item(1, 0)->checkState() != Qt::Checked ||
            table->item(2, 0)->checkState() != Qt::Checked) { dialog->reject(); return; }
        table->item(1, 0)->setCheckState(Qt::Unchecked);
        table->item(2, 0)->setCheckState(Qt::Unchecked);
        if (start->isEnabled()) { dialog->reject(); return; }
        table->item(2, 0)->setCheckState(Qt::Checked);
        confirmed = start->isEnabled();
        if (confirmed) start->click(); else dialog->reject();
    });
    driver.start(25);
    window.findChild<QAction*>("podcastImport")->trigger();
    driver.stop();
    require(confirmed, "OPML preview did not offer just the new subscriptions for selection");
    auto* status = window.findChild<QLabel*>("podcastPageStatus");
    require(QTest::qWaitFor([&] { return status->text().contains("1 Abo(s) importiert"); }, 30000),
            "The selected subscription was not imported");
    const auto saved = load_local_subscriptions(library);
    require(requests == QStringList{"/chosen"} && saved.size() == 2 &&
            saved[0].feed_url == feed.feed_url && saved[1].feed_url == (base + "chosen").toStdString(),
            "OPML import fetched or saved an unselected subscription");
    window.close();
}

void podcast_refresh_download_workflow() {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create isolated feed refresh profile");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    QTcpServer server;
    require(server.listen(QHostAddress::LocalHost), "Cannot start the delayed feed fixture");
    const auto base = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    QPointer<QTcpSocket> refresh;
    QStringList requests;
    QObject::connect(&server, &QTcpServer::newConnection, [&] {
        while (auto* socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                const auto data = socket->property("request").toByteArray() + socket->readAll();
                if (!data.contains("\r\n\r\n")) { socket->setProperty("request", data); return; }
                const auto path = data.split(' ').value(1);
                if (path == "/feed.xml") { refresh = socket; return; }
                requests << QString::fromLatin1(path);
                const auto body = QByteArray("audio:") + path;
                socket->write("HTTP/1.0 200 OK\r\nContent-Type: audio/mpeg\r\nContent-Length: " +
                              QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        }
    });
    PodcastFeed feed;
    feed.title = "Delayed";
    feed.feed_url = (base + "/feed.xml").toStdString();
    for (const auto* name : {"first", "second", "other", "expired"}) {
        auto& ep = feed.episodes.emplace_back();
        ep.guid = ep.title = name;
        ep.audio_url = base.toStdString() + "/old/" + name + ".mp3";
    }
    const auto library = fs_path(profile.filePath("data/library"));
    save_local_subscriptions(library, std::vector<PodcastFeed>{feed});
    Window window(false);
    window.resize(1250, 900);
    window.show();
    window.findChild<QPushButton*>("libraryLocal1")->click();
    settle(window);
    auto* tree = window.findChild<QTreeView*>("podcastPageTree");
    auto* update = window.findChild<QAction*>("podcastRefreshAction");
    auto* download = window.findChild<QAction*>("podcastDownloadAction");
    auto* queue = window.findChild<QListWidget*>("sidebarDownloads");
    require(tree && update && update->isEnabled() && download && queue, "Missing podcast refresh controls");
    update->trigger();
    require(QTest::qWaitFor([&] { return !refresh.isNull(); }, 10000), "The RSS request did not start");
    const auto submit = [&](int row) {
        tree->setCurrentIndex(tree->model()->index(row, 0, tree->rootIndex()));
        download->trigger();
    };
    submit(0);
    submit(0);
    submit(1);
    submit(3); // Leaves the feed and must not download whatever takes its old position.
    const auto* counts = window.findChild<QLabel*>("sidebarDownloadCounts");
    const bool queued = queue->isVisible() && queue->count() == 3 && counts &&
                        counts->text() == "0 aktiv · 3 warten" && requests.isEmpty() &&
                        tree->currentIndex().data(PodcastTreeModel::ProgressRole).toInt() == -3;

    // Both surviving episodes change position and enclosure URL.
    QString rss = QStringLiteral("<rss version='2.0'><channel><title>Delayed</title>");
    for (const auto* name : {"other", "new", "second", "first"})
        rss += QStringLiteral("<item><guid>%1</guid><title>Updated %1</title>"
                              "<enclosure type='audio/mpeg' url='%2/current/%1.mp3'/></item>")
                   .arg(QString::fromLatin1(name), base);
    rss += "</channel></rss>";
    const auto reply = [&] {
        require(refresh && refresh->isOpen(), "Queuing a download interrupted the feed refresh");
        refresh->write("HTTP/1.0 200 OK\r\nContent-Type: application/rss+xml\r\n\r\n" + rss.toUtf8());
        refresh->disconnectFromHost();
        refresh.clear();
    };
    reply();
    require(queued, "Downloads submitted during a feed refresh were lost, started early or queued twice");
    require(QTest::qWaitFor([&] { return requests.size() >= 2 && !queue->isVisible() && update->isEnabled(); },
                            30000), "Queued downloads did not finish after the feed refresh");
    requests.sort();
    require(requests == QStringList{"/current/first.mp3", "/current/second.mp3"},
            "The delayed queue downloaded a duplicate, a stale URL or the wrong episode");
    const auto saved = load_local_subscriptions(library);
    require(saved.size() == 1 && saved.front().episodes.size() == 4, "Refresh lost catalogue entries");
    for (const auto& ep : saved.front().episodes) {
        if (ep.guid != "first" && ep.guid != "second") {
            require(ep.downloaded_path.empty(), "The queue attached a download to the old row number");
            continue;
        }
        QFile audio(QString::fromStdString(ep.downloaded_path));
        require(audio.open(QIODevice::ReadOnly) &&
                audio.readAll() == QByteArray::fromStdString("audio:/current/" + ep.guid + ".mp3"),
                "The refreshed episode did not receive its own audio file");
    }

    // Cancel a single-show refresh while the server is still holding the RSS
    // request. Its delayed response must not start the pending episode, even
    // when the user explicitly refreshes this show again afterwards.
    auto* single = window.findChild<QPushButton*>("podcastRefresh");
    QAction* escape = nullptr;
    for (auto* action : window.actions())
        if (action->shortcut() == QKeySequence(Qt::Key_Escape)) { escape = action; break; }
    require(single && single->isEnabled() && escape, "Missing single-show refresh or Escape action");
    requests.clear();
    single->click();
    require(QTest::qWaitFor([&] { return !refresh.isNull(); }, 10000), "Single-show refresh did not start");
    submit(0); // Updated other
    const bool waiting = queue->isVisible() && queue->count() == 1 && escape->isEnabled();
    escape->trigger();
    const bool cleared = !queue->isVisible() && queue->count() == 0;
    reply();
    require(waiting && cleared, "Escape did not clear the pending single-show download");
    require(QTest::qWaitFor([&] { return single->isEnabled(); }, 15000) && requests.isEmpty(),
            "The cancelled refresh started a download after its delayed reply");
    single->click();
    require(QTest::qWaitFor([&] { return !refresh.isNull(); }, 10000), "Could not refresh again after Escape");
    submit(1); // Updated new
    reply();
    require(QTest::qWaitFor([&] { return !requests.isEmpty() && !queue->isVisible() && single->isEnabled(); },
                            30000) && requests == QStringList{"/current/new.mp3"},
            "A later single-show refresh lost its download or revived a cancelled request");
    window.close();
}

void podcast_batch_workflow() {
    // Keep all 20 test connections on loopback, independent of OS proxy discovery.
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    podcast_refresh_download_workflow();
    podcast_parallel_workflow();
    QTemporaryDir profile;
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    QTcpServer server;
    require(server.listen(QHostAddress::LocalHost), "Cannot start the download fixture");
    bool recover = false;
    int ok_requests = 0, recovered_requests = 0;
    QObject::connect(&server, &QTcpServer::newConnection, [&] {
        while (auto* socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
                auto request = socket->property("pending").toByteArray() + socket->readAll();
                if (!request.contains("\r\n\r\n")) { socket->setProperty("pending", request); return; }
                const bool missing = request.startsWith("GET /missing.mp3 ");
                if (!missing) ++ok_requests;
                else if (recover) ++recovered_requests;
                const auto status = missing && !recover ? "404 Not Found" : "200 OK";
                socket->write(QByteArray("HTTP/1.0 ") + status +
                    "\r\nContent-Type: audio/mpeg\r\nContent-Length: 5\r\n\r\naudio");
                socket->disconnectFromHost();
            });
        }
    });
    PodcastFeed feed;
    feed.title = "Batch";
    feed.feed_url = "https://example.invalid/batch";
    for (const auto* name : {"missing", "available"}) {
        PodcastEpisode ep;
        ep.title = ep.guid = name;
        ep.audio_url = "http://127.0.0.1:" + std::to_string(server.serverPort()) + "/" + name + ".mp3";
        feed.episodes.push_back(ep);
    }
    const auto library = fs_path(profile.filePath("data/library"));
    save_local_subscriptions(library, std::vector<PodcastFeed>{feed});
    Window window(false);
    window.show();
    window.findChild<QPushButton*>("libraryLocal1")->click();
    settle(window);
    auto* tree = window.findChild<QTreeView*>("podcastPageTree");
    tree->selectAll();
    require(tree->selectionModel()->selectedRows().size() == 2, "Cannot select both podcast episodes");
    window.findChild<QAction*>("podcastDownloadAction")->trigger();
    auto* retry = window.findChild<QPushButton*>("podcastRetryFailed");
    auto* status = window.findChild<QLabel*>("podcastPageStatus");
    require(QTest::qWaitFor([&] { return retry->isVisible(); }, 15000) && ok_requests == 1 &&
                status->text().contains("1 von 2"), "A failed episode stopped the batch or was hidden");
    recover = true;
    retry->click();
    require(QTest::qWaitFor([&] { return status->text().contains("1 von 1 Folgen geladen"); }, 30000),
            qPrintable(QStringLiteral("Retry did not complete: %1").arg(status->text())));
    require(!retry->isVisible() && ok_requests == 1 && recovered_requests == 1,
            "Retry downloaded successful episodes again or lost the failed episode");
    window.close();
    PodcastCatalog catalog;
    std::string error;
    require(catalog.open_local(library, error), "Could not reopen the downloaded episodes");
    const auto before = load_local_subscriptions(library);
    require(before.size() == 1 && before.front().episodes.size() == 2, "Incomplete podcast collection");
    const auto saved = profile.filePath("data/library/podcasts/subscriptions.json");
    QFile original(saved);
    require(original.open(QIODevice::ReadOnly), "Cannot read original subscriptions");
    const auto contents = original.readAll();
    original.close();
    const auto wait_for_batch = [&](const char* timeout) {
        std::optional<PodcastProgress> result;
        // The atomic catalogue update also writes a backup of the previous
        // document. Use the same disk-I/O deadline as podcast_catalog_test.
        require(QTest::qWaitFor([&] { result = catalog.take_finished(); return result.has_value(); }, 30000),
                timeout);
        require(result->task == PodcastTask::done, result->error.c_str());
        require(result->completed == 2, "The catalogue did not update both episodes");
    };
    catalog.change_episodes({{0, 0}, {0, 1}}, EpisodeChange::played);
    wait_for_batch("Timed out saving the podcast listening state");
    QFile previous(profile.filePath("data/library/podcasts/subscriptions.previous.json"));
    require(previous.open(QIODevice::ReadOnly) && previous.readAll() == contents,
            "The batch saved an intermediate catalogue instead of a single update");
    previous.close();
    const auto marked = load_local_subscriptions(library);
    for (const auto& ep : marked.front().episodes)
        require(ep.listened_override == true && !ep.downloaded_path.empty(), "Batch lost an episode or mark");
    catalog.change_episodes({{0, 0}, {0, 1}}, EpisodeChange::remove_download);
    wait_for_batch("Timed out saving the removed downloads");
    const auto cleared = load_local_subscriptions(library);
    for (const auto& ep : cleared.front().episodes)
        require(ep.downloaded_path.empty() && ep.listened_override == true, "Batch removal lost listening state");
}

void import_itunes_in_window(Window& window, const QString& source, bool podcasts_only) {
    QString report, warning;
    QPointer<QMessageBox> pending;
    QTimer dismiss;
    QObject::connect(&dismiss, &QTimer::timeout, &window, [&] {
        auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!message || message == pending) return;
        pending = message;
        if (message->icon() == QMessageBox::Information) report = message->text();
        else warning = message->text();
        // Keep the nested event loop alive for several worker polling intervals.
        // Closing immediately would hide a timer accessing an already consumed future.
        QTimer::singleShot(200, message, &QDialog::accept);
    });
    dismiss.start(15);
    if (podcasts_only) window.importItunesLibrary(source, true);
    else window.openDatabase(source);
    settle(window);
    if (!warning.isEmpty()) throw std::runtime_error(warning.toStdString());
    if (!window.lastError().isEmpty()) throw std::runtime_error(window.lastError().toStdString());
    require(!report.isEmpty(), "The library import produced no result");
    std::cout << report.toStdString() << '\n';
}

void itunes_window_workflow(QString source) {
    QTemporaryDir profile;
    require(profile.isValid(), "Cannot create temporary library");
    qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
    const auto directory = fs_path(profile.filePath("data/library"));
    const bool fixture = source.isEmpty();
    if (fixture) {
        source = profile.filePath("iTunes Library.itl");
        const auto bytes = itunes_fixture::full_library(fs_path(profile.filePath("Artist/Song #1.mp3")));
        QFile file(source);
        require(file.open(QIODevice::WriteOnly) &&
                file.write(bytes.data(), bytes.size()) == static_cast<qint64>(bytes.size()),
                "Cannot create the iTunes library fixture");
    }

    std::size_t feed_count = 0, episode_count = 0;
    int playlist_count = 0;
    for (bool restart : {false, true}) {
        Window window(false);
        if (restart) {
            require(window.busy(), "The imported PC collection was not restored on startup");
            // Start the second import while the previous index is still opening.
        } else {
            window.show();
            settle(window);
        }
        import_itunes_in_window(window, source, false);
        const auto feeds = load_local_subscriptions(directory);
        std::size_t episodes = 0;
        for (const auto& feed : feeds) episodes += feed.episodes.size();
        auto* playlists = window.findChild<QListWidget*>("libraryPlaylists");
        window.findChild<QPushButton*>("libraryLocal6")->click();
        settle(window);
        auto* table = window.findChild<QTableView*>("libraryTable");
        if (fixture) {
            require(feeds.size() == 1 && episodes == 2 && playlists->count() == 1,
                    "The ITL import lost or duplicated podcasts or playlists");
            playlists->setCurrentRow(0);
            settle(window);
            const auto title = window.trackModel()->columnOf(TrackModel::Column::title);
            require(table->model()->rowCount() == 2 &&
                    table->model()->index(0, title).data().toString() == "Episode" &&
                    table->model()->index(1, title).data().toString() == "Song",
                    "The imported playlist lost its episode, song or ordering");
        }
        if (restart) {
            require(episodes == episode_count && feeds.size() == feed_count && playlists->count() == playlist_count,
                    "Importing the same ITL after restart changed library counts");
        } else {
            feed_count = feeds.size();
            episode_count = episodes;
            playlist_count = playlists->count();
            int largest = 0;
            for (int i = 0; i < playlist_count; ++i) {
                playlists->setCurrentRow(i);
                largest = std::max(largest, table->model()->rowCount());
            }
            std::cout << "Saved feeds: " << feed_count << ", saved episodes: " << episodes << '\n'
                      << "Visible playlists: " << playlist_count << ", largest: " << largest << '\n';
            window.findChild<QPushButton*>("headerBrand")->click();
            settle(window);
            require(window.currentPage() == kPageLibrary, "Home did not open the local music page");
        }
        window.close();
    }

    QTemporaryDir podcasts;
    require(podcasts.isValid(), "Cannot create temporary podcast library");
    qputenv("PODSYNC_NATIVE_DATA_DIR", podcasts.path().toUtf8());
    Window window(false);
    window.show();
    settle(window);
    import_itunes_in_window(window, source, true);
    const auto library = fs_path(podcasts.filePath("data/library"));
    const auto feeds = load_local_subscriptions(library);
    std::size_t episodes = 0;
    for (const auto& feed : feeds) episodes += feed.episodes.size();
    require(feeds.size() == feed_count && episodes == episode_count &&
            !std::filesystem::exists(library / "media-index.sqlite3"),
            "Podcast-only import changed podcast counts or created a music index");
    window.close();
}
}
int main(int argc, char** argv) {
    QApplication application(argc, argv);
    const auto requested = application.arguments().value(1);
#ifdef _WIN32
    if (requested == "--playback-queue" && !playback_fixture::has_audio_output()) return 77;
#endif
    const std::pair<QString, void(*)()> workflows[]{
        {QStringLiteral("--viewer"), checks},
        {QStringLiteral("--playlist-sync"), playlist_sync_confirmation_workflow},
#ifdef _WIN32
        {QStringLiteral("--playback-queue"), playback_queue_workflow},
#endif
        {QStringLiteral("--smart-playlist"), smart_playlist_window_workflow},
        {QStringLiteral("--mixed-playlist"), mixed_playlist_window_workflow},
        {QStringLiteral("--local-cover"), local_cover_workflow},
        {QStringLiteral("--itunes-locations"), itunes_locations_workflow},
        {QStringLiteral("--podcast-series"), podcast_series_window_workflow},
        {QStringLiteral("--podcast-import"), podcast_import_workflow},
        {QStringLiteral("--podcast-batch"), podcast_batch_workflow},
    };
    try {
        if (requested == "--itunes" && application.arguments().size() <= 3) {
            itunes_window_workflow(application.arguments().value(2));
            return 0;
        }
        for (const auto& [name, run] : workflows) {
            if (!requested.isEmpty() && requested != name) continue;
            run();
            if (!requested.isEmpty()) return 0;
        }
        return requested.isEmpty() ? 0 : 2;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
