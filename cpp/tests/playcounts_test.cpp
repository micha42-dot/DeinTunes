// SPDX-License-Identifier: MIT
// Checks the Play Counts reader and merge. Reference:
// itunesdb_parser/playcounts.py (libgpod playcounts_read()).
#include "deintunes/ipod/playcounts.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace deintunes::ipod;
using Bytes = std::vector<std::uint8_t>;

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index)
        bytes.at(at + index) = static_cast<std::uint8_t>(value >> (8 * index));
}

// One entry, `entry_length` bytes wide; fields beyond it stay zero.
Bytes entry_bytes(std::uint32_t play_count, std::uint32_t last_played, std::uint32_t bookmark,
                  std::uint32_t rating, std::uint32_t skip_count, std::uint32_t last_skipped,
                  std::size_t entry_length) {
    Bytes bytes(entry_length, 0);
    put(bytes, 0, play_count);
    if (entry_length >= 8) put(bytes, 4, last_played);
    if (entry_length >= 12) put(bytes, 8, bookmark);
    if (entry_length >= 16) put(bytes, 12, rating);
    if (entry_length >= 24) put(bytes, 20, skip_count);
    if (entry_length >= 28) put(bytes, 24, last_skipped);
    return bytes;
}

Bytes file_bytes(std::vector<Bytes> entries, std::size_t entry_length, std::uint32_t header_length = 16,
                 std::uint32_t count_override = 0xffffffffU) {
    Bytes bytes(header_length, 0);
    std::copy_n("mhdp", 4, bytes.begin());
    put(bytes, 4, header_length);
    put(bytes, 8, static_cast<std::uint32_t>(entry_length));
    put(bytes, 12, count_override == 0xffffffffU ? static_cast<std::uint32_t>(entries.size())
                                                 : count_override);
    for (const auto& entry : entries) bytes.insert(bytes.end(), entry.begin(), entry.end());
    return bytes;
}

void parse_checks() {
    // 1700000000 is 3782844800 in Mac seconds.
    const auto full = parse_play_counts(file_bytes(
        {entry_bytes(3, 3782844800U, 4200, 40, 7, 3782844900U, 28),
         entry_bytes(0, 0, 0, 0, 0, 0, 28)},
        28));
    require(full && full->size() == 2, "The entries were not read");
    require((*full)[0].play_count == 3 && (*full)[0].skip_count == 7, "The counts are wrong");
    require((*full)[0].bookmark_time == 4200, "The bookmark was not read");
    require((*full)[0].rating == 40, "A set rating was not read");
    require((*full)[1].rating == -1, "Rating 0 must mean unchanged");
    require((*full)[0].last_played_mac == 3782844800U, "The play timestamp is wrong");
    require((*full)[0].last_skipped_mac == 3782844900U, "The skip timestamp is wrong");
    require((*full)[0].has_data() && !(*full)[1].has_data(), "has_data is wrong");
    require((*full)[0].last_played_unix(DeviceTimeContext::utc()) == 1700000000,
            "The Mac timestamp was not converted");

    // Shorter entries only carry the fields they announce.
    const auto short_entry =
        parse_play_counts(file_bytes({entry_bytes(2, 3782844800U, 4200, 40, 7, 9, 16)}, 16));
    require(short_entry && short_entry->size() == 1, "A short entry was not read");
    require((*short_entry)[0].play_count == 2 && (*short_entry)[0].bookmark_time == 4200,
            "The short entry lost its fields");
    require((*short_entry)[0].skip_count == 0 && (*short_entry)[0].last_skipped_mac == 0,
            "The short entry invented fields");
    const auto play_only = parse_play_counts(file_bytes({entry_bytes(5, 1, 2, 3, 4, 5, 4)}, 4));
    require(play_only && (*play_only)[0].play_count == 5 && (*play_only)[0].last_played_mac == 0,
            "A play-count-only entry is wrong");

    // A header above 16 bytes is padding and still works.
    const auto padded = parse_play_counts(file_bytes({entry_bytes(1, 0, 0, 0, 0, 0, 28)}, 28, 32));
    require(padded && padded->size() == 1 && (*padded)[0].play_count == 1,
            "A padded header broke the read");

    // Refusals: too small, wrong magic, truncated, header shorter than 16.
    require(!parse_play_counts(Bytes(8, 0)), "A too small file was accepted");
    auto magic = file_bytes({entry_bytes(1, 0, 0, 0, 0, 0, 28)}, 28);
    magic[0] = 'x';
    require(!parse_play_counts(magic), "A wrong magic was accepted");
    require(!parse_play_counts(file_bytes({entry_bytes(1, 0, 0, 0, 0, 0, 28)}, 28, 16, 2)),
            "A truncated file was accepted");
    // A document that announces a header below the 16 bytes it needs.
    auto short_header = file_bytes({}, 28);
    put(short_header, 4, 8);
    require(!parse_play_counts(short_header), "A header below 16 bytes was accepted");
    require(parse_play_counts(file_bytes({}, 28))->empty(), "An empty document must yield no entries");
}

