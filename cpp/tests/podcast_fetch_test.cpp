// SPDX-License-Identifier: MIT
// Checks feed retrieval: content-encoding handling, rejection rules and the
// merge performed on refresh. Reference: podcasts/feed_parser.py.
#include "podcast_fetch.hpp"
#include "podcast_store.hpp"
#include <QByteArray>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <zlib.h>

namespace {

using namespace deintunes::desktop::qt;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string hex(const std::string& bytes) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (const unsigned char byte : bytes) {
        out += digits[byte >> 4];
        out += digits[byte & 0x0f];
    }
    return out;
}

std::string unhex(const std::string& value) {
    auto digit = [](char ch) {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return 0;
    };
    std::string out;
    out.reserve(value.size() / 2);
    for (std::size_t index = 0; index + 1 < value.size(); index += 2)
        out += static_cast<char>((digit(value[index]) << 4) | digit(value[index + 1]));
    return out;
}

// windowBits 15+16 wraps the stream in a gzip header, 15 in a zlib header.
std::string compress(const std::string& body, int window_bits) {
    z_stream stream{};
    if (deflateInit2(&stream, Z_BEST_COMPRESSION, Z_DEFLATED, window_bits, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        throw std::runtime_error("deflateInit2 failed");
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(body.data()));
    stream.avail_in = static_cast<uInt>(body.size());
    std::string out(compressBound(static_cast<uLong>(body.size())) + 32, '\0');
    stream.next_out = reinterpret_cast<Bytef*>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    const int status = deflate(&stream, Z_FINISH);
    const auto written = stream.total_out;
    deflateEnd(&stream);
    if (status != Z_STREAM_END) throw std::runtime_error("deflate failed");
    out.resize(written);
    return out;
}

const std::string kRss = R"(<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0" xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd">
  <channel>
    <title>Netzwerk</title>
    <itunes:author>Redaktion</itunes:author>
    <itunes:image href="https://example.invalid/cover.jpg"/>
    <item>
      <title>Folge 1</title>
      <guid>ep-1</guid>
      <pubDate>Tue, 14 Nov 2023 22:13:20 GMT</pubDate>
      <itunes:duration>10:00</itunes:duration>
      <enclosure url="https://example.invalid/ep-1.mp3" type="audio/mpeg" length="1024"/>
    </item>
  </channel>
</rss>
)";

void decode_checks() {
    const auto gzip = compress(kRss, 15 + 16);
    require(decode_feed_bytes(gzip, "gzip") == kRss, "gzip payload was not decoded");
    require(decode_feed_bytes(gzip, "GZip") == kRss, "encoding match is not case insensitive");
    require(decode_feed_bytes(kRss, "gzip") == kRss,
            "a plain body with a gzip header must be returned untouched");

    const auto zlib = compress(kRss, 15);
    require(decode_feed_bytes(zlib, "deflate") == kRss, "deflate payload was not decoded");
    const auto raw = compress(kRss, -15);
    require(decode_feed_bytes(raw, "deflate") == raw,
            "a raw deflate stream does not carry a zlib header and must stay untouched");

    require(decode_feed_bytes("", "gzip").empty(), "an empty body must stay empty");
    require(decode_feed_bytes(kRss, "") == kRss, "an absent encoding must return the body");
    require(decode_feed_bytes(kRss, "br") == kRss, "an unsupported encoding must return the body");

    // Two gzip members decode as their concatenation, trailing garbage does not.
    const std::string a = "<a/>", b = "<b/>";
    require(decode_feed_bytes(compress(a, 15 + 16) + compress(b, 15 + 16), "gzip") == a + b,
            "concatenated gzip members were not decoded");
    const auto trailing = compress(kRss, 15 + 16) + "junk";
    require(decode_feed_bytes(trailing, "gzip") == trailing,
            "trailing garbage must fall back to the raw body");

    // deflate tolerates trailing bytes, like zlib.decompress().
    require(decode_feed_bytes(zlib + "junk", "deflate") == kRss, "deflate trailing bytes were not ignored");

    // Apply the limit as bytes arrive from the decoder, including across gzip members.
    const std::string body(80000, 'a');
    const auto member = compress(body, 15 + 16);
    const auto check_limit = [](const std::string& input, const char* encoding, std::int64_t limit) {
        require(input.size() < static_cast<std::size_t>(limit), "The wire payload must fit");
        bool refused = false;
        try {
            decode_feed_bytes(input, encoding, limit);
        } catch (const std::runtime_error&) {
            refused = true;
        }
        require(refused, "A compressed feed exceeded the decoded size limit");
    };
    check_limit(member, "gzip", 79999);
    check_limit(member + member, "gzip", 159999);
    check_limit(compress(body, 15), "deflate", 79999);
    require(decode_feed_bytes(member, "gzip", 80000) == body, "A feed at the limit was refused");
}

