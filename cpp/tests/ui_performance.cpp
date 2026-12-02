// SPDX-License-Identifier: MIT
// Opt-in whole-window benchmark. Uses actual SQLite/JSON stores in an isolated
// profile; never opens personal data or a physical device. Not a timing gate.
#include "window.hpp"
#include "host_index_fixture.hpp"
#include "podcast_store.hpp"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>
#include <QListView>
#include <QTableView>
#include <QPushButton>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QTreeView>
#include <algorithm>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace deintunes::desktop::qt;
namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
void make_index(const QString& file) {
    host_fixture::Connection connection(file); QSqlQuery query(connection.database);
    host_fixture::sql(query, "CREATE TABLE tracks(id INTEGER PRIMARY KEY,path TEXT UNIQUE NOT NULL,stamp TEXT NOT NULL,metadata TEXT NOT NULL,added REAL NOT NULL,plays INTEGER NOT NULL DEFAULT 0)");
    host_fixture::sql(query, "CREATE TABLE snapshots(configuration TEXT PRIMARY KEY,paths TEXT NOT NULL)");
    require(connection.database.transaction(), "Cannot begin performance fixture transaction");
    query.prepare("INSERT INTO tracks(id,path,stamp,metadata,added) VALUES(?,?,'v1:0:0',?,1700000000)");
    QJsonArray paths;
    for (int row = 0; row < 100000; ++row) {
        // Metadata-only fixture paths: no files are created or accessed here.
        // Short absolute paths keep 100k entries inside the production 64 MiB
        // index budget instead of benchmarking a deliberately rejected file.
        const auto path = QStringLiteral("C:/DT-benchmark/%1.mp3").arg(row);
        const auto key = host_fixture::key(path); const int kind = row % 10;
        QJsonObject metadata{{"path", path}, {"title", QStringLiteral("Titel %1").arg(row, 6, 10, QLatin1Char('0'))},
            {"artist", QStringLiteral("Artist %1").arg(row % 300)}, {"album", QStringLiteral("Album %1").arg(row % 2000)},
            {"genre", "Rock"}, {"duration_ms", 200000}, {"is_podcast", kind == 0}, {"is_audiobook", kind == 1},
            {"is_video", kind >= 2 && kind <= 4}, {"video_kind", kind == 2 ? "tv_show" : kind == 3 ? "movie" : "music_video"}};
        query.bindValue(0, row + 1); query.bindValue(1, key);
        query.bindValue(2, QString::fromUtf8(QJsonDocument(metadata).toJson(QJsonDocument::Compact)));
        require(query.exec(), "Cannot populate performance index"); paths.append(key);
    }
    query.prepare("INSERT INTO snapshots VALUES('benchmark',?)");
    query.addBindValue(QString::fromUtf8(QJsonDocument(paths).toJson(QJsonDocument::Compact)));
    require(query.exec() && connection.database.commit(), "Cannot finish performance index");
}
void make_podcasts(const QString& library) {
    std::vector<PodcastFeed> feeds;
    for (int show = 0; show < 100; ++show) {
        PodcastFeed feed; feed.title = "Podcast " + std::to_string(show); feed.author = "DeinTunes UI benchmark";
        feed.feed_url = "https://example.invalid/feed/" + std::to_string(show);
        for (int row = 0; row < 250; ++row) {
            PodcastEpisode episode; episode.guid = std::to_string(row); episode.title = "Episode " + std::to_string(row);
            episode.pub_date = 1794225600 - (show * 250 + row) * 60; episode.duration_seconds = 1800;
            episode.audio_url = "https://example.invalid/audio/" + std::to_string(row) + ".mp3";
            episode.description = "<p>Inhaltsangabe dieser Episode mit mehreren Themen und einer ausfuehrlichen Beschreibung. "
                                  "Es geht um Musik, Technik, Kultur und den Alltag. Eine Vorschau bleibt kompakt, die "
                                  "vollstaendige Inhaltsangabe wird nur auf ausdruecklichen Wunsch geoeffnet.</p>";
            feed.episodes.push_back(std::move(episode));
        }
        feeds.push_back(std::move(feed));
    }
    save_local_subscriptions(std::filesystem::path(library.toStdWString()), feeds);
}
void drain(int milliseconds) {
    QElapsedTimer timer; timer.start();
    do { QApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(1); }
    while (timer.elapsed() < milliseconds);
}
void settle(Window& window) {
    QElapsedTimer timer; timer.start();
    while (window.busy() && timer.elapsed() < 30000) drain(2);
    require(!window.busy(), "Whole-window benchmark operation timed out");
}
}
int main(int argc, char** argv) {
    QApplication application(argc, argv);
    try {
        QTemporaryDir profile; require(profile.isValid(), "Cannot create isolated performance profile");
        qputenv("PODSYNC_NATIVE_DATA_DIR", profile.path().toUtf8());
        const auto index = profile.filePath("media-index.sqlite3");
        QElapsedTimer setup; setup.start(); make_index(index); make_podcasts(profile.filePath("data/library"));
        QJsonObject report{{"tracks", 100000}, {"podcast_episodes", 25000}, {"fixture_setup_ms", setup.elapsed()}};
        QElapsedTimer clock; clock.start(); qint64 previous = 0, longest_gap = 0;
        QTimer heartbeat; heartbeat.setInterval(5);
        QObject::connect(&heartbeat, &QTimer::timeout, [&] {
            const auto now = clock.elapsed(); longest_gap = std::max(longest_gap, now - previous); previous = now;
        }); heartbeat.start();
        QElapsedTimer phase; phase.start();
        auto window = std::make_unique<Window>(false); window->resize(1400, 900); window->show(); drain(20);
        report.insert("window_construct_ms", phase.elapsed());
        QJsonArray samples;
        const auto measure = [&](const QString& name, auto operation) {
            drain(30); longest_gap = 0; previous = clock.elapsed(); phase.restart();
            operation();
            const auto handler_us = phase.nsecsElapsed() / 1000;
            settle(*window); drain(20);
            QJsonObject sample{{"operation", name}, {"handler_us", handler_us}, {"elapsed_ms", phase.elapsed()}, {"max_event_gap_ms", longest_gap}};
            samples.append(sample);
            std::cout << name.toStdString() << ": " << phase.elapsed() << " ms, event gap " << longest_gap << " ms\n" << std::flush;
        };
        measure("open_100000_track_index", [&] { window->openHostIndex(index, "benchmark"); });
        if (!window->lastError().isEmpty())
            throw std::runtime_error("Performance index was refused: " + window->lastError().toStdString());
        require(window->trackModel()->rowCount() == 50000,
                "The benchmark did not load the expected 50k music titles from its 100k records");
        window->findChild<QAction*>("viewLocal0")->trigger();
        settle(*window);
        auto* view = window->findChild<QComboBox*>("libraryView");
        auto* gallery = window->findChild<QListView*>("albumGallery");
        auto* back = window->findChild<QPushButton*>("albumBack");
        auto* titles = window->findChild<QTableView*>("libraryTable");
        auto* search = window->findChild<QLineEdit*>("libraryFilter");
        for (int repeat = 0; repeat < 3; ++repeat) {
            QString query = QStringLiteral("tItEl 0");
            for (const int expected : {5000, 500, 50, 5}) {
                query += QLatin1Char('9');
                measure(QStringLiteral("title_search_%1_run_%2").arg(expected).arg(repeat),
                        [&] { search->setText(query); });
                require(titles->model()->rowCount() == expected, "Title search returned the wrong set of tracks");
            }
            search->clear();
            require(titles->model()->rowCount() == 50000, "Clearing the title search lost tracks");
        }
        for (int repeat = 0; repeat < 3; ++repeat) {
            measure(QStringLiteral("open_albums_run_%1").arg(repeat), [&] { view->setCurrentIndex(1); });
            for (const int album : {1995, 1996, 1997}) {
                const auto matches = gallery->model()->match(gallery->model()->index(0, 0), Qt::UserRole,
                    QStringLiteral("Album %1").arg(album), 1, Qt::MatchExactly);
                require(!matches.empty(), "Benchmark album missing");
                measure(QStringLiteral("pick_album_%1_run_%2").arg(album).arg(repeat),
                        [&] { gallery->clicked(matches.front()); });
                require(titles->isVisible() && titles->model()->rowCount() == 50, "Benchmark selected a different set of tracks");
                measure(QStringLiteral("back_to_albums_%1_run_%2").arg(album).arg(repeat), [&] { back->click(); });
                require(gallery->isVisible(), "Benchmark did not return to the album gallery");
            }
            view->setCurrentIndex(0);
        }
        for (int repeat = 0; repeat < 3; ++repeat) {
            for (const int category : {0, 4, 2, 1}) {
                measure(QStringLiteral("category_%1_run_%2").arg(category).arg(repeat), [&] {
                    window->findChild<QAction*>(QStringLiteral("viewLocal%1").arg(category))->trigger();
                });
            }
            measure(QStringLiteral("latest_25000_run_%1").arg(repeat), [&] {
                window->findChild<QAction*>("podcastLatest")->trigger();
                auto* range = window->findChild<QComboBox*>("podcastLatestRange");
                range->setCurrentIndex(range->findData(0));
            });
            require(window->findChild<QTreeView*>("podcastPageTree")->model()->rowCount() == 25000,
                    "The benchmark did not display all 25k podcast episodes");
            for (const auto* theme : {"theme1", "theme2"})
                measure(QString::fromLatin1(theme) + QStringLiteral("_run_%1").arg(repeat), [&] {
                    window->findChild<QAction*>(QString::fromLatin1(theme))->trigger();
                });
        }
        report.insert("samples", samples); report.insert("profile", profile.path());
        QSaveFile output("cpp/build-Qt-Release/ui-performance.json"); require(output.open(QIODevice::WriteOnly), "Cannot write performance report");
        output.write(QJsonDocument(report).toJson(QJsonDocument::Indented)); require(output.commit(), "Cannot commit performance report");
        window->close(); window.reset();
        if (application.arguments().contains("--keep-profile")) {
            profile.setAutoRemove(false); std::cout << "Preserved isolated profile: " << profile.path().toStdString() << '\n';
        }
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
