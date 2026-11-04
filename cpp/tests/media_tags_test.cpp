// SPDX-License-Identifier: MIT
#include "deintunes/ipod/media_transfer.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>
#include <vector>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) {
    try { operation(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-tags-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
Bytes syncsafe(std::size_t value) {
    return {static_cast<std::uint8_t>((value >> 21) & 0x7f), static_cast<std::uint8_t>((value >> 14) & 0x7f),
            static_cast<std::uint8_t>((value >> 7) & 0x7f), static_cast<std::uint8_t>(value & 0x7f)};
}
Bytes frame(const std::string& id, const Bytes& payload) {
    Bytes out(id.begin(), id.end());
    const auto size = syncsafe(payload.size());
    out.insert(out.end(), size.begin(), size.end());
    out.push_back(0); out.push_back(0); // flags
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
Bytes text(const std::string& value) {
    Bytes payload{3}; // UTF-8
    payload.insert(payload.end(), value.begin(), value.end());
    return payload;
}
Bytes described(const std::string& description, const std::string& value) {
    Bytes payload{3};
    payload.insert(payload.end(), description.begin(), description.end());
    payload.push_back(0);
    payload.insert(payload.end(), value.begin(), value.end());
    return payload;
}

void write_mp3(const std::filesystem::path& file, const std::vector<Bytes>& frames) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test MP3");
    if (!frames.empty()) {
        Bytes body;
        for (const auto& item : frames) body.insert(body.end(), item.begin(), item.end());
        const std::array<char, 3> magic{'I', 'D', '3'};
        out.write(magic.data(), 3);
        const std::array<std::uint8_t, 3> header{4, 0, 0};
        const auto size = syncsafe(body.size());
        out.write(reinterpret_cast<const char*>(header.data()), 3);
        out.write(reinterpret_cast<const char*>(size.data()), 4);
        out.write(reinterpret_cast<const char*>(body.data()), static_cast<std::streamsize>(body.size()));
    }
    const std::size_t length = 144 * 128000 / 44100;
    Bytes audio(length, 0);
    audio[0] = 0xff; audio[1] = 0xfb; audio[2] = 0x90; audio[3] = 0x00;
    for (std::size_t i = 0; i < 20; ++i)
        out.write(reinterpret_cast<const char*>(audio.data()), static_cast<std::streamsize>(audio.size()));
}
void be32(Bytes& bytes, std::size_t at, std::uint32_t value) {
    bytes.at(at) = static_cast<std::uint8_t>(value >> 24);
    bytes.at(at + 1) = static_cast<std::uint8_t>(value >> 16);
    bytes.at(at + 2) = static_cast<std::uint8_t>(value >> 8);
    bytes.at(at + 3) = static_cast<std::uint8_t>(value);
}
Bytes box(std::string_view type, const Bytes& payload) {
    Bytes result(8 + payload.size(), 0);
    be32(result, 0, static_cast<std::uint32_t>(result.size()));
    std::copy(type.begin(), type.end(), result.begin() + 4);
    std::copy(payload.begin(), payload.end(), result.begin() + 8);
    return result;
}
Bytes concat(std::initializer_list<Bytes> parts) {
    Bytes result;
    for (const auto& part : parts) result.insert(result.end(), part.begin(), part.end());
    return result;
}
Bytes chap_frame(const std::string& title, std::uint32_t start_ms, std::uint32_t end_ms) {
    // CHAP payload: NUL-terminated element id, then start, end and the two
    // byte offsets, then ordinary sub-frames.
    Bytes payload{'c', 'h', 'a', 'p', 0};
    const auto times = payload.size();
    payload.resize(times + 16);
    be32(payload, times, start_ms);
    be32(payload, times + 4, end_ms);
    be32(payload, times + 8, 0xffffffffU);
    be32(payload, times + 12, 0xffffffffU);
    const auto title_frame = frame("TIT2", text(title));
    payload.insert(payload.end(), title_frame.begin(), title_frame.end());
    return frame("CHAP", payload);
}
Bytes utf8_item(const std::string& type, const std::string& value) {
    Bytes head(8, 0);
    be32(head, 0, 1); // UTF-8
    return box(type, box("data", concat({head, Bytes(value.begin(), value.end())})));
}
Bytes int_item(const std::string& type, std::uint32_t first, std::uint32_t second) {
    Bytes head(8, 0);
    Bytes value(8, 0);
    value[3] = static_cast<std::uint8_t>(first);
    value[5] = static_cast<std::uint8_t>(second);
    return box(type, box("data", concat({head, value})));
}
Bytes flag_item(const std::string& type, std::uint8_t value) {
    Bytes head(8, 0);
    return box(type, box("data", concat({head, Bytes{value}})));
}
Bytes picture_frame(const std::string& mime, std::uint8_t type, const Bytes& image) {
    Bytes payload{3}; // UTF-8 description
    payload.insert(payload.end(), mime.begin(), mime.end());
    payload.push_back(0);
    payload.push_back(type);
    payload.push_back(0); // empty description
    payload.insert(payload.end(), image.begin(), image.end());
    return frame("APIC", payload);
}
Bytes popm_frame(std::uint8_t rating, std::uint32_t counter) {
    Bytes payload{'u', 's', 'e', 'r', 0, rating};
    for (int shift = 24; shift >= 0; shift -= 8)
        payload.push_back(static_cast<std::uint8_t>((counter >> shift) & 0xff));
    return frame("POPM", payload);
}
Bytes cover_item(std::uint32_t data_type, const Bytes& image) {
    Bytes head(8, 0);
    be32(head, 0, data_type);
    return box("covr", box("data", concat({head, image})));
}
Bytes season_item(std::uint32_t season) {
    Bytes head(8, 0);
    be32(head, 0, 21); // signed big-endian integer
    Bytes value(4, 0);
    be32(value, 0, season);
    return box("tvsn", box("data", concat({head, value})));
}
Bytes chpl_atom(const std::vector<std::pair<std::uint32_t, std::string>>& chapters) {
    Bytes payload;
    payload.push_back(1); // version 1: 32-bit entry count
    Bytes count(4, 0);
    be32(count, 0, static_cast<std::uint32_t>(chapters.size()));
    payload.insert(payload.end(), count.begin(), count.end());
    for (const auto& [start_ms, title] : chapters) {
        Bytes start_bytes(8, 0);
        be32(start_bytes, 4, static_cast<std::uint32_t>(static_cast<std::uint64_t>(start_ms) * 10000));
        payload.insert(payload.end(), start_bytes.begin(), start_bytes.end());
        payload.push_back(static_cast<std::uint8_t>(title.size()));
        payload.insert(payload.end(), title.begin(), title.end());
    }
    return box("chpl", payload);
}
void write_m4a(const std::filesystem::path& file, const std::vector<Bytes>& items, const Bytes& udta_extra = {}) {
    auto ftyp_payload = Bytes(16, 0);
    std::copy_n("M4A ", 4, ftyp_payload.begin());
    std::copy_n("M4A ", 4, ftyp_payload.begin() + 8);
    Bytes mvhd(100, 0);
    be32(mvhd, 12, 44100); be32(mvhd, 16, 44100 * 2);
    Bytes mdhd(24, 0);
    be32(mdhd, 12, 44100); be32(mdhd, 16, 44100 * 2);
    Bytes hdlr(24, 0);
    std::copy_n("soun", 4, hdlr.begin() + 8);
    Bytes stsd(44, 0);
    be32(stsd, 4, 1); be32(stsd, 8, 36);
    std::copy_n("mp4a", 4, stsd.begin() + 12);
    stsd[23] = 1; stsd[33] = 2; stsd[35] = 16;
    be32(stsd, 40, 44100U << 16);
    const auto mdia = box("mdia", concat({box("mdhd", mdhd), box("hdlr", hdlr),
        box("minf", box("stbl", box("stsd", stsd)))}));
    Bytes ilst_payload;
    for (const auto& item : items) ilst_payload.insert(ilst_payload.end(), item.begin(), item.end());
    Bytes meta_payload(4, 0); // full-box version/flags
    const auto ilst = box("ilst", ilst_payload);
    meta_payload.insert(meta_payload.end(), ilst.begin(), ilst.end());
    const auto moov = box("moov", concat({box("mvhd", mvhd), box("trak", mdia),
        box("udta", concat({box("meta", meta_payload), udta_extra}))}));
    const auto all = concat({box("ftyp", ftyp_payload), moov, box("mdat", Bytes(400, 0x55))});
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test M4A");
    out.write(reinterpret_cast<const char*>(all.data()), static_cast<std::streamsize>(all.size()));
}
} // namespace

int main() {
    try {
        Temporary temp;
        const auto mp3 = temp.path / "episode.mp3";
        write_mp3(mp3, {
            frame("TIT2", text("Folge 1 \xe2\x80\x93 Start")),
            frame("TPE1", text("Gastgeber")),
            frame("TALB", text("Sendung")),
            frame("TPE2", text("Gastgeber")),
            frame("TCON", text("Podcast")),
            frame("TCOM", text("Komponist")),
            frame("TIT1", text("Gruppe")),
            frame("TRCK", text("3/12")),
            frame("TPOS", text("2/2")),
            frame("TDRC", text("2026-02-03")),
            frame("TCAT", text("Nachrichten")),
            frame("TXXX", described("DESCRIPTION", "Erste Folge")),
            frame("TXXX", described("SHOW", "T\xc3\xa4gliche Sendung")),
            frame("TXXX", described("EPISODE_ID", "ep-1")),
            frame("TXXX", described("NETWORK", "Netzwerk")),
            frame("TXXX", described("SORT_SHOW", "Taegliche Sendung")),
            frame("PCST", {}),
            frame("WFED", Bytes{'h', 't', 't', 'p', 's', ':', '/', '/', 'e', 'x', 'a', 'm', 'p', 'l', 'e', '.',
                                 'i', 'n', 'v', 'a', 'l', 'i', 'd', '/', 'f', '.', 'x', 'm', 'l'}),
        });
        const auto tags = read_media_tags(mp3);
        require(tags.title == "Folge 1 \xe2\x80\x93 Start", "ID3 title is wrong");
        require(tags.artist == "Gastgeber" && tags.album == "Sendung" && tags.album_artist == "Gastgeber",
            "ID3 artist/album is wrong");
        require(tags.genre == "Podcast" && tags.composer == "Komponist" && tags.grouping == "Gruppe",
            "ID3 genre/composer/grouping is wrong");
        require(tags.track_number == 3 && tags.total_tracks == 12 && tags.disc_number == 2 && tags.total_discs == 2,
            "ID3 track/disc pair is wrong");
        require(tags.year == 2026, "ID3 year is wrong");
        require(tags.category == "Nachrichten", "ID3 category is wrong");
        require(tags.show_name == "T\xc3\xa4gliche Sendung", "ID3 show name is wrong");
        require(tags.description == "Erste Folge" && tags.episode_id == "ep-1" && tags.network_name == "Netzwerk",
            "ID3 described fields are wrong");
        require(tags.sort_show == "Taegliche Sendung", "ID3 sort show is wrong");
        require(tags.is_podcast, "ID3 podcast flag was not read");
        require(tags.podcast_rss_url == "https://example.invalid/f.xml", "ID3 feed URL is wrong");

        const auto plain = temp.path / "plain.mp3";
        write_mp3(plain, {});
        const auto empty = read_media_tags(plain);
        require(empty.title.empty() && empty.artist.empty() && !empty.is_podcast,
            "Untagged MP3 produced tags");
        require(empty.cover_art.empty() && empty.cover_art_mime.empty() && !empty.has_rating &&
                    empty.tv_season == 0,
            "Untagged MP3 exposed cover art or a rating");

        // Embedded cover art keeps the stored bytes; the first picture wins and
        // POPM keeps the raw rating byte plus its play counter.
        const Bytes image{0x89, 'P', 'N', 'G', 1, 2, 3, 4};
        const auto artwork_mp3 = temp.path / "artwork.mp3";
        write_mp3(artwork_mp3, {
            frame("TIT2", text("Mit Cover")),
            picture_frame("image/png", 3, image),
            picture_frame("image/jpeg", 4, Bytes{9, 9}),
            popm_frame(196, 7),
        });
        const auto artwork = read_media_tags(artwork_mp3);
        require(artwork.cover_art == image, "ID3 cover art bytes are wrong");
        require(artwork.cover_art_mime == "image/png", "ID3 cover art MIME is wrong");
        require(artwork.has_rating && artwork.rating == 196 && artwork.rating_counter == 7,
            "ID3 POPM values are wrong");

        // MP4 stores the same picture in "covr" and the season in "tvsn".
        const auto covered_m4b = temp.path / "covered.m4b";
        write_m4a(covered_m4b,
            {utf8_item("\xa9" "nam", "Buch"), cover_item(14, image), season_item(3)});
        const auto covered = read_media_tags(covered_m4b);
        require(covered.cover_art == image && covered.cover_art_mime == "image/png", "MP4 covr is wrong");
        require(covered.tv_season == 3, "MP4 tvsn is wrong");

        const auto m4b = temp.path / "book.m4b";
        write_m4a(m4b, {
            utf8_item("\xa9" "nam", "Kapitel 1"),
            utf8_item("\xa9" "ART", "Erz\xc3\xa4hler"),
            utf8_item("aART", "Autor"),
            utf8_item("\xa9" "alb", "Buch"),
            utf8_item("\xa9" "gen", "H\xc3\xb6rbuch"),
            utf8_item("\xa9" "day", "2025"),
            utf8_item("desc", "Beschreibung"),
            int_item("trkn", 4, 9),
            int_item("disk", 2, 2),
            flag_item("stik", 2),
        });
        const auto m4b_tags = read_media_tags(m4b);
        require(m4b_tags.title == "Kapitel 1" && m4b_tags.album == "Buch", "MP4 title/album is wrong");
        require(m4b_tags.artist == "Erz\xc3\xa4hler" && m4b_tags.album_artist == "Autor", "MP4 artist is wrong");
        require(m4b_tags.genre == "H\xc3\xb6rbuch" && m4b_tags.year == 2025, "MP4 genre/year is wrong");
        require(m4b_tags.track_number == 4 && m4b_tags.total_tracks == 9, "MP4 track pair is wrong");
        require(m4b_tags.disc_number == 2 && m4b_tags.total_discs == 2, "MP4 disc pair is wrong");
        require(m4b_tags.is_audiobook && !m4b_tags.is_podcast, "MP4 stik audiobook was not read");
        require(m4b_tags.description == "Beschreibung", "MP4 description is wrong");

        const auto m4a = temp.path / "podcast.m4a";
        write_m4a(m4a, {utf8_item("catg", "News"), utf8_item("purl", "https://example.invalid/p.xml"),
                        utf8_item("tvsh", "Sendung"), utf8_item("tven", "S01E05"),
                        flag_item("stik", 21)});
        const auto m4a_tags = read_media_tags(m4a);
        require(m4a_tags.is_podcast && !m4a_tags.is_audiobook, "MP4 stik podcast was not read");
        require(m4a_tags.category == "News" && m4a_tags.podcast_rss_url == "https://example.invalid/p.xml",
            "MP4 podcast fields are wrong");
        require(m4a_tags.show_name == "Sendung" && m4a_tags.episode_id == "S01E05", "MP4 show fields are wrong");

        const auto chaptered_mp3 = temp.path / "chaptered.mp3";
        write_mp3(chaptered_mp3, {
            frame("TIT2", text("Buch")),
            chap_frame("Kapitel 1", 0, 60000),
            chap_frame("Kapitel 2", 60000, 120000),
        });
        const auto chaptered_tags = read_media_tags(chaptered_mp3);
        require(chaptered_tags.chapters.size() == 2, "ID3 chapters were not read");
        require(chaptered_tags.chapters[0].start_ms == 0 && chaptered_tags.chapters[0].title == "Kapitel 1",
            "ID3 first chapter is wrong");
        require(chaptered_tags.chapters[1].start_ms == 60000 && chaptered_tags.chapters[1].title == "Kapitel 2",
            "ID3 second chapter is wrong");

        const auto chaptered_m4b = temp.path / "chaptered.m4b";
        write_m4a(chaptered_m4b, {utf8_item("\xa9" "nam", "Buch")},
            chpl_atom({{0, "Kapitel 1"}, {60000, "Kapitel 2"}}));
        const auto chaptered_m4b_tags = read_media_tags(chaptered_m4b);
        require(chaptered_m4b_tags.title == "Buch" && chaptered_m4b_tags.chapters.size() == 2,
            "MP4 chapters were not read");
        require(chaptered_m4b_tags.chapters[0].start_ms == 0 && chaptered_m4b_tags.chapters[0].title == "Kapitel 1",
            "MP4 first chapter is wrong");
        require(chaptered_m4b_tags.chapters[1].start_ms == 60000 && chaptered_m4b_tags.chapters[1].title == "Kapitel 2",
            "MP4 second chapter is wrong");

        const auto decreasing = temp.path / "decreasing.m4b";
        write_m4a(decreasing, {}, chpl_atom({{60000, "Zwei"}, {30000, "Eins"}}));
        require(read_media_tags(decreasing).chapters.empty(), "Out-of-order MP4 chapters were accepted");

        const auto unsupported = temp.path / "file.ogg";
        std::ofstream(unsupported, std::ios::binary).close();
        rejects([&] { read_media_tags(unsupported); }, "Unsupported tag format was accepted");
        const auto truncated = temp.path / "bad.mp3";
        {
            std::ofstream out(truncated, std::ios::binary);
            const std::array<char, 10> header{'I', 'D', '3', 4, 0, 0, 0, 0, 1, 0};
            out.write(header.data(), 10);
        }
        rejects([&] { read_media_tags(truncated); }, "Truncated ID3 tag was accepted");
        const auto broken = temp.path / "broken.m4a";
        {
            std::ofstream out(broken, std::ios::binary);
            const std::array<char, 8> box_bytes{0, 0, 0, 8, 'm', 'd', 'a', 't'};
            out.write(box_bytes.data(), 8);
        }
        rejects([&] { read_media_tags(broken); }, "MP4 without moov was accepted");
        std::cout << "Validated ID3v2 and MP4 tag extraction including podcast, audiobook, chapter, "
                     "cover art, rating and season fields\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