void merge_checks() {
    const auto utc = DeviceTimeContext::utc();
    std::vector<PlaybackCounters> tracks(3);
    tracks[0].play_count = 10;
    tracks[0].play_count_2 = 1;
    tracks[0].rating = 20;
    tracks[0].last_played = 1690000000;
    tracks[1].skip_count = 2;
    tracks[2].recent_play_count = 99; // stale session value
    const std::vector<PlayCountEntry> entries{
        PlayCountEntry{2, 3782844800U, 4200, 40, 1, 3782844900U},
        PlayCountEntry{0, 0, 0, 0, 3, 0},
    };
    const auto merged = merge_play_counts(entries, tracks, utc);
    require(merged.merged == 2 && merged.plays == 1 && merged.skips == 2 && merged.ratings == 1,
            "The merge counters are wrong");
    require(tracks[0].play_count == 12 && tracks[0].play_count_2 == 3,
            "The play counts are not additive");
    require(tracks[0].recent_play_count == 2, "The session delta was not stored");
    require(tracks[0].rating == 40 && tracks[0].app_rating == 20, "The rating backup is wrong");
    require(tracks[0].bookmark_time == 4200, "The bookmark was not taken over");
    require(tracks[0].last_played == 1700000000, "The newer play time was not taken over");
    require(tracks[1].skip_count == 5 && tracks[1].recent_skip_count == 3, "The skip count is wrong");
    require(tracks[1].play_count == 0 && tracks[1].recent_play_count == 0,
            "An empty entry added plays");
    require(tracks[2].recent_play_count == 0, "A row beyond the file kept its session delta");

    // An older timestamp never rewinds the stored one, no rating keeps the old value.
    std::vector<PlaybackCounters> older(1);
    older[0].last_played = 1800000000;
    older[0].rating = 60;
    const std::vector<PlayCountEntry> stale{PlayCountEntry{0, 3782844800U, 0, -1, 0, 0}};
    merge_play_counts(stale, older, utc);
    require(older[0].last_played == 1800000000, "The stored play time was rewound");
    require(older[0].rating == 60 && !older[0].app_rating, "An unchanged rating was overwritten");
}

