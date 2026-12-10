// SPDX-License-Identifier: MIT
// Podcast subscription import: OPML, iTunes library XML and the binary .itl
// library (subscription_import.py).
#include "deintunes/ipod/aes.hpp"
#include "subscription_import.hpp"
#include "itunes_library.hpp"
#include "host_index.hpp"
#include "playlist_store.hpp"
#include "playback_store.hpp"
#include "podcast_store.hpp"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QUrl>
#include <QFile>
#include <zlib.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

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

// ── binary library fixtures ────────────────────────────────────────────────
// native/tests/test_subscription_import.py:12-28 builds the same file: a "hdfm"
// header, the body AES-ECB encrypted over its leading whole blocks and zlib
// compressed, then one "mhoh"/"hohm" record per feed.

void put_number(std::string& target, std::size_t at, std::uint32_t value, bool little) {
    for (std::size_t index = 0; index < 4; ++index) {
        const auto shift = little ? index : 3 - index;
        target[at + index] = static_cast<char>((value >> (8 * shift)) & 0xFFu);
    }
}

// encoding 2 is UTF-8, encoding 1 is UTF-16 in the container's byte order.
std::string stored_text(const std::string& url, std::uint32_t encoding, bool little) {
    if (encoding == 2) return url;
    std::string text;
    for (const auto character : url) {
        const auto unit = static_cast<std::uint16_t>(static_cast<unsigned char>(character));
        text.push_back(static_cast<char>(little ? unit & 0xFF : unit >> 8));
        text.push_back(static_cast<char>(little ? unit >> 8 : unit & 0xFF));
    }
    return text;
}

std::string feed_record(const std::string& url, std::uint32_t kind, std::uint32_t encoding,
                        bool little) {
    const auto text = stored_text(url, encoding, little);
    std::string record(40, '\0');
    std::memcpy(record.data(), little ? "mhoh" : "hohm", 4);
    put_number(record, 4, 24, little);
    put_number(record, 8, static_cast<std::uint32_t>(40 + text.size()), little);
    put_number(record, 12, kind, little);
    put_number(record, 24, encoding, little);
    put_number(record, 28, static_cast<std::uint32_t>(text.size()), little);
    return record + text;
}

// :160-171 - the atom carries its size four bytes before the tag and its text 16
// bytes behind it, so the record keeps 16 free bytes before the atom's size field.
std::string atom_record(const std::string& url, bool little) {
    const auto text = url + '\0';
    const auto atom_size = static_cast<std::uint32_t>(20 + text.size());
    std::string record(36, '\0');
    std::memcpy(record.data(), little ? "mhoh" : "hohm", 4);
    put_number(record, 4, 24, little);
    put_number(record, 8, static_cast<std::uint32_t>(36 + text.size()), little);
    put_number(record, 12, 0x67, little);
    put_number(record, 16, atom_size, little);
    std::memcpy(record.data() + 20, little ? " lru" : "url ", 4);
    return record + text;
}

std::string deflate_bytes(const std::string& source) {
    uLongf size = compressBound(static_cast<uLong>(source.size()));
    std::string target(size, '\0');
    const auto status = compress2(reinterpret_cast<Bytef*>(target.data()), &size,
                                  reinterpret_cast<const Bytef*>(source.data()),
                                  static_cast<uLong>(source.size()), Z_DEFAULT_COMPRESSION);
    if (status != Z_OK) throw std::runtime_error("zlib compression failed");
    target.resize(size);
    return target;
}

