// SPDX-License-Identifier: MIT
// Feed retrieval. Reference: retained iOpenPod podcasts/feed_parser.py.
// The response is read as wire bytes: the reference does not trust the server's
// Content-Encoding either, so decoding is attempted here and skipped on error.
#include "podcast_fetch.hpp"
#include "podcast_store.hpp"
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>
#include <QXmlStreamReader>
#include <array>
#include <cctype>
#include <chrono>
#include <stdexcept>
#include <zlib.h>

namespace deintunes::desktop::qt {
namespace {

std::string lowered(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (const char ch : value)
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

bool gzip_magic(std::string_view data) {
    return data.size() >= 2 && static_cast<unsigned char>(data[0]) == 0x1f &&
           static_cast<unsigned char>(data[1]) == 0x8b;
}

// gzip.decompress() walks every member and rejects trailing garbage, which is
// what makes the reference fall back to the raw bytes.
std::optional<std::string> gunzip(std::string_view data, std::size_t max_bytes) {
    std::string out;
    std::array<char, 64 * 1024> buffer{};
    while (!data.empty()) {
        if (!gzip_magic(data)) return std::nullopt;
        z_stream stream{};
        if (inflateInit2(&stream, 15 + 16) != Z_OK) return std::nullopt;
        stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
        stream.avail_in = static_cast<uInt>(data.size());
        int status = Z_OK;
        while (status == Z_OK) {
            stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
            stream.avail_out = static_cast<uInt>(buffer.size());
            status = inflate(&stream, Z_NO_FLUSH);
            if (status != Z_OK && status != Z_STREAM_END) break;
            const auto produced = buffer.size() - stream.avail_out;
            if (produced > max_bytes - out.size()) {
                inflateEnd(&stream);
                throw std::runtime_error("Decoded podcast feed exceeds the size limit");
            }
            out.append(buffer.data(), produced);
        }
        const auto consumed = static_cast<std::size_t>(data.size() - stream.avail_in);
        inflateEnd(&stream);
        if (status != Z_STREAM_END) return std::nullopt;
        data.remove_prefix(consumed);
    }
    return out;
}

// zlib.decompress() expects a zlib header and ignores trailing bytes.
std::optional<std::string> inflate_zlib(std::string_view data, std::size_t max_bytes) {
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK) return std::nullopt;
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(data.data()));
    stream.avail_in = static_cast<uInt>(data.size());
    std::string out;
    std::array<char, 64 * 1024> buffer{};
    int status = Z_OK;
    while (status == Z_OK) {
        stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
        stream.avail_out = static_cast<uInt>(buffer.size());
        status = inflate(&stream, Z_NO_FLUSH);
        if (status != Z_OK && status != Z_STREAM_END) break;
        const auto produced = buffer.size() - stream.avail_out;
        if (produced > max_bytes - out.size()) {
            inflateEnd(&stream);
            throw std::runtime_error("Decoded podcast feed exceeds the size limit");
        }
        out.append(buffer.data(), produced);
    }
    inflateEnd(&stream);
    if (status != Z_STREAM_END) return std::nullopt;
    return out;
}

bool well_formed_xml(std::string_view body) {
    QXmlStreamReader xml(QByteArray(body.data(), static_cast<qsizetype>(body.size())));
    while (!xml.atEnd()) xml.readNext();
    return !xml.hasError();
}

double now_seconds() {
    const auto since_epoch = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration<double>(since_epoch).count();
}

std::string text(const QString& value) { return value.toStdString(); }

struct ReplyOutcome {
    std::string body;
    std::string content_encoding;
    std::string final_url;
    QString error;
    int status = 0;
};

ReplyOutcome read_reply(QNetworkReply* reply, const FeedFetchOptions& options) {
    ReplyOutcome outcome;
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    bool timed_out = false;
    bool too_large = false;

    const auto append = [&](const QByteArray& chunk) {
        if (static_cast<std::int64_t>(outcome.body.size()) + chunk.size() > options.max_bytes) {
            too_large = true;
            return false;
        }
        outcome.body.append(chunk.constData(), static_cast<std::size_t>(chunk.size()));
        return true;
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
        if (!append(reply->readAll())) reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&deadline, &QTimer::timeout, &loop, [&] {
        timed_out = true;
        reply->abort();
    });
    deadline.start(options.timeout_ms);
    if (!reply->isFinished()) loop.exec();
    deadline.stop();
    append(reply->readAll());

    outcome.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    outcome.content_encoding = text(QString::fromLatin1(reply->rawHeader("Content-Encoding")));
    outcome.final_url = text(reply->url().toString());
    if (too_large) {
        outcome.error = QStringLiteral("Feed response is larger than %1 bytes").arg(options.max_bytes);
    } else if (timed_out) {
        outcome.error = QStringLiteral("Feed request timed out after %1 ms").arg(options.timeout_ms);
    } else if (reply->error() != QNetworkReply::NoError) {
        outcome.error = reply->errorString();
    } else if (outcome.status >= 400) {
        outcome.error = QStringLiteral("HTTP %1 %2").arg(outcome.status).arg(reply->attribute(
            QNetworkRequest::HttpReasonPhraseAttribute).toString());
    }
    reply->deleteLater();
    return outcome;
}

} // namespace

