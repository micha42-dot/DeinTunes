// SPDX-License-Identifier: MIT
#include "window.hpp"
#include "host_index_fixture.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <QAbstractItemModelTester>
#include <QAction>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QEventLoop>
#include <QLineEdit>
#include <QLabel>
#include <QTableView>
#include <QTemporaryDir>
#include <QThread>
#include <QTreeView>
#include <algorithm>
#include <iostream>

using namespace deintunes::ipod;
using namespace deintunes::desktop;
using namespace deintunes::desktop::qt;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void put(Bytes& bytes, std::size_t at, std::uint32_t value) { for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (i * 8)); }
Bytes header(const char* magic, std::size_t size) { Bytes bytes(size); std::copy_n(magic, 4, bytes.begin()); put(bytes, 4, static_cast<std::uint32_t>(size)); return bytes; }
Bytes database(std::size_t count) {
    auto root = header("mhbd", 244); put(root, 12, 1); put(root, 16, 79); put(root, 20, 2);
    auto tracks = header("mhlt", 12); put(tracks, 8, static_cast<std::uint32_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        RecordDocument row; row.header = header("mhit", 212);
        set_record_unsigned(row, "track_id", i + 1); set_record_unsigned(row, "db_track_id", 0xfedcba9800000000ULL + i);
        set_record_unsigned(row, "length", i == 3 ? 3661000 : (i + 1) * 1000); set_record_unsigned(row, "media_type", i == 1 || i == 2 ? 4 : 1);
        row.metadata = {write_mhod_text(1, "Track " + std::to_string(i + 1)), write_mhod_text(4, i == 1 ? "Stra\xc3\x9f" "e" : "Artist"), write_mhod_text(3, "Album")};
        const auto bytes = write_record(row); tracks.insert(tracks.end(), bytes.begin(), bytes.end());
    }
    auto track_ds = header("mhsd", 16); put(track_ds, 12, 1); track_ds.insert(track_ds.end(), tracks.begin(), tracks.end()); put(track_ds, 8, static_cast<std::uint32_t>(track_ds.size()));
    RecordDocument playlist; playlist.header = header("mhyp", 108); set_record_unsigned(playlist, "playlist_id", 900);
    playlist.metadata = {write_mhod_text(1, "Manual")};
    if (count >= 3) for (const auto id : {3U, 1U, 3U}) { PlaylistEntryValues entry; entry.track_id = id; entry.position = static_cast<std::uint32_t>(playlist.entries.size()); playlist.entries.push_back(read_record(write_playlist_entry(entry))); }
    auto lists = header("mhlp", 12); put(lists, 8, 1); const auto bytes = write_record(playlist); lists.insert(lists.end(), bytes.begin(), bytes.end());
    auto playlist_ds = header("mhsd", 16); put(playlist_ds, 12, 2); playlist_ds.insert(playlist_ds.end(), lists.begin(), lists.end()); put(playlist_ds, 8, static_cast<std::uint32_t>(playlist_ds.size()));
    root.insert(root.end(), track_ds.begin(), track_ds.end()); root.insert(root.end(), playlist_ds.begin(), playlist_ds.end()); put(root, 8, static_cast<std::uint32_t>(root.size())); return root;
}
void settle(Window& window) {
    QElapsedTimer timer; timer.start();
    do { QApplication::processEvents(QEventLoop::AllEvents, 20); QThread::msleep(1); } while (window.busy() && timer.elapsed() < 10000);
    require(!window.busy(), "Qt viewer operation timed out");
}
void checks() {
    QTemporaryDir temporary(QDir::tempPath() + "/deintunes-qt-test-XXXXXX"); temporary.setAutoRemove(false);
    require(temporary.isValid() && QFileInfo(temporary.path()).dir().absolutePath() == QDir::tempPath(), "Unexpected Qt test directory");
    const auto file = temporary.path() + "/iTunesDB";
    const auto bad = temporary.path() + "/bad.db";
    const auto host = temporary.path() + "/media-index.sqlite3";
    struct Cleanup { QString file, bad, host, directory; ~Cleanup() { QFile::remove(file); QFile::remove(bad); for (const auto& suffix : {"", "-wal", "-shm", "-journal"}) QFile::remove(host + suffix); QDir().rmdir(directory); } } cleanup{file, bad, host, temporary.path()};
    { QFile out(file); require(out.open(QIODevice::WriteOnly), "Cannot create Qt database fixture"); const auto bytes = database(5); require(out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()) == static_cast<qint64>(bytes.size()), "Qt fixture write failed"); }
    { QFile out(bad); require(out.open(QIODevice::WriteOnly) && out.write("bad", 3) == 3, "Cannot create malformed fixture"); }
    Window window; window.show();
    auto table = window.findChild<QTableView*>("trackTable"); auto tree = window.findChild<QTreeView*>("sourceTree"); auto search = window.findChild<QLineEdit*>("librarySearch");
    require(table && tree && search && table->model()->rowCount() == 0, "Viewer fabricated initial rows");
    QAbstractItemModelTester trackTester(table->model(), QAbstractItemModelTester::FailureReportingMode::Fatal);
    QAbstractItemModelTester sourceTester(tree->model(), QAbstractItemModelTester::FailureReportingMode::Fatal);
    int heartbeats = 0; QTimer heartbeat; heartbeat.setInterval(1); QObject::connect(&heartbeat, &QTimer::timeout, [&] { ++heartbeats; }); heartbeat.start();
    window.openDatabase(file); settle(window);
    require(window.lastError().isEmpty() && table->model()->rowCount() == 5 && heartbeats > 0, "Viewer did not load real rows asynchronously");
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
    { QFile out(file); require(out.open(QIODevice::WriteOnly | QIODevice::Truncate), "Cannot expand fixture"); const auto bytes = database(4096); require(out.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()) == static_cast<qint64>(bytes.size()), "Large fixture write failed"); }
    window.openDatabase(file); settle(window);
    require(table->model()->rowCount() == 4096 && window.findChildren<QWidget*>().size() < 200, "Table is not virtual or was truncated to one page");
    require(window.trackModel()->track(4095), "End of virtual table is unavailable");
    host_fixture::write(host);
    auto pc_tree = window.findChild<QTreeView*>("pcSourceTree"); require(pc_tree, "PC source tree is missing");
    QAbstractItemModelTester pcTester(pc_tree->model(), QAbstractItemModelTester::FailureReportingMode::Fatal);
    window.openHostIndex(host); settle(window);
    require(window.lastError().isEmpty() && table->model()->rowCount() == 1 && window.trackModel()->track(0)->title == "PC Track 1", "PC view did not start with music titles from its completed scan");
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
    window.close();
}
}
int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try { checks(); std::cout << "Validated Qt model invariants, real DB loading, virtual rows, filters, playlists, Unicode, themes, failures and lifecycle\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
