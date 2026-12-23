// SPDX-License-Identifier: MIT
// Podcast discovery against the iTunes search API. Reference:
// podcasts/itunes_search.py (search_podcasts) with models.py:257-282 (SearchResult).
#include "podcast_search.hpp"
#include "podcast_feed.hpp"
#include <QBuffer>
#include <QEventLoop>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace deintunes::desktop::qt {
namespace {

// itunes_search.py:19-21: the public search endpoint, a 15 s timeout and a browser-ish
// agent.
constexpr char search_url[] = "https://itunes.apple.com/search";
constexpr int search_timeout_ms = 15000;

std::string http_get(const QUrl& url) {
    QNetworkAccessManager manager;
    QNetworkRequest request(url);
    request.setRawHeader("Accept", "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(search_timeout_ms);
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
    deadline.start(search_timeout_ms);
    if (!reply->isFinished()) loop.exec();
    deadline.stop();
    const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto failure = reply->error();
    const auto detail = reply->errorString();
    const auto body = reply->readAll();
    reply->deleteLater();
    if (timed_out) throw std::runtime_error("The podcast search timed out.");
    if (failure != QNetworkReply::NoError)
        throw std::runtime_error(detail.toStdString());
    if (status >= 400)
        throw std::runtime_error("The podcast search answered with HTTP " +
                                 std::to_string(status) + ".");
    return std::string(body.constData(), static_cast<std::size_t>(body.size()));
}

} // namespace

std::vector<PodcastSearchHit> search_podcasts(const QString& term, int limit) {
    std::vector<PodcastSearchHit> hits;
    if (term.trimmed().isEmpty()) return hits;
    QUrl url(QString::fromLatin1(search_url));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("term"), term.trimmed());
    query.addQueryItem(QStringLiteral("media"), QStringLiteral("podcast"));
    query.addQueryItem(QStringLiteral("entity"), QStringLiteral("podcast"));
    // itunes_search.py:50 clamps the limit to the API's 200.
    query.addQueryItem(QStringLiteral("limit"),
                       QString::number(std::clamp(limit, 1, 200)));
    url.setQuery(query);

    const auto body = http_get(url);
    const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(body));
    if (!document.isObject())
        throw std::runtime_error("The search service answered, but the results could not be read.");
    for (const auto& value : document.object().value(QStringLiteral("results")).toArray()) {
        const auto entry = value.toObject();
        const auto feed_url = entry.value(QStringLiteral("feedUrl")).toString();
        // "Skip entries without a feed URL (can't subscribe)" (itunes_search.py:76-78).
        if (feed_url.isEmpty()) continue;
        PodcastSearchHit hit;
        hit.title = entry.value(QStringLiteral("collectionName")).toString();
        hit.author = entry.value(QStringLiteral("artistName")).toString();
        hit.feed_url = feed_url;
        const auto image_url = [&entry](const QString& field) {
            return QString::fromStdString(normalize_artwork_url(entry.value(field).toString().toStdString()));
        };
        const auto large = image_url(QStringLiteral("artworkUrl600"));
        const auto small = image_url(QStringLiteral("artworkUrl100"));
        hit.artwork_url = large.isEmpty() ? small : large;
        hit.thumbnail_url = small.isEmpty() ? large : small;
        hits.push_back(std::move(hit));
    }
    return hits;
}

void request_podcast_search_cover(QNetworkAccessManager& manager, const QUrl& url,
                                  int edge, std::function<void(QImage)> finished) {
    if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() || edge <= 0 ||
        (url.scheme() != QStringLiteral("https") && url.scheme() != QStringLiteral("http"))) {
        finished({});
        return;
    }

    constexpr int timeout_ms = 8000;
    constexpr qint64 max_bytes = 1024 * 1024;
    QNetworkRequest request(url);
    request.setRawHeader("Accept", "image/*");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(timeout_ms);
    auto* reply = manager.get(request);
    reply->setReadBufferSize(64 * 1024);
    auto data = std::make_shared<QByteArray>();
    const auto read = [reply, data] {
        data->append(reply->read(max_bytes + 1 - data->size()));
        return data->size() <= max_bytes;
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &manager, [reply, read] {
        if (!read()) reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &manager,
                     [reply, data, read, edge, finished = std::move(finished)] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError || !read()) {
            finished({});
            return;
        }
        QBuffer buffer(data.get());
        buffer.open(QIODevice::ReadOnly);
        QImageReader reader(&buffer);
        const auto size = reader.size();
        if (!size.isValid() || size.width() > 2000 || size.height() > 2000) {
            finished({});
            return;
        }
        reader.setAutoTransform(true);
        reader.setScaledSize(size.scaled(edge, edge, Qt::KeepAspectRatio));
        finished(reader.read());
    });
    QTimer::singleShot(timeout_ms, reply, [reply] {
        if (!reply->isFinished()) reply->abort();
    });
}

} // namespace deintunes::desktop::qt