std::string decode_feed_bytes(std::string_view data, std::string_view content_encoding,
                              std::int64_t max_bytes) {
    if (max_bytes < 0 || data.size() > static_cast<std::size_t>(max_bytes))
        throw std::runtime_error("Podcast feed exceeds the size limit");
    const auto encoding = lowered(content_encoding);
    if (data.empty()) return {};
    if (encoding.find("gzip") != std::string::npos)
        if (auto decoded = gunzip(data, max_bytes)) return std::move(*decoded);
    if (encoding.find("deflate") != std::string::npos)
        if (auto decoded = inflate_zlib(data, max_bytes)) return std::move(*decoded);
    return std::string(data);
}

FeedResponse fetch_feed_bytes(std::string_view url, const FeedFetchOptions& options) {
    const QUrl target(QString::fromUtf8(url.data(), static_cast<int>(url.size())));
    if (!target.isValid() || target.scheme().isEmpty())
        throw std::runtime_error("Feed request failed: invalid URL");

    QNetworkAccessManager manager;
    QNetworkRequest request(target);
    request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromStdString(options.user_agent));
    request.setRawHeader("Accept",
                         "application/rss+xml, application/atom+xml, application/xml, text/xml, */*;q=0.8");
    // Ask for identity and decode any compression ourselves: a server that
    // advertises gzip while sending XML must not break the refresh.
    request.setRawHeader("Accept-Encoding", "identity");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setMaximumRedirectsAllowed(options.max_redirects);
    request.setTransferTimeout(options.timeout_ms);

    QNetworkReply* reply = manager.get(request);
    const auto outcome = read_reply(reply, options);
    if (!outcome.error.isEmpty()) throw std::runtime_error(text(outcome.error));
    // An empty body is not an error upstream: feedparser reports no parse
    // failure for it, so the refresh ends with a feed that has no episode.

    FeedResponse response;
    response.content_encoding = outcome.content_encoding;
    response.body = decode_feed_bytes(outcome.body, response.content_encoding, options.max_bytes);
    response.final_url = outcome.final_url.empty() ? target.toString().toStdString() : outcome.final_url;
    return response;
}

PodcastFeed feed_from_response_body(std::string_view body, std::string_view feed_url,
                                    const std::optional<PodcastFeed>& existing) {
    PodcastFeed fetched = parse_podcast_feed(
        std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(body.data()), body.size()), feed_url);
    // The reference rejects documents that do not parse at all, but keeps
    // well-formed feeds that simply carry no episode yet, and it does not treat
    // an empty body as a parse failure either.
    if (fetched.episodes.empty() && !body.empty() && !well_formed_xml(body))
        throw std::runtime_error("Feed parse error: document is not well-formed XML");
    fetched.last_refreshed = now_seconds();
    if (existing) return merge_fetched_feed(*existing, fetched);
    // A first fetch without a title carries the reference's placeholder.
    if (fetched.title.empty()) fetched.title = "Unknown Podcast";
    return fetched;
}

PodcastFeed fetch_feed(std::string_view url, const std::optional<PodcastFeed>& existing,
                       const FeedFetchOptions& options) {
    const auto response = fetch_feed_bytes(url, options);
    return feed_from_response_body(response.body, url, existing);
}

} // namespace deintunes::desktop::qt
