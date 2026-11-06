// SPDX-License-Identifier: MIT
// Podcast artwork cache. Reference: retained iOpenPod podcasts/artwork.py
// (cache_feed_artwork, prepare_artwork_bytes, resolve_local_artwork_path).
#include "podcast_artwork.hpp"
#include <QBuffer>
#include <QCryptographicHash>
#include <QEventLoop>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace deintunes::desktop::qt {
namespace {

// artwork.py:30-40: the reference asks with a browser agent and accepts image types.
// Its timeout is 15 s (_REQUEST_TIMEOUT); the size limit is a port safety guard that
// the reference does not have.
constexpr int artwork_timeout_ms = 15000;
constexpr int artwork_max_bytes = 16 * 1024 * 1024;
constexpr char artwork_user_agent[] =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
    "Chrome/124.0.0.0 Safari/537.36";
constexpr char artwork_accept[] = "image/avif,image/webp,image/apng,image/*,*/*;q=0.8";

bool is_remote_source(std::string_view source) {
    const auto text = QString::fromUtf8(source.data(), static_cast<int>(source.size())).trimmed();
    return text.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive) ||
           text.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive);
}

// GET for the artwork bytes (artwork.py:137-143 load_artwork_bytes). Throws on transport
// errors and HTTP >= 400, like requests' raise_for_status().
std::string get_artwork(std::string_view url) {
    const QUrl target(QString::fromUtf8(url.data(), static_cast<int>(url.size())));
    if (!target.isValid() || target.scheme().isEmpty())
        throw std::runtime_error("Artwork request failed: invalid URL");

    QNetworkAccessManager manager;
    QNetworkRequest request(target);
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(artwork_user_agent));
    request.setRawHeader("Accept", artwork_accept);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(artwork_timeout_ms);

    QNetworkReply* reply = manager.get(request);
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    bool timed_out = false;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&] {
        timed_out = true;
        reply->abort();
    });
    deadline.start(artwork_timeout_ms);
    if (!reply->isFinished()) loop.exec();
    deadline.stop();

    const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto failure = reply->error();
    const auto detail = reply->errorString();
    const auto body = reply->readAll();
    reply->deleteLater();

    if (timed_out) throw std::runtime_error("Artwork request timed out");
    if (failure != QNetworkReply::NoError) throw std::runtime_error(detail.toStdString());
    if (status >= 400) throw std::runtime_error("HTTP " + std::to_string(status));
    if (body.size() > artwork_max_bytes) throw std::runtime_error("Artwork is too large");
    return std::string(body.constData(), static_cast<std::size_t>(body.size()));
}

} // namespace
std::optional<std::filesystem::path> resolve_podcast_artwork(
    const std::string& source, const std::filesystem::path& podcast_directory) {
    auto text = QString::fromStdString(source).trimmed();
    if (text.isEmpty()) return std::nullopt;
    // A remote source is never a local file (artwork.py:73-74).
    if (is_remote_source(source)) return std::nullopt;
    if (text.startsWith(QStringLiteral("file://"), Qt::CaseInsensitive)) {
        text.remove(0, 7);
        // "file:///C:/x.png" -> "C:/x.png" (artwork.py:78-84).
        while (text.size() > 3 && text.startsWith(QLatin1Char('/')) &&
               text.at(2) == QLatin1Char(':'))
            text.remove(0, 1);
    }
    const auto path = std::filesystem::path(text.toStdString());
    if (path.is_absolute()) return path;
    if (podcast_directory.empty()) return path;
    // A relative cache path belongs to the podcast directory (artwork.py:97-102).
    return podcast_directory / path;
}