std::string itl_file(const std::vector<std::string>& records, bool little = true,
                     const std::string& version = "12.13.10.3", bool compress = true,
                     bool truncated = false, bool sections = false) {
    std::string body = little ? "msdh" : "hdsm";
    body.resize(8, '\0');
    put_number(body, 4, 8, little);
    if (sections) body.clear();
    for (const auto& record : records) body += record;
    const auto packed = compress ? deflate_bytes(body) : body;
    // :124-126 - format 10 and later encrypt only the leading part of the body.
    const auto major = version.empty() ? 0 : std::stoi(version.substr(0, version.find('.')));
    auto encrypted = major >= 10 ? std::min<std::size_t>(packed.size(), 102400) : packed.size();
    encrypted -= encrypted % 16;
    auto stored = packed;
    if (encrypted) {
        const std::array<std::uint8_t, 16> key{'B', 'H', 'U', 'I', 'L', 'u', 'i', 'l',
                                               'f', 'g', 'h', 'u', 'i', 'l', 'a', '3'};
        const auto blocks = deintunes::ipod::aes128_ecb(
            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(stored.data()),
                                          encrypted),
            key, true);
        std::memcpy(stored.data(), blocks.data(), blocks.size());
    }
    std::string header(144, '\0');
    // The container header is big-endian whenever the magic is "hdfm"; only the
    // records inside the body follow the container's own byte order.
    std::memcpy(header.data(), "hdfm", 4);
    put_number(header, 4, static_cast<std::uint32_t>(header.size()), false);
    put_number(header, 8, static_cast<std::uint32_t>(header.size() + stored.size()), false);
    header[16] = static_cast<char>(version.size());
    std::memcpy(header.data() + 17, version.data(), version.size());
    auto file = header + stored;
    if (truncated) file.pop_back();
    return file;
}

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
        // :47-48 - the .itl suffix without the container magic is not a library.
        const auto file = temporary.write("broken.itl", "not a library");
        QString error;
        require(read_subscriptions(file, error).empty() && error.contains("XML"),
                "An .itl file without the container magic was not refused with the XML guidance");
    }
    {
        // :113-117 - the header names a file size the file does not have.
        const auto file = temporary.write(
            "truncated.itl",
            itl_file({feed_record("https://example.test/rss", 0x131, 2, true)}, true,
                     "12.13.10.3", true, true));
        QString error;
        require(read_subscriptions(file, error).empty() && !error.isEmpty(),
                "A truncated binary library was accepted");
    }
    {
        // :127-136 - the body is neither a container nor a readable zlib stream.
        auto bytes = itl_file({feed_record("https://example.test/rss", 0x131, 2, true)}, true,
                              "12.13.10.3", false);
        bytes[144] = 'x'; // the first encrypted block no longer decrypts to "msdh"
        const auto file = temporary.write("damaged.itl", bytes);
        QString error;
        require(read_subscriptions(file, error).empty() && error.contains("XML"),
                "A damaged binary library body was accepted");
    }
}

void binary_library_is_read() {
    Temporary temporary;
    // native/tests/test_subscription_import.py:31-39 - the same fixture: one feed
    // record in a compressed body, the address keeps its case.
    const auto file = temporary.write(
        "iTunes Library.itl",
        itl_file({feed_record("https://example.test/feed.xml?token=CaseSensitive", 0x131, 2,
                              true)}));
    QString error;
    const auto feeds = read_subscriptions(file, error);
    require(error.isEmpty(), "The binary iTunes library was rejected");
    require(feeds.size() == 1 &&
                feeds[0].url == QStringLiteral("https://example.test/feed.xml?token=CaseSensitive"),
            "The binary library lost the feed address or its case");
}

void binary_library_containers_are_read() {
    // :111-173 - the layouts a real library can carry: both byte orders, a UTF-16
    // address, a body that already carries the container, format 9 (whole body
    // encrypted) and the older podcast playlist atom.
    Temporary temporary;
    struct Case {
        const char* name;
        std::string bytes;
        const char* url;
    };
    const std::vector<Case> cases{
        {"big-endian.itl",
         itl_file({feed_record("https://example.test/zwei.xml", 0x131, 1, false)}, false),
         "https://example.test/zwei.xml"},
        {"uncompressed.itl",
         itl_file({feed_record("https://example.test/drei.xml", 0x25, 2, true)}, true,
                  "12.13.10.3", false),
         "https://example.test/drei.xml"},
        {"format9.itl",
         itl_file({feed_record("https://example.test/vier.xml", 0x131, 2, true)}, true, "9.2.1"),
         "https://example.test/vier.xml"},
        {"atom.itl", itl_file({atom_record("https://example.test/fuenf.xml", true)}),
         "https://example.test/fuenf.xml"},
        {"atom-big-endian.itl",
         itl_file({atom_record("https://example.test/sechs.xml", false)}, false),
         "https://example.test/sechs.xml"},
    };
    for (const auto& entry : cases) {
        const auto file = temporary.write(entry.name, entry.bytes);
        QString error;
        const auto feeds = read_subscriptions(file, error);
        require(error.isEmpty(), entry.name);
        require(feeds.size() == 1 && feeds[0].url == QString::fromUtf8(entry.url), entry.name);
    }
}

