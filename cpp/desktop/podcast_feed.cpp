// SPDX-License-Identifier: MIT
// RSS/Atom podcast feed parser. Reference: retained iOpenPod
// podcasts/feed_parser.py. Descriptions are flattened to text on purpose; the
// device metadata writer consumes text, not feed HTML.
#include "podcast_feed.hpp"
#include <QDateTime>
#include <QStringList>
#include <QXmlStreamReader>
#include <algorithm>
#include <cctype>

namespace deintunes::desktop::qt {
namespace {

std::string trim(std::string_view value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.remove_prefix(1);
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.remove_suffix(1);
    return std::string(value);
}
std::string lowered(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (const char ch : value) out += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}
bool audio_media(const std::string& type, const std::string& url) {
    if (lowered(type).find("audio") != std::string::npos) return true;
    const auto path = lowered(url.substr(0, url.find('?')));
    for (const auto* extension : {".mp3", ".m4a", ".aac", ".ogg", ".opus", ".wav", ".flac", ".wma"})
        if (path.ends_with(extension)) return true;
    return false;
}
std::optional<std::uint64_t> unsigned_number(const std::string& text) {
    if (text.empty()) return std::nullopt;
    std::uint64_t value = 0;
    for (const char ch : text) {
        if (ch < '0' || ch > '9') return std::nullopt;
        value = value > 1000000000ULL ? 1000000000ULL : value * 10 + static_cast<std::uint64_t>(ch - '0');
    }
    return value;
}
std::int64_t parsed_date(const std::string& text) {
    const auto value = QString::fromStdString(text).trimmed();
    if (value.isEmpty()) return 0;
    const auto attempt = [](const QString& candidate) {
        for (const auto format : {Qt::RFC2822Date, Qt::ISODateWithMs, Qt::ISODate}) {
            const auto parsed = QDateTime::fromString(candidate, format);
            if (parsed.isValid()) return parsed.toSecsSinceEpoch();
        }
        return std::int64_t{-1};
    };
    if (const auto direct = attempt(value); direct >= 0) return direct;
    // Qt's RFC 2822 reader expects a numeric zone; feeds often send "GMT"/"UTC".
    auto normalized = value;
    normalized.replace(QLatin1String(" GMT"), QLatin1String(" +0000"), Qt::CaseInsensitive);
    normalized.replace(QLatin1String(" UTC"), QLatin1String(" +0000"), Qt::CaseInsensitive);
    if (const auto via_zone = attempt(normalized); via_zone >= 0) return via_zone;
    // Last resort: several feeds prefix an English weekday.
    const auto comma = normalized.indexOf(QLatin1String(", "));
    if (comma > 0 && comma < 10)
        if (const auto without_weekday = attempt(normalized.mid(comma + 2)); without_weekday >= 0)
            return without_weekday;
    return 0;
}
} // namespace

std::uint32_t parse_podcast_duration(std::string_view raw) {
    if (raw.empty()) return 0;
    bool digits = true;
    for (const char ch : raw)
        if (ch < '0' || ch > '9') { digits = false; break; }
    if (digits) return static_cast<std::uint32_t>(std::min<std::uint64_t>(*unsigned_number(std::string(raw)), 0xffffffffULL));
    std::vector<std::uint64_t> parts;
    std::size_t at = 0;
    while (true) {
        const auto next = raw.find(':', at);
        const auto piece = raw.substr(at, next == std::string_view::npos ? std::string_view::npos : next - at);
        const auto number = unsigned_number(std::string(piece));
        if (!number) return 0;
        parts.push_back(*number);
        if (next == std::string_view::npos) break;
        at = next + 1;
    }
    std::uint64_t total = 0;
    if (parts.size() == 3) total = parts[0] * 3600 + parts[1] * 60 + parts[2];
    else if (parts.size() == 2) total = parts[0] * 60 + parts[1];
    else return 0;
    return static_cast<std::uint32_t>(std::min<std::uint64_t>(total, 0xffffffffULL));
}

std::string normalize_artwork_url(std::string_view url) {
    const auto raw = trim(url);
    if (raw.empty() || raw.find('?') == std::string::npos) return raw;
    const auto hash = raw.find('#');
    const auto without_fragment = raw.substr(0, hash == std::string::npos ? raw.size() : hash);
    const auto fragment = hash == std::string::npos ? std::string{} : raw.substr(hash + 1);
    const auto question = without_fragment.find('?');
    const auto base = without_fragment.substr(0, question);
    const auto query = trim(without_fragment.substr(question + 1));
    if (query.empty()) return raw;
    const auto extension = query.front() == '.' ? lowered(query) : "." + lowered(query);
    static constexpr std::string_view extensions[] = {".jpg", ".jpeg", ".png", ".gif", ".webp", ".avif", ".bmp"};
    bool known = false;
    for (const auto candidate : extensions)
        if (extension == candidate) known = true;
    if (!known) return raw;
    const auto base_lower = lowered(base);
    for (const auto candidate : extensions)
        if (base_lower.ends_with(candidate)) return raw;
    return base + extension + (fragment.empty() ? std::string{} : "#" + fragment);
}

PodcastFeed parse_podcast_feed(std::span<const std::uint8_t> bytes, std::string_view feed_url) {
    PodcastFeed feed;
    feed.feed_url = std::string(feed_url);
    QXmlStreamReader xml(QByteArray(reinterpret_cast<const char*>(bytes.data()),
                                    static_cast<qsizetype>(bytes.size())));
    static const QStringList leaf_names{
        QStringLiteral("title"), QStringLiteral("description"), QStringLiteral("summary"),
        QStringLiteral("subtitle"), QStringLiteral("language"), QStringLiteral("author"),
        QStringLiteral("guid"), QStringLiteral("id"), QStringLiteral("pubdate"),
        QStringLiteral("published"), QStringLiteral("updated"), QStringLiteral("duration"),
        QStringLiteral("episode"), QStringLiteral("season"), QStringLiteral("url"),
        QStringLiteral("encoded")};

    bool in_item = false;
    PodcastEpisode current;
    std::string feed_author, feed_itunes_author, image_url, itunes_image;
    std::string feed_encoded, feed_summary, feed_description, feed_subtitle;
    std::string item_encoded, item_summary, item_description, item_subtitle;

    const auto first_non_empty = [](std::initializer_list<std::string> values) {
        for (const auto& value : values)
            if (!value.empty()) return value;
        return std::string{};
    };
    const auto audio_size = [](const QString& length) -> std::uint32_t {
        const auto size = unsigned_number(length.toStdString());
        return size ? static_cast<std::uint32_t>(std::min<std::uint64_t>(*size, 0xffffffffULL)) : 0;
    };

    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const auto name = xml.name().toString().toLower();
            const auto namespace_uri = xml.namespaceUri().toString();
            const bool itunes = namespace_uri.contains(QStringLiteral("itunes"), Qt::CaseInsensitive);
            if (name == QLatin1String("item") || name == QLatin1String("entry")) {
                in_item = true;
                current = {};
                item_encoded.clear();
                item_summary.clear();
                item_description.clear();
                item_subtitle.clear();
                continue;
            }
            if (name == QLatin1String("image")) {
                const auto href = xml.attributes().value(QLatin1String("href")).toString();
                if (!href.isEmpty() && !in_item) {
                    if (itunes) { if (itunes_image.empty()) itunes_image = href.toStdString(); }
                    else if (image_url.empty()) image_url = href.toStdString();
                }
                continue;
            }
            if (name == QLatin1String("enclosure")) {
                if (in_item && current.audio_url.empty()) {
                    const auto url = xml.attributes().value(QLatin1String("url")).toString().toStdString();
                    const auto type = xml.attributes().value(QLatin1String("type")).toString().toStdString();
                    if (!url.empty() && audio_media(type, url)) {
                        current.audio_url = url;
                        current.size_bytes = audio_size(xml.attributes().value(QLatin1String("length")).toString());
                    }
                }
                continue;
            }
            if (name == QLatin1String("link")) {
                if (in_item && current.audio_url.empty() &&
                    xml.attributes().value(QLatin1String("rel")).toString().compare(
                        QLatin1String("enclosure"), Qt::CaseInsensitive) == 0) {
                    const auto href = xml.attributes().value(QLatin1String("href")).toString().toStdString();
                    const auto type = xml.attributes().value(QLatin1String("type")).toString().toStdString();
                    if (!href.empty() && audio_media(type, href)) {
                        current.audio_url = href;
                        current.size_bytes = audio_size(xml.attributes().value(QLatin1String("length")).toString());
                    }
                }
                continue;
            }
            if (name == QLatin1String("category")) {
                const auto text = xml.attributes().value(QLatin1String("text")).toString();
                if (!in_item && feed.category.empty() && !text.isEmpty()) feed.category = text.toStdString();
                continue;
            }
            if (!leaf_names.contains(name)) continue;
            const auto text = trim(xml.readElementText(QXmlStreamReader::IncludeChildElements).toStdString());
            if (text.empty()) continue;
            if (in_item) {
                if (name == QLatin1String("title")) { if (current.title.empty()) current.title = text; }
                else if (name == QLatin1String("encoded")) item_encoded = text;
                else if (name == QLatin1String("summary")) item_summary = text;
                else if (name == QLatin1String("description")) item_description = text;
                else if (name == QLatin1String("subtitle")) item_subtitle = text;
                else if (name == QLatin1String("guid") || name == QLatin1String("id")) {
                    if (current.guid.empty()) current.guid = text;
                } else if (name == QLatin1String("pubdate") || name == QLatin1String("published") ||
                           name == QLatin1String("updated")) {
                    if (!current.pub_date) current.pub_date = parsed_date(text);
                } else if (name == QLatin1String("duration")) {
                    current.duration_seconds = parse_podcast_duration(text);
                } else if (name == QLatin1String("episode")) {
                    if (const auto value = unsigned_number(text))
                        if (*value) current.episode_number = static_cast<std::uint32_t>(*value);
                } else if (name == QLatin1String("season")) {
                    if (const auto value = unsigned_number(text))
                        if (*value) current.season_number = static_cast<std::uint32_t>(*value);
                }
                continue;
            }
            if (name == QLatin1String("title")) { if (feed.title.empty()) feed.title = text; }
            else if (name == QLatin1String("encoded")) feed_encoded = text;
            else if (name == QLatin1String("summary")) feed_summary = text;
            else if (name == QLatin1String("description")) feed_description = text;
            else if (name == QLatin1String("subtitle")) feed_subtitle = text;
            else if (name == QLatin1String("language")) { if (feed.language.empty()) feed.language = text; }
            else if (name == QLatin1String("author")) {
                if (itunes) { if (feed_itunes_author.empty()) feed_itunes_author = text; }
                else if (feed_author.empty()) feed_author = text;
            } else if (name == QLatin1String("url")) {
                if (image_url.empty()) image_url = text;
            }
        } else if (token == QXmlStreamReader::EndElement) {
            const auto name = xml.name().toString().toLower();
            if (name == QLatin1String("item") || name == QLatin1String("entry")) {
                if (!current.audio_url.empty()) {
                    if (current.guid.empty()) current.guid = current.audio_url;
                    if (current.title.empty()) current.title = "Untitled Episode";
                    current.description =
                        first_non_empty({item_encoded, item_summary, item_description, item_subtitle});
                    feed.episodes.push_back(current);
                }
                current = {};
                in_item = false;
            }
        }
    }
    if (feed.title.empty()) feed.title = "Unknown Podcast";
    feed.author = !feed_author.empty() ? feed_author : feed_itunes_author;
    feed.description = first_non_empty({feed_encoded, feed_summary, feed_description, feed_subtitle});
    feed.artwork_url = normalize_artwork_url(!image_url.empty() ? image_url : itunes_image);
    return feed;
}

} // namespace deintunes::desktop::qt
