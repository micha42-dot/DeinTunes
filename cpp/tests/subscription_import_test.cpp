// SPDX-License-Identifier: MIT
// Podcast subscription import: OPML and iTunes library XML (subscription_import.py).
#include "subscription_import.hpp"
#include <QFile>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace deintunes::desktop::qt;
namespace {

void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-subimport-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    std::filesystem::path write(const std::string& name, const std::string& bytes) const {
        const auto file = path / name;
        std::ofstream stream(file, std::ios::binary);
        stream << bytes;
        stream.close();
        return file;
    }
};

void feed_key_normalizes() {
    // subscription_import.py:28-36: scheme and host fold, path/query keep their case,
    // the fragment is dropped, the empty path becomes "/".
    QString error;
    const auto key = feed_key(QStringLiteral("HTTPS://Example.COM/Feed/Path?Token=AbC#frag"), &error);
    require(key.has_value() && *key == QStringLiteral("https://example.com/Feed/Path?Token=AbC"),
            "feed_key did not normalize scheme/host or dropped the path case");
    require(!feed_key(QStringLiteral("ftp://example.com/feed")).has_value(),
            "feed_key accepted a non-HTTP(S) address");
    require(!feed_key(QStringLiteral("example.com/feed")).has_value(),
            "feed_key accepted an address without a scheme");
    require(!feed_key(QStringLiteral("https://exa\nmple.com/feed")).has_value(),
            "feed_key accepted a control character");
    const auto bare = feed_key(QStringLiteral("http://Example.com"), &error);
    require(bare.has_value() && *bare == QStringLiteral("http://example.com/"),
            "feed_key did not default the path to a slash");
}

void opml_is_read() {
    // :84-85: only outlines with an explicit xmlUrl count.
    Temporary temporary;
    const auto file = temporary.write("feeds.opml", R"(<?xml version="1.0" encoding="UTF-8"?>
<opml version="2.0"><head><title>Abos</title></head><body>
  <outline text="Gruppe">
    <outline type="rss" text="Show A" title="Show A" xmlUrl="https://Feeds.Example.com/A.xml"/>
    <outline type="rss" text="Show B" xmlUrl="http://feeds.example.com/B.xml?x=1"/>
    <outline type="rss" text="Doppelt" xmlUrl="HTTPS://feeds.example.com/A.xml"/>
    <outline type="rss" text="Kaputt" xmlUrl="ftp://example.com/C.xml"/>
  </outline>
</body></opml>
)");
    QString error;
    const auto feeds = read_subscriptions(file, error);
    require(error.isEmpty(), "The OPML export was rejected");
    require(feeds.size() == 2, "The OPML export did not yield the two unique feeds");
    require(feeds[0].url == QStringLiteral("https://feeds.example.com/A.xml") &&
                feeds[0].title == QStringLiteral("Show A"),
            "The first outline lost its address or title");
    require(feeds[1].url == QStringLiteral("http://feeds.example.com/B.xml?x=1"),
            "The second outline lost its query");
}

void itunes_xml_is_read() {
    // :86-100: Tracks -> dict -> "Podcast URL" / "Podcast Feed URL" / "Feed URL";
    // the title is Album, then Name.
    Temporary temporary;
    const auto file = temporary.write("Library.xml", R"(<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
  <key>Tracks</key>
  <dict>
    <key>1</key><dict>
      <key>Name</key><string>Folge 1</string>
      <key>Album</key><string>Sendung A</string>
      <key>Podcast URL</key><string>https://Feeds.Example.com/a.xml</string>
    </dict>
    <key>2</key><dict>
      <key>Name</key><string>Folge 2</string>
      <key>Feed URL</key><string>http://feeds.example.com/b.xml</string>
    </dict>
    <key>3</key><dict>
      <key>Name</key><string>Ein Lied</string>
      <key>Artist</key><string>Band</string>
    </dict>
  </dict>
</dict></plist>
)");
    QString error;
    const auto feeds = read_subscriptions(file, error);
    require(error.isEmpty(), "The iTunes XML was rejected");
    require(feeds.size() == 2, "The iTunes XML did not yield the two podcast feeds");
    require(feeds[0].title == QStringLiteral("Sendung A") &&
                feeds[0].url == QStringLiteral("https://feeds.example.com/a.xml"),
            "The first iTunes feed lost its Album title");
    require(feeds[1].title == QStringLiteral("Folge 2") &&
                feeds[1].url == QStringLiteral("http://feeds.example.com/b.xml"),
            "The second iTunes feed did not fall back to Name");
}

void invalid_input_is_rejected() {
    Temporary temporary;
    {
        const auto file = temporary.write("entity.xml",
                                          "<!DOCTYPE x [<!ENTITY y \"z\">]><opml/>");
        QString error;
        require(read_subscriptions(file, error).empty() && !error.isEmpty(),
                "An entity declaration was accepted");
    }
    {
        const auto file = temporary.write("wrong.xml", "<html><body/></html>");
        QString error;
        require(read_subscriptions(file, error).empty() && !error.isEmpty(),
                "A document without the OPML/plist root was accepted");
    }
    {
        const auto file = temporary.write("broken.xml", "<opml><body>");
        QString error;
        require(read_subscriptions(file, error).empty() && !error.isEmpty(),
                "Malformed XML was accepted");
    }
    {
        const auto file = temporary.write("Library.itl", "hdfm0000binary");
        QString error;
        // :45-48 - the binary path needs AES; the port reports the reference's advice.
        require(read_subscriptions(file, error).empty() && error.contains("XML"),
                "A binary ITL library was not refused with the XML guidance");
    }
}

void checks() {
    feed_key_normalizes();
    opml_is_read();
    itunes_xml_is_read();
    invalid_input_is_rejected();
}

} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated podcast subscription import: feed keys, OPML, iTunes XML "
                     "and rejected input\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