void body_checks() {
    const auto feed = feed_from_response_body(kRss, "https://example.invalid/feed.xml");
    require(feed.title == "Netzwerk", "Feed title was lost");
    require(feed.author == "Redaktion", "Feed author was lost");
    require(feed.artwork_url == "https://example.invalid/cover.jpg", "Feed artwork was lost");
    require(feed.episodes.size() == 1 && feed.episodes[0].guid == "ep-1", "Episode was lost");
    require(feed.episodes[0].duration_seconds == 600, "Episode duration was lost");
    require(feed.episodes[0].pub_date == 1700000000, "Episode date was lost");
    require(feed.last_refreshed > 1.7e9, "The refresh timestamp was not set");

    bool rejected = false;
    try {
        feed_from_response_body("this is not a feed <<<", "https://example.invalid/broken.xml");
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "A document that does not parse must be rejected");

    // A well-formed feed without entries is not an error upstream either.
    const auto empty = feed_from_response_body(
        "<?xml version=\"1.0\"?><rss version=\"2.0\"><channel><title>Leer</title></channel></rss>",
        "https://example.invalid/empty.xml");
    require(empty.title == "Leer" && empty.episodes.empty(), "An entry-less feed must be accepted");

    // Neither an empty body nor a missing title is a failure upstream.
    const auto blank = feed_from_response_body("", "https://example.invalid/blank.xml");
    require(blank.title == "Unknown Podcast" && blank.episodes.empty(),
            "An empty body must yield the placeholder feed");
    const auto untitled = feed_from_response_body(
        "<?xml version=\"1.0\"?><rss version=\"2.0\"><channel><language>de</language></channel></rss>",
        "https://example.invalid/untitled.xml");
    require(untitled.title == "Unknown Podcast", "A missing feed title must use the placeholder");
    require(untitled.language == "de", "The placeholder must not replace other metadata");

    // Refreshing keeps local state and does not lose episodes that left the feed.
    PodcastFeed existing;
    existing.feed_url = "https://example.invalid/feed.xml";
    existing.title = "Alter Titel";
    existing.episode_slots = 7;
    existing.fill_mode = "next";
    existing.clear_when_listened = true;
    PodcastEpisode known;
    known.guid = "ep-1";
    known.status = std::string(podcast_status_on_ipod);
    known.downloaded_path = "C:/cache/ep-1.mp3";
    known.ipod_db_track_id = 4242;
    known.play_count = 5;
    known.last_played = 1700000500;
    known.listened_override = true;
    PodcastEpisode gone;
    gone.guid = "ep-0";
    gone.status = std::string(podcast_status_on_ipod);
    gone.ipod_db_track_id = 11;
    existing.episodes = {known, gone};

    const auto merged = feed_from_response_body(kRss, existing.feed_url, existing);
    require(merged.title == "Netzwerk", "The refreshed metadata must win");
    require(merged.episode_slots == 7 && merged.fill_mode == "next" && merged.clear_when_listened,
            "The per-feed settings must survive a refresh");
    require(merged.episodes.size() == 2, "The on-device episode must not be dropped");
    const PodcastEpisode* refreshed = nullptr;
    const PodcastEpisode* kept = nullptr;
    for (const auto& episode : merged.episodes) {
        if (episode.guid == "ep-1") refreshed = &episode;
        if (episode.guid == "ep-0") kept = &episode;
    }
    require(refreshed && kept, "The merge produced the wrong episodes");
    require(refreshed->status == std::string(podcast_status_on_ipod), "Status was not preserved");
    require(refreshed->downloaded_path == "C:/cache/ep-1.mp3", "Download path was not preserved");
    require(refreshed->ipod_db_track_id == 4242 && refreshed->play_count == 5, "Playback state was not preserved");
    require(refreshed->last_played == 1700000500 && refreshed->listened_override.has_value(),
            "Playback history was not preserved");
    require(refreshed->title == "Folge 1", "Fetched episode metadata was not applied");
}

QJsonObject summary(const PodcastFeed& feed) {
    QJsonObject row;
    row.insert("title", QString::fromStdString(feed.title));
    row.insert("author", QString::fromStdString(feed.author));
    row.insert("artwork_url", QString::fromStdString(feed.artwork_url));
    row.insert("category", QString::fromStdString(feed.category));
    row.insert("language", QString::fromStdString(feed.language));
    row.insert("refreshed", feed.last_refreshed > 1.7e9);
    QJsonArray guids;
    for (const auto& episode : feed.episodes) guids.append(QString::fromStdString(episode.guid));
    row.insert("guids", guids);
    return row;
}

void print(const QJsonObject& row) {
    std::cout << QJsonDocument(row).toJson(QJsonDocument::Compact).toStdString() << '\n';
}

void checks() {
    decode_checks();
    body_checks();
}

} // namespace

int main(int argc, char** argv) {
    // Probe modes for the reference parity harness; they print JSON and always
    // exit 0 so both sides can be compared structurally.
    const QByteArray mode = argc >= 2 ? QByteArray(argv[1]) : QByteArray{};
    if (mode == "--decode" && argc >= 4) {
        std::cout << hex(decode_feed_bytes(unhex(QByteArray(argv[3]).constData()), argv[2])) << '\n';
        return 0;
    }
    if (mode == "--body" && argc >= 3) {
        try {
            QJsonObject row = summary(feed_from_response_body(unhex(QByteArray(argv[2]).constData()), "probe://feed"));
            row.insert("ok", true);
            print(row);
        } catch (const std::exception& error) {
            print(QJsonObject{{"ok", false}, {"error", QString::fromStdString(error.what())}});
        }
        return 0;
    }
    if (mode == "--fetch" && argc >= 3) {
        QCoreApplication application(argc, argv);
        try {
            FeedFetchOptions options;
            options.timeout_ms = 5000;
            QJsonObject row = summary(fetch_feed(QByteArray(argv[2]).constData(), std::nullopt, options));
            row.insert("ok", true);
            print(row);
        } catch (const std::exception& error) {
            print(QJsonObject{{"ok", false}, {"error", QString::fromStdString(error.what())}});
        }
        return 0;
    }
    try {
        checks();
        std::cout << "Validated feed retrieval: content encodings, rejection rules and refresh merge\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
