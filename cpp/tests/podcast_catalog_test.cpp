// SPDX-License-Identifier: MIT
// End-to-end check of the podcast catalogue: subscribe, refresh, download,
// remove — against a local server and a real device folder.
#include "podcast_catalog.hpp"
#include "podcast_store.hpp"
#include <QBuffer>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QImage>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QUuid>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

namespace {

using namespace deintunes::desktop::qt;
namespace fs = std::filesystem;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string read_all(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

std::string payload_of(std::size_t size) {
    std::string bytes(size, '\0');
    for (std::size_t index = 0; index < size; ++index) bytes[index] = static_cast<char>('a' + index % 26);
    return bytes;
}

// Serves one feed and its episode files.
class TestServer : public QTcpServer {
public:
    QByteArray feed, audio, artwork;
    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(serverPort()); }

    TestServer() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (auto* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { serve(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

private:
    void serve(QTcpSocket* socket) {
        const auto request = socket->property("pending").toByteArray() + socket->readAll();
        if (!request.contains("\r\n\r\n")) {
            socket->setProperty("pending", request);
            return;
        }
        const auto path = QString::fromUtf8(request).section(QStringLiteral(" "), 1, 1);
        QByteArray body;
        QByteArray type = "audio/mpeg";
        int status = 200;
        if (path == QLatin1String("/feed.xml")) {
            body = feed;
            type = "application/rss+xml";
        } else if (path.startsWith(QLatin1String("/ep-"))) {
            body = audio;
        } else if (path == QLatin1String("/cover.png")) {
            body = artwork;
            type = "image/png";
        } else {
            status = 404;
            type = "text/plain";
        }
        QByteArray head = "HTTP/1.0 " + QByteArray::number(status) + (status == 200 ? " OK\r\n" : " Not Found\r\n");
        head += "Content-Type: " + type + "\r\n";
        head += "Etag: \"v1\"\r\nAccept-Ranges: bytes\r\n";
        head += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
        socket->write(head);
        socket->write(body);
        socket->flush();
        socket->disconnectFromHost();
    }
};

std::optional<PodcastProgress> wait_for(PodcastCatalog& catalog, int timeout_ms = 30000) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeout_ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        if (auto finished = catalog.take_finished()) return finished;
        QThread::msleep(2);
    }
    return std::nullopt;
}

void checks(const fs::path& base) {
    const auto root = base / "ipod";
    fs::create_directories(root / "iPod_Control");
    const auto directory = base / "downloads";
    const auto audio = payload_of(30000);

    TestServer server;
    require(server.listen(QHostAddress::LocalHost), "The test server could not listen");
    server.audio = QByteArray(audio.data(), static_cast<int>(audio.size()));
    // The show's artwork the feed advertises (podcasts/artwork.py caches it).
    {
        QImage cover(96, 96, QImage::Format_ARGB32);
        cover.fill(QColor(30, 90, 170));
        QBuffer encoded(&server.artwork);
        encoded.open(QIODevice::WriteOnly);
        require(cover.save(&encoded, "PNG"), "The artwork fixture could not be written");
    }
    const auto base_url = server.url();
    server.feed = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<rss version=\"2.0\" xmlns:itunes=\"http://www.itunes.com/dtds/podcast-1.0.dtd\">\n"
        "<channel><title>Sendung</title><itunes:author>Redaktion</itunes:author><language>de</language>\n"
        "<itunes:image href=\"%1/cover.png\"/>\n"
        "<item><title>Folge 1</title><guid>ep-1</guid>"
        "<pubDate>Mon, 05 Feb 2024 10:00:00 GMT</pubDate><itunes:duration>10:00</itunes:duration>\n"
        "<enclosure url=\"%1/ep-1.mp3\" type=\"audio/mpeg\" length=\"30000\"/></item>\n"
        "<item><title>Folge 2</title><guid>ep-2</guid>"
        "<pubDate>Tue, 06 Feb 2024 10:00:00 GMT</pubDate>\n"
        "<enclosure url=\"%1/ep-2.mp3\" type=\"audio/mpeg\" length=\"30000\"/></item>\n"
        "</channel></rss>\n").arg(base_url).toUtf8();

    PodcastCatalog catalog;
    std::string error;
    require(catalog.open(root, error, directory), "Opening an empty device folder failed: " + error);
    require(catalog.opened() && catalog.feeds().empty(), "An empty device must have no subscriptions");

    // ── subscribe ────────────────────────────────────────────────────────
    catalog.subscribe(base_url.toStdString() + "/feed.xml");
    const auto subscribed = wait_for(catalog);
    require(subscribed && subscribed->task == PodcastTask::done, "Subscribing did not finish");
    auto feeds = catalog.feeds();
    require(feeds.size() == 1, "The subscription was not stored");
    require(feeds[0].title == "Sendung" && feeds[0].episodes.size() == 2, "The feed was not parsed");
    require(feeds[0].episodes[0].guid == "ep-1" && feeds[0].episodes[1].guid == "ep-2",
            "Episodes are missing or misordered");
    require(feeds[0].last_refreshed > 1.7e9, "The refresh time was not stored");
    const auto saved = load_subscriptions(root);
    require(saved.size() == 1 && saved[0].feed_url == feeds[0].feed_url,
            "The device file does not hold the feed");
    // The show's picture is cached next to the subscriptions (podcastBrowser.py:2618,
    // artwork.py:202-297): a JPEG below artwork-cache, addressed relatively.
    require(feeds[0].artwork_path.rfind("artwork-cache/", 0) == 0,
            "The subscribed show has no cached artwork path, got \"" + feeds[0].artwork_path + "\"");
    const auto artwork_file = root / "iPod_Control" / "iOpenPodPodcasts" / feeds[0].artwork_path;
    require(fs::is_regular_file(artwork_file), "The cached artwork file is missing");
    require(saved[0].artwork_path == feeds[0].artwork_path,
            "The stored subscription lost its artwork path");

    // ── refresh keeps local state ────────────────────────────────────────
    catalog.refresh(0);
    const auto refreshed = wait_for(catalog);
    require(refreshed && refreshed->task == PodcastTask::done, "Refreshing did not finish");
    feeds = catalog.feeds();
    require(feeds.size() == 1 && feeds[0].episodes.size() == 2, "Refreshing changed the episodes");

    // ── store batching of "Alle Feeds aktualisieren" ──────────────────────────────
    // The chain suspends the store and writes once at its end: the PC file carries every
    // episode description, so one write per feed rewrote tens of megabytes over and over
    // (which is what made the window crawl with 61 subscriptions).
    const auto subscriptions_file =
        root / "iPod_Control" / "iOpenPodPodcasts" / "subscriptions.json";
    require(fs::exists(subscriptions_file), "The subscription file was not written");
    const auto saved_time = fs::last_write_time(subscriptions_file);
    catalog.suspend_store(true);
    catalog.refresh(0);
    const auto batched = wait_for(catalog);
    require(batched && batched->task == PodcastTask::done, "The batched refresh did not finish");
    require(fs::last_write_time(subscriptions_file) == saved_time,
            "A refresh with a suspended store must not rewrite the subscription file");
    catalog.flush_store();
    require(fs::last_write_time(subscriptions_file) == saved_time,
            "A suspended flush must not rewrite the subscription file");
    catalog.suspend_store(false);
    catalog.flush_store();
    require(load_subscriptions(root).size() == 1,
            "The single store at the end of the chain lost the subscription");

    // ── refresh_all: one run for every feed (podcastBrowser.py:2612-2623) ─────────
    catalog.refresh_all();
    const auto all = wait_for(catalog);
    require(all && all->task == PodcastTask::done, "Refreshing all feeds did not finish");
    require(all->message == "1/1",
            "refresh_all must report <refreshed>/<total>, got \"" + all->message + "\"");
    require(load_subscriptions(root).size() == 1, "refresh_all dropped the subscription");

    // ── download ─────────────────────────────────────────────────────────
    catalog.download(0, 0, directory);
    const auto downloaded = wait_for(catalog);
    require(downloaded && downloaded->task == PodcastTask::done,
            "Downloading did not finish: " + (downloaded ? downloaded->error : std::string("timeout")));
    PodcastFeed reconciled_feed;
    feeds = catalog.feeds();
    const auto episode = feeds[0].episodes[0];
    require(episode.status == std::string(podcast_status_downloaded), "The episode status was not stored");
    require(!episode.downloaded_path.empty() && fs::exists(fs::path(episode.downloaded_path)),
            "The downloaded file is missing");
    require(read_all(fs::path(episode.downloaded_path)) == audio, "The downloaded bytes differ");
    require(episode.size_bytes == audio.size(), "The stored size is wrong");
    const auto stored = load_subscriptions(root);
    require(stored.size() == 1 && stored[0].episodes.size() == 1,
            "Only episodes with local state belong in the device file");
    require(stored[0].episodes[0].downloaded_path == episode.downloaded_path,
            "The stored path does not match the downloaded file");
    require(stored[0].episodes[0].status == std::string(podcast_status_downloaded),
            "The stored status does not match");

    // ── listening mark and download removal (podcastTree.py:212-215) ──────────────
    catalog.set_listened(0, 0, true);
    const auto marked = wait_for(catalog);
    require(marked && marked->task == PodcastTask::done, "Marking an episode did not finish");
    feeds = catalog.feeds();
    require(feeds[0].episodes[0].listened_override == true,
            "The listening override was not stored");
    require(load_subscriptions(root)[0].episodes[0].listened_override == true,
            "The listening override did not reach the file");
    const auto downloaded_file = fs::path(feeds[0].episodes[0].downloaded_path);
    catalog.remove_download(0, 0);
    const auto removed_download = wait_for(catalog);
    require(removed_download && removed_download->task == PodcastTask::done,
            "Removing the download did not finish");
    feeds = catalog.feeds();
    require(feeds[0].episodes[0].downloaded_path.empty(), "The download path stayed");
    require(!fs::exists(downloaded_file), "The downloaded file was not removed");
    require(feeds[0].episodes[0].status == std::string(podcast_status_not_downloaded),
            "The episode kept its downloaded status");
    // The sections below expect the downloaded file again.
    catalog.download(0, 0, directory);
    const auto re_downloaded = wait_for(catalog);
    require(re_downloaded && re_downloaded->task == PodcastTask::done,
            "Downloading the episode again did not finish");
    require(fs::exists(downloaded_file), "The episode was not downloaded again");

    // ── reconciliation with the device ───────────────────────────────────
    // The device reports the downloaded episode as a podcast track, so the
    // catalogue has to adopt the link and the playback state.
    DevicePodcastTrack on_device;
    on_device.track_id = 42;
    on_device.media_type = 0x04;
    on_device.title = "Folge 1";
    on_device.album = "Sendung";
    on_device.enclosure_url = base_url.toStdString() + "/ep-1.mp3";
    on_device.play_count = 2;
    on_device.last_played = 1700000000;
    require(catalog.reconcile({on_device}), "The reconciliation reported no change");
    reconciled_feed = catalog.feeds()[0];
    require(reconciled_feed.episodes[0].status == std::string(podcast_status_on_ipod),
            "The reconciled status was not stored");
    require(reconciled_feed.episodes[0].ipod_db_track_id == 42, "The track link was not stored");
    require(reconciled_feed.episodes[0].play_count == 2, "The playback was not taken over");
    const auto linked = load_subscriptions(root);
    require(linked.size() == 1 && linked[0].episodes.size() == 1, "The device file lost the episode");
    require(linked[0].episodes[0].status == std::string(podcast_status_on_ipod) &&
                linked[0].episodes[0].ipod_db_track_id == 42,
            "The device file does not hold the reconciled state");
    require(!catalog.reconcile({on_device}), "A second pass must not report a change");

    DevicePodcastTrack extra;
    extra.track_id = 43;
    extra.media_type = 0x04;
    extra.title = "An episode without a subscription";
    extra.album = "Another show";
    const auto subscriptions = podcast_subscriptions_path(root);
    fs::last_write_time(subscriptions, fs::file_time_type::clock::now() - std::chrono::hours(24));
    const auto saved_at = fs::last_write_time(subscriptions);
    require(catalog.reconcile({on_device, extra}) && !catalog.reconcile({on_device, extra}),
            "An unchanged device-only show triggered another catalogue rebuild");
    extra.play_count = 3;
    require(catalog.reconcile({on_device, extra}) && catalog.feeds().back().episodes[0].play_count == 3,
            "New play counts on the same device track were ignored");
    require(catalog.reconcile({on_device}) && fs::last_write_time(subscriptions) == saved_at,
            "Device-only changes rewrote the subscriptions file");

    catalog.remove_download(0, 0);
    const auto removed_local_copy = wait_for(catalog);
    require(removed_local_copy && removed_local_copy->task == PodcastTask::done && !fs::exists(downloaded_file),
            "Removing the PC copy of a linked episode failed");
    const auto device_copy = catalog.feeds()[0].episodes[0];
    require(device_copy.downloaded_path.empty() && device_copy.status == podcast_status_on_ipod &&
                device_copy.ipod_db_track_id == 42 && device_copy.audio_url == on_device.enclosure_url,
            "Removing the PC download lost the enclosure or device link");
    catalog.download(0, 0, directory);
    const auto restored_local_copy = wait_for(catalog);
    require(restored_local_copy && restored_local_copy->task == PodcastTask::done &&
                catalog.feeds()[0].episodes[0].status == podcast_status_on_ipod &&
                read_all(downloaded_file) == audio,
            "Redownloading must restore the file and preserve the device status");

    // Kept PC episodes survive opening the catalogue again and merge on re-subscribe.
    const auto library = base / "library";
    auto kept_feed = catalog.feeds().front();
    kept_feed.artwork_path.clear();
    save_local_subscriptions(library, std::vector<PodcastFeed>{kept_feed});
    PodcastCatalog local;
    require(local.open_local(library, error) && local.feeds().front().has_subscription(),
            "An old-format subscription must remain active");
    local.remove(0, PodcastRemoval::keep_downloads);
    const auto kept = wait_for(local);
    require(kept && kept->task == PodcastTask::done && local.open_local(library, error),
            "Keeping and reopening downloaded episodes failed");
    const auto archive = local.feeds();
    require(archive.size() == 1 && !archive.front().has_subscription() &&
                archive.front().episodes.size() == 1 && read_all(downloaded_file) == audio,
            "The library copy included episodes without downloads or lost the downloaded file");
    local.refresh_all();
    const auto refreshed_archive = wait_for(local);
    require(refreshed_archive && refreshed_archive->message == "0/0" &&
                local.feeds().front().episodes.size() == 1,
            "Refreshing all subscriptions fetched a podcast with an ended subscription");
    local.subscribe(kept_feed.feed_url);
    const auto resubscribed = wait_for(local);
    require(resubscribed && resubscribed->task == PodcastTask::done, "Re-subscribing failed");
    const auto rejoined = local.feeds();
    require(rejoined.size() == 1 && rejoined.front().has_subscription() &&
                rejoined.front().episodes.size() == 2 &&
                rejoined.front().episodes.front().downloaded_path == archive.front().episodes.front().downloaded_path,
            "Re-subscribing duplicated the podcast or lost its kept download");

    // ── remove ───────────────────────────────────────────────────────────
    catalog.remove(0);
    const auto removed = wait_for(catalog);
    require(removed && removed->task == PodcastTask::done, "Removing did not finish");
    require(catalog.feeds().empty(), "The subscription was not removed");
    require(load_subscriptions(root).empty(), "The device file still holds the removed subscription");
    require(fs::exists(fs::path(episode.downloaded_path)),
            "Removing a subscription must keep downloaded episodes");

    // ── a malformed device file is refused, not replaced ─────────────────
    const auto store = podcast_subscriptions_path(root);
    {
        std::ofstream out(store, std::ios::binary | std::ios::trunc);
        out << "not json";
    }
    PodcastCatalog refusing;
    std::string refusal;
    require(!refusing.open(root, refusal), "A malformed subscription file must be refused");
    require(!refusal.empty() && read_all(store) == "not json", "The malformed file was touched");
    require(refusing.load_error() == refusal, "The load error was not kept");
}

} // namespace