std::string prepare_podcast_artwork(std::string_view data) {
    // artwork.py:178-199: anything shorter than an image header is refused.
    if (data.size() < 64) return {};
    QImage image;
    if (!image.loadFromData(reinterpret_cast<const uchar*>(data.data()),
                            static_cast<int>(data.size())) ||
        image.isNull())
        return {};
    // Alpha goes onto white before the JPEG encoding (:190-192).
    const auto rgba = image.convertToFormat(QImage::Format_ARGB32);
    QImage rgb(rgba.size(), QImage::Format_RGB32);
    rgb.fill(Qt::white);
    {
        QPainter painter(&rgb);
        painter.drawImage(0, 0, rgba);
    }
    if (std::max(rgb.width(), rgb.height()) > 1400)
        rgb = rgb.scaled(1400, 1400, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray encoded;
    QBuffer buffer(&encoded);
    buffer.open(QIODevice::WriteOnly);
    if (!rgb.save(&buffer, "JPG", 90)) return {};
    buffer.close();
    if (encoded.size() < 64) return {};
    return std::string(encoded.constData(), static_cast<std::size_t>(encoded.size()));
}

std::filesystem::path podcast_artwork_relative_path(const std::string& feed_url,
                                                    const std::string& artwork_url) {
    // artwork.py:248-251: seed "<feed_url>|<url>", sha256 hex, first 24 characters.
    const auto seed = feed_url.empty() ? QString::fromStdString(artwork_url)
                                       : QString::fromStdString(feed_url + "|" + artwork_url);
    const auto digest =
        QCryptographicHash::hash(seed.toUtf8(), QCryptographicHash::Sha256).toHex().left(24);
    return std::filesystem::path(std::string(podcast_artwork_directory)) /
           (digest.toStdString() + ".jpg");
}

std::filesystem::path cache_feed_artwork(PodcastFeed& feed,
                                         const std::filesystem::path& podcast_directory,
                                         const std::vector<std::string>& fallback_urls) {
    if (podcast_directory.empty()) return {};
    // An existing local file wins and is kept (artwork.py:220-222); a stale absolute
    // path falls through to the remote URL, so the show never loses its picture.
    if (const auto existing = resolve_podcast_artwork(feed.artwork_path, podcast_directory)) {
        std::error_code ignored;
        if (std::filesystem::is_regular_file(*existing, ignored) &&
            std::filesystem::file_size(*existing, ignored) > 0)
            return *existing;
    }

    std::vector<std::string> candidates;
    const auto add_candidate = [&candidates](const std::string& url) {
        const auto normalized = normalize_artwork_url(url);
        if (normalized.empty() || !is_remote_source(normalized)) return;
        if (std::find(candidates.begin(), candidates.end(), normalized) != candidates.end()) return;
        candidates.push_back(normalized);
    };
    add_candidate(feed.artwork_url);
    for (const auto& url : fallback_urls) add_candidate(url);
    if (feed.artwork_url.empty() && !candidates.empty()) feed.artwork_url = candidates.front();
    if (candidates.empty()) return {};

    for (const auto& url : candidates) {
        const auto relative = podcast_artwork_relative_path(feed.feed_url, url);
        const auto file = podcast_directory / relative;
        std::error_code ignored;
        // A cached file is reused without touching the network (artwork.py:254-264).
        if (std::filesystem::is_regular_file(file, ignored) &&
            std::filesystem::file_size(file, ignored) > 0) {
            feed.artwork_path = relative.generic_string();
            return file;
        }
        std::string bytes;
        try {
            bytes = get_artwork(url);
        } catch (const std::exception&) {
            continue; // "Failed to cache podcast artwork from %s" (artwork.py:273)
        }
        const auto prepared = prepare_podcast_artwork(bytes);
        if (prepared.empty()) continue;
        std::filesystem::create_directories(file.parent_path(), ignored);
        QSaveFile writer(QString::fromStdString(file.generic_string()));
        if (!writer.open(QIODevice::WriteOnly)) continue;
        writer.write(prepared.data(), static_cast<qint64>(prepared.size()));
        if (!writer.commit()) continue;
        feed.artwork_path = relative.generic_string();
        return file;
    }
    return {};
}

} // namespace deintunes::desktop::qt

