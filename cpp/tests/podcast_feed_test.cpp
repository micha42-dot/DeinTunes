// SPDX-License-Identifier: MIT
// RSS/Atom podcast feed parsing and reference parity probe.
#include "podcast_feed.hpp"
#include <cstdio>
#include <iostream>

using namespace deintunes::desktop::qt;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

const char* rss_fixture = R"(<?xml version="1.0" encoding="UTF-8"?>
<rss version="2.0" xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd" xmlns:content="http://purl.org/rss/1.0/modules/content/">
<channel>
<title>Tägliche Sendung</title>
<language>de-de</language>
<description>Kanalbeschreibung</description>
<itunes:author>Netzwerk</itunes:author>
<itunes:category text="News"/>
<itunes:image href="https://example.invalid/cover.jpg?jpg"/>
<item>
<title>Folge 1</title>
<guid>ep-1</guid>
<pubDate>Mon, 05 Feb 2024 10:00:00 GMT</pubDate>
<description>Erste Folge</description>
<itunes:duration>12:34</itunes:duration>
<itunes:episode>1</itunes:episode>
<itunes:season>2</itunes:season>
<enclosure url="https://example.invalid/ep1.mp3" type="audio/mpeg" length="1234"/>
</item>
<item>
<title>Nur Shownotes</title>
<guid>ep-2</guid>
<enclosure url="https://example.invalid/ep2.html" type="text/html" length="10"/>
</item>
</channel>
</rss>
)";

const char* atom_fixture = R"(<?xml version="1.0" encoding="UTF-8"?>
<feed xmlns="http://www.w3.org/2005/Atom" xmlns:itunes="http://www.itunes.com/dtds/podcast-1.0.dtd">
<title>Atom Sendung</title>
<author><name>Autor</name></author>
<entry>
<title>Atom Folge</title>
<id>atom-1</id>
<published>2024-03-01T08:30:00Z</published>
<summary>Kurz</summary>
<itunes:duration>01:02:03</itunes:duration>
<link rel="enclosure" type="audio/x-m4a" href="https://example.invalid/a.m4a" length="999"/>
</entry>
</feed>
)";

std::string json_text(std::string_view value) {
    std::string out = "\"";
    for (const unsigned char ch : value) {
        if (ch == '"' || ch == '\\') { out += '\\'; out += static_cast<char>(ch); }
        else if (ch < 0x20) { char buffer[8]; std::snprintf(buffer, sizeof buffer, "\\u%04x", ch); out += buffer; }
        else out += static_cast<char>(ch);
    }
    out += '"';
    return out;
}
Bytes unhex(const std::string& text) {
    Bytes out;
    for (std::size_t at = 0; at + 1 < text.size(); at += 2) {
        const auto digit = [](char ch) -> int {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            return ch - 'A' + 10;
        };
        out.push_back(static_cast<std::uint8_t>((digit(text[at]) << 4) | digit(text[at + 1])));
    }
    return out;
}
std::span<const std::uint8_t> span_of(const char* text) {
    return {reinterpret_cast<const std::uint8_t*>(text), std::char_traits<char>::length(text)};
}

void duration_checks() {
    require(parse_podcast_duration("3600") == 3600, "Plain seconds were not parsed");
    require(parse_podcast_duration("60:00") == 3600, "MM:SS was not parsed");
    require(parse_podcast_duration("1:00:00") == 3600, "H:MM:SS was not parsed");
    require(parse_podcast_duration("01:02:03") == 3723, "Padded H:MM:SS was not parsed");
    require(parse_podcast_duration("") == 0 && parse_podcast_duration("abc") == 0 &&
                parse_podcast_duration("1:2:3:4") == 0,
        "Invalid durations were invented");
}
void artwork_checks() {
    require(normalize_artwork_url("https://example.invalid/cover.jpg?jpg") ==
                "https://example.invalid/cover.jpg?jpg",
        "A URL whose path already carries the extension was changed");
    require(normalize_artwork_url("https://example.invalid/cover?png") ==
                "https://example.invalid/cover.png",
        "Extension-only query was not moved into the path");
    require(normalize_artwork_url("https://example.invalid/cover.jpg") ==
                "https://example.invalid/cover.jpg",
        "A clean artwork URL was changed");
    require(normalize_artwork_url("https://example.invalid/a?token=1") ==
                "https://example.invalid/a?token=1",
        "A non-extension query was changed");
    require(normalize_artwork_url("").empty(), "Empty artwork URL produced text");
}

