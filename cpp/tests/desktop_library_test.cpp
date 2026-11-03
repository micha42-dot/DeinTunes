// SPDX-License-Identifier: MIT
#include "deintunes/desktop/library.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <random>

using namespace deintunes::ipod;
using namespace deintunes::desktop;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) {
    try { operation(); } catch (const std::exception&) { return; } throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes header(const char* tag, std::size_t size) {
    Bytes result(size); std::copy_n(tag, 4, result.begin()); put(result, 4, static_cast<std::uint32_t>(size)); return result;
}
Bytes database() {
    auto result = header("mhbd", 244); put(result, 12, 1); put(result, 16, 79); put(result, 20, 1);
    auto dataset = header("mhsd", 16); put(dataset, 12, 1);
    auto list = header("mhlt", 12); put(list, 8, 3);
    for (std::uint32_t id = 1; id <= 3; ++id) {
        RecordDocument track; track.header = header("mhit", 212);
        put(track.header, 16, id); put(track.header, 40, id == 1 ? 60000 : 120000); put(track.header, 208, id == 2 ? 4 : 1);
        put(track.header, 112, id); put(track.header, 116, 0xfedcba98U);
        const auto title = write_mhod_text(1, id == 1 ? "Stra\xc3\x9f" "e" : id == 2 ? "Podcast" : "ALPHA");
        track.metadata.push_back(title); track.metadata.push_back(write_mhod_text(4, "Artist"));
        const auto bytes = write_record(track); list.insert(list.end(), bytes.begin(), bytes.end());
    }
    dataset.insert(dataset.end(), list.begin(), list.end()); put(dataset, 8, static_cast<std::uint32_t>(dataset.size()));
    result.insert(result.end(), dataset.begin(), dataset.end()); put(result, 8, static_cast<std::uint32_t>(result.size())); return result;
}
struct TempFiles {
    std::filesystem::path directory;
    std::vector<std::filesystem::path> files;
    TempFiles() {
        std::random_device random;
        for (int i = 0; i < 16; ++i) {
            const auto candidate = std::filesystem::temp_directory_path() / ("deintunes-desktop-" + std::to_string(random()));
            if (std::filesystem::create_directory(candidate)) { directory = candidate; return; }
        }
        throw std::runtime_error("Cannot create private desktop test directory");
    }
    std::filesystem::path write(const std::filesystem::path& name, const Bytes& bytes) {
        const auto path = directory / name; files.push_back(path);
        std::ofstream out(path, std::ios::binary); out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out) throw std::runtime_error("Cannot write desktop test database");
        return path;
    }
    ~TempFiles() {
        std::error_code error;
        // Only exact files created by this fixture, then its empty directory.
        for (const auto& file : files) std::filesystem::remove(file, error);
        std::filesystem::remove(directory, error);
    }
};
LibraryLoadNotice terminal(LibraryReader& reader, std::uint64_t ticket) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
        if (auto notice = reader.wait_notice(std::chrono::milliseconds(50))) {
            require(notice->ticket == ticket, "Stale library notice delivered");
            if (notice->stage == LibraryLoadStage::ready || notice->stage == LibraryLoadStage::failed || notice->stage == LibraryLoadStage::cancelled) return *notice;
        }
    }
    throw std::runtime_error("Desktop worker did not complete");
}
void checks() {
    const auto source = database(), before = source;
    const auto snapshot = read_library(source);
    require(snapshot->tracks.size() == 3 && snapshot->database->bytes().size() == source.size(), "Desktop projection incomplete");
    require(snapshot->tracks[1].category == MediaCategory::podcasts && !snapshot->tracks[0].album, "Category or missing field invented");
    require(snapshot->tracks[0].persistent_id == 0xfedcba9800000001ULL, "Desktop persistent ID lost precision");
    LibraryQuery query; query.search = "STRASSE";
    require(query_library(*snapshot, query).rows == std::vector<std::size_t>{0}, "Unicode desktop search wrong");
    query.search.clear(); query.sort = TrackSort::title;
    require(query_library(*snapshot, query).rows == std::vector<std::size_t>{2,1,0}, "Title ordering wrong");
    query.sort = TrackSort::duration; query.ascending = false;
    require(query_library(*snapshot, query).rows == std::vector<std::size_t>{1,2,0}, "Stable numeric ordering wrong");
    query.category = MediaCategory::music; query.offset = 1; query.limit = 1;
    const auto page = query_library(*snapshot, query);
    require(page.total_matches == 2 && page.rows == std::vector<std::size_t>{0}, "Paged category query wrong");
    query.offset = 999999; require(query_library(*snapshot, query).rows.empty(), "Offset outside results not empty");
    query.limit = 1001; rejects([&] { query_library(*snapshot, query); }, "Unbounded desktop page accepted");
    query.limit = 20; query.sort = static_cast<TrackSort>(-1); rejects([&] { query_library(*snapshot, query); }, "Invalid sort accepted");
    query.sort = TrackSort::title; query.category = static_cast<MediaCategory>(-1); rejects([&] { query_library(*snapshot, query); }, "Invalid category accepted");
    rejects([&] { read_library(source, {source.size() - 1, 100}); }, "Desktop byte limit ignored");
    rejects([&] { read_library(source, {source.size(), 2}); }, "Desktop track limit ignored");
    const auto compressed = encode_itunescdb(source);
    require(read_library(compressed)->source_was_compressed && source == before, "Desktop CDB normalization failed");
    std::stop_source stop; stop.request_stop();
    for (const int operation : {0,1,2,3}) {
        try {
            if (operation == 0) read_library(source, {}, stop.get_token());
            else if (operation == 1) query_library(*snapshot, {}, stop.get_token());
            else if (operation == 2) index_database(source, stop.get_token());
            else read_database(source, stop.get_token());
            throw std::runtime_error("Library/parser cancellation ignored");
        } catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong library cancellation status"); }
    }
    TempFiles temporary;
    const auto file = temporary.write(std::filesystem::path(u8"Mediathek-🎧.db"), source);
    const auto cdb = temporary.write("iTunesCDB", compressed);
    const auto bad = temporary.write("bad.db", {1,2,3});
    LibraryReader reader;
    require(!reader.take_notice(), "Reader fabricated initial state");
    auto ready = terminal(reader, reader.open(file));
    require(ready.stage == LibraryLoadStage::ready && ready.snapshot && ready.path == file && ready.snapshot->source_path == file, "Worker file open failed");
    const auto retained = ready.snapshot;
    ready = terminal(reader, reader.open(cdb));
    require(ready.snapshot && ready.snapshot->source_was_compressed, "Worker did not read compressed database");
    for (int n = 0; n < 40; ++n) { reader.open(bad); reader.open(file); }
    ready = terminal(reader, reader.open(file)); require(ready.snapshot && ready.stage == LibraryLoadStage::ready, "Latest request did not win");
    auto failed = terminal(reader, reader.open(bad)); require(failed.stage == LibraryLoadStage::failed && !failed.snapshot, "Bad database became empty success");
    failed = terminal(reader, reader.open(temporary.directory)); require(failed.error_code == DatabaseErrorCode::io, "Directory source accepted");
    failed = terminal(reader, reader.open(file, {1, 10})); require(failed.error_code == DatabaseErrorCode::too_large, "Worker file limit ignored");
    const auto cancelled_ticket = reader.open(file); reader.cancel();
    const auto cancelled_notice = terminal(reader, cancelled_ticket);
    require(cancelled_notice.stage == LibraryLoadStage::cancelled && cancelled_notice.path == file, "Cancel lost source identity");
    require(!reader.wait_notice(std::chrono::milliseconds(30)), "Cancelled request published again");
    std::filesystem::remove(file); // cached queries must not reopen their source
    query = {}; query.search = "strasse";
    ready = terminal(reader, reader.query(retained, query));
    require(ready.stage == LibraryLoadStage::ready && ready.snapshot == retained && ready.page && ready.page->rows == std::vector<std::size_t>{0}, "Worker query reloaded or changed snapshot");
    require(query_library(*retained, {}).total_matches == 3, "Failure invalidated retained snapshot");
    auto playlist_snapshot = std::make_shared<LibrarySnapshot>(*retained);
    playlist_snapshot->playlists.push_back({777, "Manual", {3,1,3}, false, false});
    LibraryFilter filter; filter.playlist_id = 777;
    require(select_library(*playlist_snapshot, filter) == std::vector<std::size_t>{2,0,2}, "Playlist selection discarded order or duplicates");
    ready = terminal(reader, reader.select(playlist_snapshot, filter));
    require(ready.selection && *ready.selection == std::vector<std::size_t>{2,0,2}, "Worker full selection failed");
    filter.playlist_id = 999; rejects([&] { select_library(*playlist_snapshot, filter); }, "Unknown playlist became empty success");
    rejects([&] { reader.query({}, {}); }, "Query accepted no source snapshot");
    { LibraryReader closing; closing.open(cdb); } // joins without dangling callbacks
}
}
int main() {
    try { checks(); std::cout << "Validated desktop snapshots, queries, CDB, background load, latest requests, cancellation and shutdown\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
