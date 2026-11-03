// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database.hpp"
#include "deintunes/ipod/metadata.hpp"
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>

namespace {
using namespace deintunes::ipod;
void json_string(std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    std::cout << '"';
    for (const unsigned char ch : text) {
        if (ch == '"' || ch == '\\') std::cout << '\\' << static_cast<char>(ch);
        else if (ch < 0x20) std::cout << "\\u00" << hex[ch >> 4] << hex[ch & 15];
        else std::cout << static_cast<char>(ch);
    }
    std::cout << '"';
}
void json_hex(std::span<const std::uint8_t> bytes) {
    constexpr char hex[] = "0123456789abcdef";
    std::cout << '"';
    for (const auto byte : bytes) std::cout << hex[byte >> 4] << hex[byte & 15];
    std::cout << '"';
}
void json_record(const DatabaseContent& db, const MediaRecord& record) {
    std::cout << "{\"offset\":" << record.chunk.offset << ",\"header_length\":" << record.chunk.header_length << ",\"fields\":{";
    bool first = true;
    for (const auto& field : db.fields(record.chunk)) {
        if (!first) std::cout << ',';
        first = false;
        json_string(field.name); std::cout << ':';
        // Integer strings are exact even in clients with 53-bit JSON numbers.
        if (const auto* value = std::get_if<std::uint64_t>(&field.value)) json_string(std::to_string(*value));
        else if (const auto* signed_value = std::get_if<std::int64_t>(&field.value)) json_string(std::to_string(*signed_value));
        else if (const auto* real = std::get_if<float>(&field.value)) {
            if (std::isfinite(*real)) std::cout << std::setprecision(std::numeric_limits<float>::max_digits10) << *real;
            else json_string(std::isnan(*real) ? "nan" : *real < 0 ? "-inf" : "inf");
        } else json_hex(db.bytes(std::get<ByteRange>(field.value)));
    }
    std::cout << "},\"metadata\":[";
    first = true;
    for (const auto& object : record.metadata) {
        if (!first) std::cout << ',';
        first = false;
        std::cout << "{\"type\":";
        if (object.type) std::cout << *object.type; else std::cout << "null";
        std::cout << ",\"text\":";
        if (object.text) json_string(*object.text); else std::cout << "null";
        if (!object.text) {
            std::cout << ",\"raw_hex\":";
            json_hex(db.bytes({object.chunk.offset, object.chunk.total_length}));
        }
        std::cout << '}';
    }
    std::cout << "],\"trailing_hex\":";
    json_hex(db.bytes(record.trailing_bytes));
    std::cout << '}';
}
void json_records(const DatabaseContent& db, const std::vector<MediaRecord>& records) {
    std::cout << '[';
    bool first = true;
    for (const auto& record : records) {
        if (!first) std::cout << ',';
        first = false;
        json_record(db, record);
    }
    std::cout << ']';
}
void json_content(const DatabaseContent& db) {
    std::cout << ",\"tracks\":"; json_records(db, db.tracks);
    std::cout << ",\"albums\":"; json_records(db, db.albums);
    std::cout << ",\"artists\":"; json_records(db, db.artists);
    std::cout << ",\"playlists\":[";
    bool first = true;
    for (const auto& playlist : db.playlists) {
        if (!first) std::cout << ',';
        first = false;
        std::cout << "{\"dataset_type\":" << playlist.dataset_type << ",\"record\":";
        json_record(db, playlist.record);
        std::cout << ",\"entries\":[";
        bool first_entry = true;
        for (const auto& entry : playlist.entries) {
            if (!first_entry) std::cout << ',';
            first_entry = false;
            json_record(db, entry.record);
        }
        std::cout << "]}";
    }
    std::cout << ']';
}
} // namespace

int inspect(const std::filesystem::path& path, bool metadata) {
    try {
        std::optional<deintunes::ipod::DatabaseContent> content;
        std::optional<deintunes::ipod::DatabaseIndex> index;
        if (metadata) content.emplace(deintunes::ipod::read_database_file(path));
        else index.emplace(deintunes::ipod::index_database_file(path));
        const auto& db = content ? content->index : *index;
        std::cout << "{\"version\":" << db.version << ",\"database_id\":\"" << db.database_id
                  << "\",\"platform\":" << db.platform << ",\"header_length\":" << db.header_length
                  << ",\"total_length\":" << db.total_length << ",\"hashing_scheme\":";
        if (db.hashing_scheme) std::cout << *db.hashing_scheme; else std::cout << "null";
        std::cout << ",\"datasets\":[";
        bool first = true;
        for (const auto& data : db.datasets) {
            if (!first) std::cout << ',';
            first = false;
            std::cout << "{\"type\":" << data.type << ",\"offset\":" << data.chunk.offset
                      << ",\"length\":" << data.chunk.total_length << ",\"record_count\":";
            if (data.list_magic) std::cout << data.records.size(); else std::cout << "null";
            std::cout << '}';
        }
        std::cout << ']';
        if (content) json_content(*content);
        std::cout << "}\n";
        return 0;
    } catch (const deintunes::ipod::DatabaseError& error) {
        std::cerr << "Database error " << static_cast<int>(error.code()) << ": " << error.what() << '\n';
        return 1;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
#else
int main(int argc, char** argv) {
#endif
    const bool metadata = argc == 3 && std::filesystem::path(argv[1]) == "--metadata";
    if (argc != 2 && !metadata) {
        std::cerr << "Usage: deintunes-db-inspect [--metadata] <iTunesDB-file>\n";
        return 2;
    }
    return inspect(std::filesystem::path(argv[metadata ? 2 : 1]), metadata);
}