void rss_checks() {
    const auto feed = parse_podcast_feed(span_of(rss_fixture), "https://example.invalid/feed.xml");
    require(feed.feed_url == "https://example.invalid/feed.xml", "Feed URL was not preserved");
    require(feed.title == "Tägliche Sendung", "Feed title is wrong");
    require(feed.language == "de-de", "Feed language is wrong");
    require(feed.description == "Kanalbeschreibung", "Feed description is wrong");
    require(feed.author == "Netzwerk", "itunes:author was not used");
    require(feed.category == "News", "itunes category was not used");
    require(feed.artwork_url == "https://example.invalid/cover.jpg?jpg", "Artwork URL is wrong");
    require(feed.episodes.size() == 1, "Non-audio entries must be dropped");
    const auto& episode = feed.episodes.front();
    require(episode.guid == "ep-1" && episode.title == "Folge 1", "Episode identity is wrong");
    require(episode.audio_url == "https://example.invalid/ep1.mp3", "Enclosure URL is wrong");
    require(episode.size_bytes == 1234, "Enclosure length is wrong");
    require(episode.duration_seconds == 754, "itunes:duration is wrong");
    require(episode.pub_date == 1707127200, "RSS date was not converted to Unix seconds");
    require(episode.episode_number == 1 && episode.season_number == 2, "Episode/season numbers are wrong");
    require(episode.description == "Erste Folge", "Episode description is wrong");
}

void atom_checks() {
    const auto feed = parse_podcast_feed(span_of(atom_fixture));
    require(feed.title == "Atom Sendung", "Atom title is wrong");
    require(feed.author == "Autor", "Atom author was not read from its child element");
    require(feed.episodes.size() == 1, "Atom enclosure entry was dropped");
    const auto& episode = feed.episodes.front();
    require(episode.guid == "atom-1" && episode.title == "Atom Folge", "Atom episode identity is wrong");
    require(episode.audio_url == "https://example.invalid/a.m4a", "Atom enclosure href is wrong");
    require(episode.size_bytes == 999 && episode.duration_seconds == 3723, "Atom episode facts are wrong");
    require(episode.pub_date == 1709281800, "Atom date was not converted to Unix seconds");
    require(episode.description == "Kurz", "Atom summary was not used");
}

int probe() {
    std::string command, encoded;
    while (std::cin >> command >> encoded) {
        if (command != "feed") continue;
        const auto bytes = unhex(encoded);
        const auto feed = parse_podcast_feed(bytes);
        std::cout << "{\"ok\":true,\"title\":" << json_text(feed.title)
                  << ",\"author\":" << json_text(feed.author)
                  << ",\"description\":" << json_text(feed.description)
                  << ",\"artwork\":" << json_text(feed.artwork_url)
                  << ",\"category\":" << json_text(feed.category)
                  << ",\"language\":" << json_text(feed.language) << ",\"episodes\":[";
        for (std::size_t index = 0; index < feed.episodes.size(); ++index) {
            const auto& episode = feed.episodes[index];
            if (index) std::cout << ',';
            std::cout << "{\"guid\":" << json_text(episode.guid)
                      << ",\"title\":" << json_text(episode.title)
                      << ",\"description\":" << json_text(episode.description)
                      << ",\"audio\":" << json_text(episode.audio_url)
                      << ",\"pub\":" << episode.pub_date
                      << ",\"duration\":" << episode.duration_seconds
                      << ",\"size\":" << episode.size_bytes
                      << ",\"episode\":" << (episode.episode_number ? std::to_string(*episode.episode_number) : "null")
                      << ",\"season\":" << (episode.season_number ? std::to_string(*episode.season_number) : "null")
                      << '}';
        }
        std::cout << "]}\n";
    }
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--probe") return probe();
    try {
        duration_checks();
        artwork_checks();
        rss_checks();
        atom_checks();
        std::cout << "Validated podcast feed parsing: RSS/Atom fields, enclosures, dates, durations and artwork\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