void file_checks() {
    const auto base = std::filesystem::temp_directory_path() /
                      ("deintunes-playcounts-" + std::to_string(std::random_device{}()));
    const auto device = base / "ipod";
    std::filesystem::create_directories(device / "iPod_Control" / "iTunes");
    require(!read_play_counts(device), "A missing file must yield nothing");
    const auto bytes = file_bytes({entry_bytes(1, 3782844800U, 0, 0, 0, 0, 28)}, 28);
    {
        std::ofstream out(play_counts_path(device), std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    const auto read = read_play_counts(device);
    require(read && read->size() == 1 && (*read)[0].play_count == 1, "The file was not read");
    require(play_counts_path(device).filename() == "Play Counts", "The file name is wrong");
    require(!read_play_counts(device, 8), "The size guard was ignored");
    std::error_code ignored;
    std::filesystem::remove_all(base, ignored);
}

// ── Probe for the reference parity harness (no Qt, plain JSON output) ─────
// Request line: "<file-hex>;<track>;<track>..." where a track is
// "play_count_1,play_count_2,skip_count,rating,bookmark_time,last_played,
// last_skipped,recent_playcount,recent_skipcount".
std::string unhex(const std::string& text) {
    const auto digit = [](char ch) {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        return ch - 'A' + 10;
    };
    std::string out;
    out.reserve(text.size() / 2);
    for (std::size_t at = 0; at + 1 < text.size(); at += 2)
        out += static_cast<char>((digit(text[at]) << 4) | digit(text[at + 1]));
    return out;
}

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::string current;
    for (const char ch : text) {
        if (ch == separator) { parts.push_back(current); current.clear(); }
        else current += ch;
    }
    parts.push_back(current);
    return parts;
}

std::int64_t number_of(const std::string& text) {
    try {
        return std::stoll(text);
    } catch (const std::exception&) {
        return 0;
    }
}

std::string counters_json(const PlaybackCounters& counters) {
    std::string row = "{";
    row += "\"play_count_1\":" + std::to_string(counters.play_count);
    row += ",\"play_count_2\":" + std::to_string(counters.play_count_2);
    row += ",\"skip_count\":" + std::to_string(counters.skip_count);
    row += ",\"rating\":" + std::to_string(counters.rating);
    row += ",\"bookmark_time\":" + std::to_string(counters.bookmark_time);
    row += ",\"last_played\":" + std::to_string(counters.last_played);
    row += ",\"last_skipped\":" + std::to_string(counters.last_skipped);
    row += ",\"recent_playcount\":" + std::to_string(counters.recent_play_count);
    row += ",\"recent_skipcount\":" + std::to_string(counters.recent_skip_count);
    row += ",\"app_rating\":";
    row += counters.app_rating ? std::to_string(*counters.app_rating) : "null";
    row += "}";
    return row;
}

void probe() {
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        const auto parts = split(line, ';');
        const auto raw = unhex(parts[0]);
        const auto parsed = parse_play_counts(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size()));
        if (!parsed) {
            std::cout << "{\"ok\":false}\n";
            continue;
        }
        std::vector<PlaybackCounters> tracks;
        for (std::size_t at = 1; at < parts.size(); ++at) {
            if (parts[at].empty()) continue;
            const auto fields = split(parts[at], ',');
            PlaybackCounters counters;
            if (fields.size() >= 9) {
                counters.play_count = static_cast<std::uint32_t>(number_of(fields[0]));
                counters.play_count_2 = static_cast<std::uint32_t>(number_of(fields[1]));
                counters.skip_count = static_cast<std::uint32_t>(number_of(fields[2]));
                counters.rating = static_cast<std::int32_t>(number_of(fields[3]));
                counters.bookmark_time = static_cast<std::uint32_t>(number_of(fields[4]));
                counters.last_played = number_of(fields[5]);
                counters.last_skipped = number_of(fields[6]);
                counters.recent_play_count = static_cast<std::uint32_t>(number_of(fields[7]));
                counters.recent_skip_count = static_cast<std::uint32_t>(number_of(fields[8]));
            }
            tracks.push_back(counters);
        }
        const auto merged = merge_play_counts(*parsed, tracks, DeviceTimeContext::utc());

        std::string answer = "{\"ok\":true,\"entries\":[";
        for (std::size_t at = 0; at < parsed->size(); ++at) {
            const auto& entry = (*parsed)[at];
            if (at) answer += ",";
            answer += "{\"play_count\":" + std::to_string(entry.play_count);
            answer += ",\"last_played_mac\":" + std::to_string(entry.last_played_mac);
            answer += ",\"bookmark_time\":" + std::to_string(entry.bookmark_time);
            answer += ",\"rating\":" + std::to_string(entry.rating);
            answer += ",\"skip_count\":" + std::to_string(entry.skip_count);
            answer += ",\"last_skipped_mac\":" + std::to_string(entry.last_skipped_mac) + "}";
        }
        answer += "],\"tracks\":[";
        for (std::size_t at = 0; at < tracks.size(); ++at) {
            if (at) answer += ",";
            answer += counters_json(tracks[at]);
        }
        answer += "],\"merged\":{\"merged\":" + std::to_string(merged.merged);
        answer += ",\"plays\":" + std::to_string(merged.plays);
        answer += ",\"skips\":" + std::to_string(merged.skips);
        answer += ",\"ratings\":" + std::to_string(merged.ratings) + "}}";
        std::cout << answer << '\n';
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc >= 2 && std::string_view(argv[1]) == "--probe") {
        probe();
        return 0;
    }
    try {
        parse_checks();
        merge_checks();
        file_checks();
        std::cout << "Validated Play Counts: entries, short records, refusals and the merge rules\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