void binary_library_deduplicates() {
    Temporary temporary;
    // :51-55 - two records with the same feed collapse into one entry.
    const auto file = temporary.write(
        "twice.itl",
        itl_file({feed_record("https://Example.test/rss", 0x131, 2, true),
                  feed_record("https://example.test/rss", 0x131, 2, true)}));
    QString error;
    const auto feeds = read_subscriptions(file, error);
    require(error.isEmpty() && feeds.size() == 1 &&
                feeds[0].url == QStringLiteral("https://example.test/rss"),
            "The binary library did not deduplicate by feed key");
}

void checks() {
    feed_key_normalizes();
    opml_is_read();
    itunes_xml_is_read();
    binary_library_is_read();
    binary_library_containers_are_read();
    binary_library_deduplicates();
    invalid_input_is_rejected();
}

void full_library_import() {
    Temporary temp;
    const auto media = temp.path / "Artist" / "Song #1.mp3";
    for (bool little : {false,true}) {
        const auto block = [&](std::string name, size_t header, unsigned type, const std::string& data) {
            if (!little) std::reverse(name.begin(),name.end());
            name.resize(header, '\0');
            put_number(name,4,header,little);
            put_number(name,8,header+data.size(),little);
            put_number(name,12,type,little);
            return name + data;
        };
        auto song = block("mith",156,3,feed_record("Song",2,2,little) +
            feed_record("Artist",4,2,little) +
            feed_record(QUrl::fromLocalFile(QString::fromStdWString(media.wstring())).toEncoded().toStdString(),11,2,little));
        put_number(song,16,42,little);
        put_number(song,36,3,little);
        const auto make_episode = [&](const std::string& guid) {
            std::string guid_record = block("mhoh",24,0x13,guid);
            return block("mith",156,5,feed_record("Episode",2,2,little) + guid_record +
            feed_record("Show",3,2,little) + feed_record("https://example.test/series",0x25,2,little) +
            feed_record("https://example.test/episode.mp3",0xb,2,little));
        };
        auto episode = make_episode("episode-a");
        put_number(episode,16,43,little);
        auto other = make_episode("episode-b");
        put_number(other,16,44,little);
        auto member = block("mtph",28,0,{});
        put_number(member,24,43,little);
        auto second = member;
        put_number(second,24,42,little);
        auto list = block("miph",448,1,feed_record("Trip",0x64,2,little)+member+second);
        const auto file = temp.write("iTunes Library.itl", itl_file({block("msdh",96,1,song+episode+other),
            block("msdh",96,2,list)},little,"12.13.0.9",true,false,true));
        const auto output = temp.path / (little ? "pc-le" : "pc-be");
        for (int repeat=0; repeat<2; ++repeat) {
            const auto imported = import_itunes_library(file,output);
            const auto catalog = load_local_subscriptions(output);
            require(imported.files==1 && catalog.size()==1 && catalog.front().episodes.size()==2 &&
                    catalog.front().episodes.front().archived, "The offline podcast import lost or duplicated an episode");
            require(merge_fetched_feed(catalog.front(),{}).episodes.size()==2,
                    "Refreshing the feed discarded episodes saved in iTunes");
            auto snapshot = read_host_index(output / "media-index.sqlite3",imported.configuration);
            require(snapshot->tracks.size()==1 && snapshot->tracks[0].title=="Song" &&
                    *snapshot->tracks[0].local_path==media, "The ITL song metadata or escaped local path changed");
            PlaylistStore store(output / "playlists.sqlite3");
            std::string error; require(store.open(error), "Cannot reopen the imported playlist store");
            const auto lists=store.all();
            require(lists.size()==1 && lists[0].title=="Trip","The ITL playlist was lost or duplicated");
            const auto payload=QJsonDocument::fromJson(QByteArray::fromStdString(lists[0].payload)).object();
            require(payload.value("itunes_members").toArray().at(0).toString().toStdString()==
                        itunes_episode_key(catalog.front(),catalog.front().episodes.front()) &&
                    payload.value("local_paths").toArray().size()==1, "The playlist lost its mixed membership");
        }
        const auto moved = output / "moved";
        for (const auto* album : {"album-a", "album-b", "wrong-size"}) {
            std::filesystem::create_directories(moved / album);
            std::ofstream(moved / album / media.filename()) << (std::string(album) == "wrong-size" ? "x" : "abc");
        }
        const auto missing = find_itunes_files(output, QString::fromStdWString(moved.wstring()));
        require(missing.size() == 1 && missing[0].candidates.size() == 2,
                "The location preview lost ambiguous candidates or accepted a wrong file size");
        const auto selected = missing[0].candidates.at(1);
        PlaybackStore history(output / "playback.sqlite3");
        history.save_playback(media, 1000, 9000, 1, false);
        relink_itunes_files(output, {{missing[0], selected}});
        const auto imported_again = import_itunes_library(file, output);
        const auto snapshot = read_host_index(output / "media-index.sqlite3", imported_again.configuration);
        const auto located = std::filesystem::path(selected.toStdWString());
        require(snapshot->tracks.size() == 1 && *snapshot->tracks[0].local_path == located &&
                    history.playback_state(located).position == 1000 &&
                    find_itunes_files(output, QString::fromStdWString(moved.wstring())).empty(),
                "Reimport lost the confirmed location or its playback position");
        PlaylistStore playlists(output / "playlists.sqlite3");
        std::string err;
        require(playlists.open(err), "Cannot read relocated playlist");
        const auto payload = QJsonDocument::fromJson(QByteArray::fromStdString(playlists.all()[0].payload)).object();
        require(payload.value("local_paths").toArray().at(0).toString() == selected &&
                    payload.value("itunes_members").toArray().at(1).toString() == selected,
                "A mixed iTunes playlist retained the missing path");
        const auto podcasts_only = output / "podcasts-only";
        const auto result = import_itunes_library(file,podcasts_only,true);
        require(result.feeds==1 && result.episodes==2 && !std::filesystem::exists(podcasts_only/"media-index.sqlite3"),
                "The podcast import wrote a PC media index");
    }
}

} // namespace