void removal_checks(const fs::path& base) {
    const auto library = base / "removal";
    const auto downloads = local_podcast_directory(library) / "downloads";
    fs::create_directories(downloads);
    const auto original = library / "itunes.mp3";
    const auto shared = downloads / "shared.mp3";
    const auto managed = downloads / "episode.mp3";
    std::ofstream(original) << "original";
    std::ofstream(shared) << "shared";
    std::ofstream(managed) << "managed";

    PodcastFeed feed;
    feed.feed_url = "https://example.invalid/first";
    for (const auto& file : {original, shared, shared, managed}) {
        PodcastEpisode episode;
        episode.guid = std::to_string(feed.episodes.size());
        episode.status = podcast_status_downloaded;
        episode.downloaded_path = QString::fromStdU16String(file.u16string()).toStdString();
        feed.episodes.push_back(episode);
    }
    auto kept = feed;
    kept.feed_url = "https://example.invalid/kept";
    kept.subscribed = false;
    kept.episodes = {feed.episodes[1]};
    save_local_subscriptions(library, std::vector<PodcastFeed>{feed, kept});

    PodcastCatalog catalog;
    std::string error;
    require(catalog.open_local(library, error), "Cannot open the removal fixture");
    catalog.change_episodes({{0, 0}, {0, 1}, {0, 3}}, EpisodeChange::remove_download);
    const auto removed = wait_for(catalog);
    require(removed && removed->task == PodcastTask::done && removed->completed == 3 &&
                catalog.open_local(library, error), "Cannot remove the selected downloads and reopen the library");
    const auto remaining = catalog.feeds();
    require(read_all(original) == "original" && read_all(shared) == "shared" && !fs::exists(managed),
            "Removing episodes must keep imports and shared files and delete unshared downloads");
    require(remaining[0].episodes[0].downloaded_path.empty() &&
                remaining[0].episodes[0].status == podcast_status_not_downloaded &&
                remaining[0].episodes[1].downloaded_path.empty() &&
                podcast_episode_has_download(remaining[0].episodes[2]),
            "Removed downloads returned on reopen or another episode lost its file");
    catalog.remove_download(1, 0);
    const auto last_kept = wait_for(catalog);
    require(last_kept && last_kept->task == PodcastTask::done &&
                load_local_subscriptions(library).size() == 1 && read_all(shared) == "shared",
            "The last retained episode left an empty podcast or deleted a shared file");
    catalog.remove_download(0, 2);
    const auto last_shared = wait_for(catalog);
    require(last_shared && last_shared->task == PodcastTask::done && !fs::exists(shared),
            "The last remaining reference did not remove the download");

    const auto device = base / "removal-ipod";
    save_subscriptions(device, std::vector<PodcastFeed>{feed});
    require(catalog.open(device, error, downloads), "Cannot open the device removal fixture");
    catalog.remove_download(0, 0);
    const auto detached = wait_for(catalog);
    require(detached && detached->task == PodcastTask::done && read_all(original) == "original" &&
                catalog.episode({0, 0})->downloaded_path.empty(),
            "A device subscription must never delete an imported original");
}

