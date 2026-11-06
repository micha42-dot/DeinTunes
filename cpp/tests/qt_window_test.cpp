// SPDX-License-Identifier: MIT
#include "window.hpp"
#include "host_index_fixture.hpp"
#include "library_sync_exec.hpp"
#include "playlist_store.hpp"
#include "podcast_store.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <QAbstractItemModelTester>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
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
#include <QListWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QTreeView>
#include <algorithm>
#include <iostream>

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
Bytes database(std::size_t count) {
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
    // The removal and authoring pipelines need the master playlist of dataset 2;
    // it lists every track in order, like a real device. It stays untitled so the
    // sidebar keeps exercising the reference's "Unk iPod" fallback (app.py:1456).
    RecordDocument master; master.header = header("mhyp", 108); set_record_unsigned(master, "playlist_id", 1);
    set_record_unsigned(master, "master_flag", 1);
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
void settle(Window& window) {
    QElapsedTimer timer; timer.start();
    do { QApplication::processEvents(QEventLoop::AllEvents, 20); QThread::msleep(1); } while (window.busy() && timer.elapsed() < 10000);
    require(!window.busy(), "Qt viewer operation timed out");
}
void checks() {
    QTemporaryDir temporary(QDir::tempPath() + "/deintunes-qt-test-XXXXXX"); temporary.setAutoRemove(false);
    require(temporary.isValid() && QFileInfo(temporary.path()).dir().absolutePath() == QDir::tempPath(), "Unexpected Qt test directory");
    // The settings page writes settings.json; keep it inside the temporary tree.
    qputenv("PODSYNC_NATIVE_DATA_DIR", temporary.path().toUtf8());
    const auto file = temporary.path() + "/iTunesDB";
    const auto bad = temporary.path() + "/bad.db";
    const auto host = temporary.path() + "/media-index.sqlite3";
    struct Cleanup { QString file, bad, host, directory; ~Cleanup() { QFile::remove(file); QFile::remove(bad); for (const auto& suffix : {"", "-wal", "-shm", "-journal"}) QFile::remove(host + suffix); QDir().rmdir(directory); } } cleanup{file, bad, host, temporary.path()};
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
    auto table = window.findChild<QTableView*>("trackTable"); auto tree = window.findChild<QTreeView*>("sourceTree"); auto search = window.findChild<QLineEdit*>("librarySearch");
    require(table && tree && search && table->model()->rowCount() == 0, "Viewer fabricated initial rows");
    // The cover pane exists but stays empty until a track with artwork is
    // selected; a missing ArtworkDB must never invent a placeholder image.
    auto cover = window.findChild<QLabel*>("coverPreview");
    require(cover && cover->pixmap().isNull(), "Cover preview invented artwork");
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
    require(table->model()->data(table->model()->index(0, 0)).toString() == "Track 1", "Visible title incorrect");
    require(table->model()->data(table->model()->index(3, 3)).toString() == "1:01:01", "Long duration is not formatted as hours");
    const auto root = tree->model()->index(0, 0);
    tree->setCurrentIndex(tree->model()->index(1, 0, root)); settle(window);
    require(table->model()->rowCount() == 2, "Podcast category filter failed");
    require(window.findChild<QLabel*>("viewTitle")->text() == "Podcasts", "View heading is out of sync with the filter");
    tree->setCurrentIndex(tree->model()->index(0, 0, tree->model()->index(6, 0, root))); settle(window);
    require(table->model()->rowCount() == 3 && table->model()->data(table->model()->index(0, 0)).toString() == "Track 3", "Manual playlist order was lost");
    window.setEnglish(true); require(table->model()->headerData(0, Qt::Horizontal).toString() == "Title" && table->model()->rowCount() == 3 && window.windowTitle().contains("Database Viewer"), "Language switch changed data or left German text");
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
    require(window.findChild<QLabel*>("syncPageNote") &&
                !window.findChild<QLabel*>("syncPageNote")->isEnabled() &&
                window.findChild<QLabel*>("syncPageNote")->text().contains(
                    "library preview below only compares"),
            "The sync page does not describe the real state");
    require(window.currentPage() == kPageDevice && sidebar->selectedCategory() == kSidebarDeviceCategory,
            "The window does not start on the device page");
    require(!sidebar->categoryButton(kSidebarPhotoCategory)->isEnabled(),
            "A device view without photos offers the photo category");
    // The sidebar categories drive the pages (app.py:1126-1134).
    window.findChild<QPushButton*>("sidebarCategory1")->click(); settle(window);
    require(window.currentPage() == kPageLibrary && stack->currentWidget()->objectName() == "pageLibrary",
            "The library category did not open the library page");
    require(window.findChild<QLabel*>("libraryPageTitle")->text() == "Library",
            "The library page is not labelled in the active language");
    window.findChild<QPushButton*>("sidebarCategory3")->click(); settle(window);
    require(window.currentPage() == kPagePodcasts && sidebar->selectedCategory() == kSidebarPodcastCategory,
            "The podcast category did not open the podcast page");
    require(window.findChild<QLabel*>("podcastPageTitle")->text() == "Podcast subscriptions",
            "The podcast page is not labelled in the active language");
    window.setPage(99);
    require(window.currentPage() == 5, "An out-of-range page was not clamped");
    window.setPage(-4);
    require(window.currentPage() == 0, "A negative page was not clamped");
    // Page and category survive a rebuild (app.py:1212-1217).
    window.findChild<QPushButton*>("sidebarCategory3")->click(); settle(window);
    window.setPage(kPageSync);
    window.setEnglish(false);
    require(window.currentPage() == kPageSync && sidebar->selectedCategory() == kSidebarPodcastCategory,
            "A language switch dropped page or category");
    require(window.findChild<QLabel*>("syncPageNote")->text().contains(
                "Bibliotheks-Vorschau unten vergleicht"),
            "The disabled page did not follow the language switch");
    // The photo page names what it really offers (import is ported, albums are not).
    require(window.findChild<QLabel*>("photoPageNote")->text().contains("Fotos hinzufügen") &&
                !window.findChild<QLabel*>("photoPageNote")->text().contains("Foto-Schreibweg"),
            "The photo page still claims the whole writer is missing");
    window.openDatabase(file); settle(window);
    require(window.currentPage() == kPageSync && sidebar->selectedCategory() == kSidebarPodcastCategory,
            "A rescan dropped page or category");
    window.setEnglish(true);
    window.findChild<QPushButton*>("sidebarCategory0")->click(); settle(window);
    require(window.currentPage() == kPageDevice && sidebar->selectedCategory() == kSidebarDeviceCategory,
            "The device category did not return to the device page");
    require(window.findChild<QLabel*>("sidebarDeviceName")->text() == "Unk iPod",
            "The sidebar does not name the opened library (app.py:1456 fallback)");
    host_fixture::write(host);
    auto pc_tree = window.findChild<QTreeView*>("pcSourceTree"); require(pc_tree, "PC source tree is missing");
    QAbstractItemModelTester pcTester(pc_tree->model(), QAbstractItemModelTester::FailureReportingMode::Fatal);
    window.openHostIndex(host); settle(window);
    require(window.lastError().isEmpty() && table->model()->rowCount() == 1 && window.trackModel()->track(0)->title == "PC Track 1", "PC view did not start with music titles from its completed scan");
    table->setCurrentIndex(table->model()->index(0, 0)); settle(window);
    // ── detail column of the library page ──────────────────────────────────
    auto* library_table = window.findChild<QTableView*>("libraryTable");
    auto* library_proxy = library_table ? qobject_cast<QSortFilterProxyModel*>(library_table->model()) : nullptr;
    require(library_proxy && library_proxy->sourceModel() == window.trackModel(),
            "The library page does not show the open collection");
    library_table->setCurrentIndex(library_table->model()->index(0, 0)); settle(window);
    require(window.findChild<QLabel*>("libraryDetailTitle")->text() == "PC Track 1",
            "The detail column does not follow the library selection");
    require(window.findChild<QLabel*>("libraryDetailCover") &&
                !window.findChild<QLabel*>("libraryDetailCover")->isVisible(),
            "The detail column shows a cover without artwork");
    require(window.findChild<QLabel*>("libraryDetailGenre") &&
                !window.findChild<QLabel*>("libraryDetailGenre")->isVisible(),
            "The detail column shows an empty genre");
    // ── album/artist list of the library page ──────────────────────────────
    auto* group_box = window.findChild<QComboBox*>("libraryGroup");
    auto* groups = window.findChild<QListWidget*>("libraryGroups");
    auto* group_pane = window.findChild<QWidget*>("libraryGroupPane");
    require(group_box && groups && group_pane && group_box->count() == 3,
            "The library page lacks the album/artist list");
    require(group_pane->isHidden(), "The grouping list is shown in the title view");
    group_box->setCurrentIndex(1); settle(window); // Albums
    require(!group_pane->isHidden() && groups->count() > 0, "The album list stays empty");
    groups->setCurrentItem(groups->item(0)); settle(window);
    require(library_table->model()->rowCount() > 0 &&
                library_table->model()->rowCount() <= window.trackModel()->rowCount(),
            "The album filter broke the table");
    group_box->setCurrentIndex(2); settle(window); // Artists
    require(groups->count() > 0, "The artist list stays empty");
    group_box->setCurrentIndex(0); settle(window); // Titles
    require(group_pane->isHidden(), "The grouping list stays after the title view");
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
    // invented subscriptions and no device action that could run.
    auto dock = window.findChild<QDockWidget*>("podcastDock");
    auto feed_table = window.findChild<QTableView*>("podcastFeeds");
    auto episode_table = window.findChild<QTableView*>("podcastEpisodes");
    auto subscribe = window.findChild<QPushButton*>("podcastSubscribe");
    require(dock && feed_table && episode_table && subscribe, "Podcast pane is missing");
    require(feed_table->model()->rowCount() == 0 && episode_table->model()->rowCount() == 0,
            "Podcast pane fabricated subscriptions");
    require(!subscribe->isEnabled(), "Subscribing must need an open device");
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

        // ── applying the review: removals first, then the copy ──────────────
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
        const auto started = window.applyLibrarySync(actions, &apply_error);
        if (!started) std::cerr << "library sync: " << apply_error.toStdString() << '\n';
        require(started, "The library sync did not start");
        // The removals commit synchronously; the copy runs on the transfer worker
        // and reloads the database once it is done. Wait for that reload instead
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
        QElapsedTimer applying; applying.start();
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
        modal_guard.stop();
        require(window.lastError().isEmpty(), "The library sync reported an error");
        require(table->model()->rowCount() == 2, "The library sync did not apply");
        if (!copied) std::cerr << "titles: " << titles << " transfer: " << transfer_error.toStdString() << '\n';
        require(copied, "The copied track was not named after its file");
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
        sync_action->trigger(); settle(window);
        require(window.currentPage() == kPageSync, "The sync action did not open the sync page");
        auto sync_text = window.findChild<QLabel*>("syncPlanText");
        require(sync_text && !sync_text->text().isEmpty(), "The sync page shows no plan");
        require(sync_text->text().contains("Abgleich Sendung"),
                "The sync plan does not name the planned episode");
        require(window.deviceSummary().contains("iTunesPrefs.plist"), "The device summary lost its totals line");
        // ── the photo page follows photoBrowser.py: albums, grid, inspector ─
        auto photo_albums = window.findChild<QListWidget*>("photoAlbums");
        auto photo_grid = window.findChild<QListWidget*>("photoGrid");
        require(photo_albums && photo_grid, "The photo page lacks the albums pane or the grid");
        require(photo_albums->count() == 1, "The albums pane does not start with the all-photos entry");
        require(window.findChild<QLabel*>("photoViewerTitle")->text() == "No photo selected",
                "The photo inspector does not show the reference's empty state");
        require(!window.findChild<QPushButton*>("photoDelete")->isEnabled(),
                "The photo delete action is enabled without a photo");
        require(!window.findChild<QPushButton*>("photoNewAlbum")->isEnabled(),
                "The album action is enabled although album creation is not ported");
    // ── shell of window_layout.py: header, library pane, content, sidebar ──
    auto* header = window.findChild<QWidget*>("podsyncHeader");
    require(header && header->height() == 48 && window.findChild<QLabel*>("headerBrand") &&
                window.findChild<QLabel*>("headerBrand")->text() == "DeinTunes",
            "The header does not follow podsyncHeader.py");
    require(window.findChild<QWidget*>("podsyncLibrary") &&
                window.findChild<QLabel*>("librarySectionLocal") &&
                window.findChild<QLabel*>("librarySectionLocal")->text() == "ON THIS PC",
            "The library pane lacks the reference section header");
    require(window.findChild<QPushButton*>("libraryCategory0") &&
                window.findChild<QPushButton*>("libraryCategory4"),
            "The library categories are missing");
    require(window.findChild<QWidget*>("contentPane") && window.findChild<QLabel*>("locationBar"),
            "The content pane has no location bar");
    // The sidebar sits in the scrollable device pane (window_layout.py:72-84).
    require(window.findChild<QWidget*>("podsyncDevicePane") &&
                window.findChild<QWidget*>("podsyncDevicePane")->width() == 306,
            "The device pane does not follow window_layout.py");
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
    auto* settings_log = window.findChild<QLineEdit*>("settingsLogDir");
    require(settings_language && settings_theme && settings_log && settings_language->count() == 2 &&
                settings_theme->count() == 3,
            "The settings page lacks language, appearance or the log folder");
    require(window.findChild<QLabel*>("settingsPath")->text().endsWith("settings.json"),
            "The settings page does not name its file");
    // A change is written to the settings file of the data directory.
    settings_theme->setCurrentIndex(1); settle(window);
    require(window.findChild<QLabel*>("settingsStatus")->text().contains("settings.json"),
            "The settings page did not report the save");
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "The settings file was not written");
        const auto document = QJsonDocument::fromJson(stored.readAll()).object();
        require(document.value("theme_mode").toString() == "light", "The appearance was not stored");
    }
    settings_theme->setCurrentIndex(0); settle(window);
    // The language entry switches the window and stores the choice.
    settings_language->setCurrentIndex(1); settle(window);
    {
        QFile stored(window.findChild<QLabel*>("settingsPath")->text());
        require(stored.open(QIODevice::ReadOnly), "The settings file vanished");
        const auto document = QJsonDocument::fromJson(stored.readAll()).object();
        require(document.value("ui_language").toString() == "en", "The language was not stored");
    }
    settings_language->setCurrentIndex(0); settle(window);
    window.setEnglish(true); settle(window);
    // ── menu bar and connection indicator of the header (podsyncHeader.py) ──
    auto* menus = window.findChild<QMenuBar*>("headerMenus");
    require(menus && menus->parentWidget() == header && !menus->isNativeMenuBar(),
            "The menu bar is not part of the header");
    auto* connection = window.findChild<QLabel*>("headerConnection");
    require(connection && (connection->text() == "● CONNECTED" || connection->text() == "● DISCONNECTED"),
            "The header lacks the connection indicator");
    // Reference structure: New and Podcasts below Datei, Verwaltung below iPod,
    // both library submenus with the seven categories (podsyncHeader.py:36-90).
    auto* new_menu = window.findChild<QMenu*>("newMenu");
    // Two playlist entries plus the template submenu (localPlaylists.py:363-367).
    require(new_menu && new_menu->actions().size() == 3,
            "The New submenu of the file menu is missing");
    auto* presets = window.findChild<QMenu*>("smartPlaylistPresets");
    require(presets && presets->actions().size() == 3,
            "The smart playlist templates are not offered");
    require(window.findChild<QMenu*>("fileMenu")->findChild<QMenu*>("podcastMenu"),
            "The podcast menu is not nested in the file menu");
    auto* device_menu = window.findChild<QMenu*>("deviceMenu");
    auto* tools_menu = window.findChild<QMenu*>("deviceToolsMenu");
    require(device_menu && tools_menu && tools_menu->parentWidget() == device_menu,
            "The iPod menu lacks its Management submenu");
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
    // ── filter row of the library page (gridHeaderBar) ─────────────────────
    auto* library_filter = window.findChild<QLineEdit*>("libraryFilter");
    auto* library_sort = window.findChild<QComboBox*>("librarySort");
    require(library_filter && library_sort && library_sort->count() == 4,
            "The library page lacks the search field or the sort box");
    library_filter->setText("Track");
    require(search->text() == "Track", "The library search does not reach the filter path");
    library_filter->clear();
    search->clear();
    // The podcast page must offer a manual feed poll next to the dock button.
    require(window.findChild<QPushButton*>("podcastPageRefresh") != nullptr,
            "The podcast page has no refresh button");
    window.findChild<QPushButton*>("libraryCategory1")->click(); settle(window);
    require(window.currentPage() == kPageLibrary &&
                window.findChild<QLabel*>("locationBar")->text() == "Music",
            "A library category did not open its page or the location bar");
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
        require(dock->isVisible(), "The podcast pane did not appear for a device with subscriptions");
        require(feed_table->model()->rowCount() == 1, "The stored subscription is missing from the pane");
        require(episode_table->model()->rowCount() == 3, "The stored episodes are missing from the pane");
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
        // The podcast page shows the same catalogue as a grouped tree: one show
        // row whose three episodes appear when it is expanded (podcastTree.py).
        auto* page_tree = window.findChild<QTreeView*>(QStringLiteral("podcastPageTree"));
        require(page_tree != nullptr && page_tree->model() != nullptr,
                "The podcast page tree is missing");
        require(page_tree->model()->rowCount() == 1,
                "The podcast page does not list the stored subscription");
        const auto show_row = page_tree->model()->index(0, 0);
        require(page_tree->model()->canFetchMore(show_row),
                "A show must offer its episodes when expanded");
        page_tree->expand(show_row);
        settle(window);
        // The view fetches the children when its deferred layout runs; ask the
        // model too, so the check does not depend on painting.
        page_tree->model()->fetchMore(show_row);
        require(page_tree->model()->rowCount(show_row) == 3,
                "The podcast page does not list the stored episodes");
        // The window is in English here, so the stored state is shown as such.
        require(episode_table->model()->index(0, 3).data().toString() == "downloaded",
                "The episode status is not shown");
        require(window.findChild<QPushButton*>("podcastSettings")->isEnabled(),
                "A device subscription does not offer the storage settings");
        require(window.findChild<QPushButton*>("podcastApply")->isEnabled(),
                "A device subscription does not offer applying the storage rules");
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
        QDir(device).removeRecursively();
    }
    window.close();
}
}
int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try { checks(); std::cout << "Validated Qt model invariants, real DB loading, virtual rows, filters, playlists, Unicode, themes, sidebar pages, the podcast tree, failures and lifecycle\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
