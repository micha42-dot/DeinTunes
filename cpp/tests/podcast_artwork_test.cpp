// SPDX-License-Identifier: MIT
// Artwork cache of the podcast catalogue: reference podcasts/artwork.py
// (prepare_artwork_bytes, resolve_local_artwork_path, cache_feed_artwork).
#include "podcast_artwork.hpp"
#include "podcast_search.hpp"
#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QHostAddress>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QUrl>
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

QByteArray png_of(int width, int height, const QColor& colour) {
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(colour);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    if (!image.save(&buffer, "PNG")) throw std::runtime_error("The fixture PNG could not be written");
    return bytes;
}

// Serves one image; counts the requests so a cache hit is visible.
class ImageServer : public QTcpServer {
public:
    QByteArray body;
    int requests = 0;

    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(serverPort()); }

    ImageServer() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (auto* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                    if (!socket->readAll().contains("\r\n\r\n")) return;
                    ++requests;
                    QByteArray head = "HTTP/1.0 200 OK\r\nContent-Type: image/png\r\n";
                    head += "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n";
                    socket->write(head);
                    socket->write(body);
                    socket->flush();
                    socket->disconnectFromHost();
                });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }
};
void checks() {
    // ── prepare_artwork_bytes (artwork.py:178-199) ────────────────────────────────
    const auto source = png_of(80, 60, QColor(200, 30, 90));
    const auto prepared = prepare_podcast_artwork(
        std::string(source.constData(), static_cast<std::size_t>(source.size())));
    require(prepared.size() >= 64, "A valid PNG did not become a JPEG");
    const QImage decoded = QImage::fromData(reinterpret_cast<const uchar*>(prepared.data()),
                                            static_cast<int>(prepared.size()));
    require(!decoded.isNull(), "The prepared artwork does not decode");
    require(decoded.size() == QSize(80, 60), "The prepared artwork changed its size");
    require(prepare_podcast_artwork("short") == std::string{},
            "A byte run shorter than an image header was accepted");
    require(prepare_podcast_artwork(std::string(200, 'x')) == std::string{},
            "Garbage was accepted as an image");
    const auto large = png_of(3000, 1500, QColor(10, 10, 10));
    const auto shrunk = prepare_podcast_artwork(
        std::string(large.constData(), static_cast<std::size_t>(large.size())));
    const QImage shrunk_image = QImage::fromData(reinterpret_cast<const uchar*>(shrunk.data()),
                                                 static_cast<int>(shrunk.size()));
    require(!shrunk_image.isNull() && shrunk_image.width() == 1400,
            "A large image was not limited to 1400 px");

    // ── resolve_local_artwork_path (artwork.py:57-102) ───────────────────────────
    const fs::path directory = fs::temp_directory_path() / "deintunes-artwork-resolution";
    require(resolve_podcast_artwork("artwork-cache/a.jpg", directory) ==
                directory / fs::path("artwork-cache") / "a.jpg",
            "A relative cache path is not resolved against the podcast directory");
    require(resolve_podcast_artwork("http://example.invalid/a.jpg", directory) == std::nullopt,
            "A remote URL was treated as a local file");
    require(resolve_podcast_artwork("", directory) == std::nullopt,
            "An empty source produced a path");
    const auto absolute = (directory / "b.jpg").generic_string();
    require(resolve_podcast_artwork(absolute, directory) == fs::path(absolute),
            "An absolute path was not kept");
    if constexpr (std::filesystem::path::preferred_separator == '\\')
        require(resolve_podcast_artwork("file:///C:/bilder/c.png", directory) ==
                    fs::path("C:/bilder/c.png"),
                "A file:// URI was not understood");

    // ── cache file name (artwork.py:248-251) ─────────────────────────────────────
    const auto digest =
        QCryptographicHash::hash(QByteArray("feed|cover"), QCryptographicHash::Sha256)
            .toHex()
            .left(24);
    require(podcast_artwork_relative_path("feed", "cover") ==
                fs::path("artwork-cache") / fs::path(digest.toStdString() + ".jpg"),
            "The cache name does not follow sha256(feed|url)[:24].jpg");
    require(podcast_artwork_relative_path("", "cover") !=
                podcast_artwork_relative_path("feed", "cover"),
            "A feed without a URL does not fall back to the bare artwork URL");

    // ── cache_feed_artwork (artwork.py:202-297) ──────────────────────────────────
    QTemporaryDir workspace;
    require(workspace.isValid(), "The test workspace could not be created");
    const fs::path podcast_directory = fs::path(workspace.path().toStdString()) / "podcasts";
    ImageServer server;
    require(server.listen(QHostAddress::LocalHost), "The image server could not listen");
    server.body = png_of(120, 120, QColor(20, 120, 200));

    QNetworkAccessManager previews;
    const auto request_preview = [&](const QUrl& url) {
        QEventLoop loop;
        std::optional<QImage> result;
        request_podcast_search_cover(previews, url, 80, [&](QImage image) {
            result = std::move(image);
            loop.quit();
        });
        if (!result) {
            // Cancel via the request's own deadline before leaving this scope.
            loop.exec();
        }
        return *result;
    };
    const QUrl preview_url(server.url() + "/cover.png");
    const auto preview = request_preview(preview_url);
    require(preview.size() == QSize(80, 80) && preview.pixelColor(40, 40) == QColor(20, 120, 200),
            "The podcast search did not get a scaled cover");
    server.body = QByteArray(200, 'x');
    require(request_preview(preview_url).isNull(), "An invalid cover did not leave the placeholder");
    require(request_preview(QUrl("file:///cover.png")).isNull() && server.requests == 2,
            "An unsupported URL should never request a cover");
    server.body = png_of(120, 120, QColor(20, 120, 200));
    server.requests = 0;

    PodcastFeed feed;
    feed.feed_url = server.url().toStdString() + "/feed.xml";
    feed.artwork_url = server.url().toStdString() + "/cover.png";
    const auto cached = cache_feed_artwork(feed, podcast_directory);
    require(!cached.empty() && fs::is_regular_file(cached), "The artwork was not cached");
    require(feed.artwork_path.rfind("artwork-cache/", 0) == 0,
            "artwork_path is not a path relative to the podcast directory");
    require(fs::is_regular_file(podcast_directory / feed.artwork_path),
            "The relative path does not point at the cached file");
    require(server.requests == 1, "The artwork was requested more than once");
    // A second run reuses the file and must not touch the network (artwork.py:254-264).
    server.close();
    const auto reused = cache_feed_artwork(feed, podcast_directory);
    require(reused == cached && server.requests == 1, "The cached artwork was downloaded again");

    // A feed without an artwork URL stays without a picture (artwork.py:244-245).
    PodcastFeed plain;
    plain.feed_url = "https://example.invalid/feed.xml";
    require(cache_feed_artwork(plain, podcast_directory).empty() && plain.artwork_path.empty(),
            "A feed without artwork received a picture");
    // A failing URL leaves the feed untouched instead of throwing (artwork.py:272-274).
    PodcastFeed broken;
    broken.feed_url = "https://example.invalid/feed.xml";
    broken.artwork_url = "http://127.0.0.1:1/cover.png";
    require(cache_feed_artwork(broken, podcast_directory).empty() && broken.artwork_path.empty(),
            "A failing artwork request broke the feed");
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    try {
        checks();
    } catch (const std::exception& failure) {
        std::cerr << "podcast-artwork-cache: " << failure.what() << '\n';
        return 1;
    }
    std::cout << "podcast-artwork-cache: ok\n";
    return 0;
}