void settings_checks(const fs::path& base) {
    const auto root = base / "settings-ipod";
    fs::create_directories(root / "iPod_Control");
    PodcastFeed feed;
    feed.feed_url = "https://example.invalid/feed.xml";
    feed.title = "Sendung";
    save_subscriptions(root, std::vector<PodcastFeed>{feed});
    PodcastCatalog catalog;
    std::string error;
    require(catalog.open(root, error), "Opening the saved subscriptions failed: " + error);
    catalog.set_favorite(0, true);
    require(!catalog.update_settings(0, 5, "next", true, "1_week", "replace"),
            "A pending catalogue task must not be overwritten by a settings change");
    const auto favorite = wait_for(catalog);
    require(favorite && favorite->task == PodcastTask::done && catalog.feed(0)->favorite &&
                catalog.feed(0)->episode_slots == 3, "The pending catalogue update was lost");
    require(catalog.update_settings(0, 12, "next", true, "1_week", "replace"),
            "Valid storage settings were refused");
    const auto saved = load_subscriptions(root);
    require(saved.size() == 1 && saved[0].episode_slots == 12 && saved[0].fill_mode == "next" &&
                saved[0].clear_when_listened && saved[0].clear_older_than == "1_week" &&
                saved[0].clear_method == "replace",
            "The storage settings were not stored");
    require(!catalog.update_settings(5, 3, "newest", false, "never", "remove"),
            "An unknown feed index was accepted");
    // A hand-edited file must not smuggle in a mode the model does not define.
    require(catalog.update_settings(0, 3, "bogus", false, "sometimes", "bogus"),
            "Unknown values must be ignored instead of refusing the update");
    const auto after = load_subscriptions(root);
    require(after[0].episode_slots == 3 && after[0].fill_mode == "next" &&
                after[0].clear_older_than == "1_week" && after[0].clear_method == "replace" &&
                !after[0].clear_when_listened,
            "Invalid values overwrote the stored rules");
    const auto file = podcast_subscriptions_path(root);
    fs::rename(file, file.parent_path() / "backup.json");
    fs::create_directory(file);
    bool failed = false;
    try {
        catalog.update_settings(0, 8, "newest", true, "never", "remove");
    } catch (const std::exception&) {
        failed = true;
    }
    require(failed && catalog.feed(0)->episode_slots == 3 && catalog.feed(0)->fill_mode == "next",
            "A failed save replaced the in-memory settings");
    catalog.set_favorite(0, false);
    const auto rejected = wait_for(catalog);
    require(rejected && rejected->task == PodcastTask::failed && catalog.feed(0)->favorite,
            "A failed asynchronous save replaced the in-memory favorite");
}

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    try {
        const auto base = fs::temp_directory_path() /
                          ("deintunes-podcast-catalog-" + QUuid::createUuid().toString().toStdString());
        fs::create_directories(base);
        checks(base);
        removal_checks(base);
        settings_checks(base);
        std::error_code ignored;
        fs::remove_all(base, ignored);
        std::cout << "Validated the podcast catalogue: subscribe, refresh, download, remove, storage "
                     "settings and refusal\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
