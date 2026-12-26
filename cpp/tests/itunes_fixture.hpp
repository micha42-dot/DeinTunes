// SPDX-License-Identifier: MIT
#pragma once

#include "deintunes/ipod/aes.hpp"
#include <QString>
#include <QUrl>
#include <zlib.h>
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace itunes_fixture {

// ── binary library fixtures ────────────────────────────────────────────────
// native/tests/test_subscription_import.py:12-28 builds the same file: a "hdfm"
// header, the body AES-ECB encrypted over its leading whole blocks and zlib
// compressed, then one "mhoh"/"hohm" record per feed.

inline void put_number(std::string& target, std::size_t at, std::uint32_t value, bool little) {
    for (std::size_t index = 0; index < 4; ++index) {
        const auto shift = little ? index : 3 - index;
        target[at + index] = static_cast<char>((value >> (8 * shift)) & 0xFFu);
    }
}

// encoding 2 is UTF-8, encoding 1 is UTF-16 in the container's byte order.
inline std::string stored_text(const std::string& url, std::uint32_t encoding, bool little) {
    if (encoding == 2) return url;
    std::string text;
    for (const auto character : url) {
        const auto unit = static_cast<std::uint16_t>(static_cast<unsigned char>(character));
        text.push_back(static_cast<char>(little ? unit & 0xFF : unit >> 8));
        text.push_back(static_cast<char>(little ? unit >> 8 : unit & 0xFF));
    }
    return text;
}

inline std::string feed_record(const std::string& url, std::uint32_t kind, std::uint32_t encoding,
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
inline std::string atom_record(const std::string& url, bool little) {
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

inline std::string deflate_bytes(const std::string& source) {
    uLongf size = compressBound(static_cast<uLong>(source.size()));
    std::string target(size, '\0');
    const auto status = compress2(reinterpret_cast<Bytef*>(target.data()), &size,
                                  reinterpret_cast<const Bytef*>(source.data()),
                                  static_cast<uLong>(source.size()), Z_DEFAULT_COMPRESSION);
    if (status != Z_OK) throw std::runtime_error("zlib compression failed");
    target.resize(size);
    return target;
}

inline std::string itl_file(const std::vector<std::string>& records, bool little = true,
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

// A local song, two archived episodes with distinct GUIDs and a mixed playlist.
inline std::string full_library(const std::filesystem::path& media, bool little = true) {
    const auto block = [&](std::string name, std::size_t header, unsigned type, const std::string& data) {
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
    return itl_file({block("msdh",96,1,song+episode+other),
        block("msdh",96,2,list)},little,"12.13.0.9",true,false,true);
}

} // namespace itunes_fixture