namespace {

std::string json_text(const QString& value) {
    std::string out{"\""};
    for (const auto character : value.toUtf8()) {
        switch (character) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(character) < 0x20) {
                char escaped[7];
                std::snprintf(escaped, sizeof(escaped), "\\u%04x",
                              static_cast<unsigned char>(character));
                out += escaped;
            } else {
                out += character;
            }
        }
    }
    return out + '"';
}

// cpp/tests/subscription_import_parity.py feeds "import <path>" lines and compares
// one JSON object per file with the retained Python reference.
int probe() {
    std::string line;
    while (std::getline(std::cin, line)) {
        const auto space = line.find(' ');
        const auto path = space == std::string::npos ? std::string{} : line.substr(space + 1);
        QString error;
        std::vector<SubscriptionReference> feeds;
        try {
            feeds = read_subscriptions(std::filesystem::path(path), error);
        } catch (const std::exception& failure) {
            // A probe line still has to answer: the parity script compares one object
            // per file and must not lose the process to one broken fixture.
            error = QString::fromUtf8(failure.what());
            feeds.clear();
        }
        std::cout << "{\"feeds\":[";
        for (std::size_t index = 0; index < feeds.size(); ++index) {
            if (index) std::cout << ',';
            std::cout << "{\"url\":" << json_text(feeds[index].url)
                      << ",\"title\":" << json_text(feeds[index].title) << '}';
        }
        std::cout << "],\"error\":" << json_text(error) << "}\n";
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    if (argc > 1 && std::string(argv[1]) == "--probe") return probe();
    try {
        checks();
        full_library_import();
        std::cout << "Validated podcast subscription import: feed keys, OPML, iTunes XML, "
                     "binary ITL libraries and rejected input\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
