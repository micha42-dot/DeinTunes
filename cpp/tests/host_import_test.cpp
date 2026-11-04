// SPDX-License-Identifier: MIT
// End-to-end check of the first PC index writer: scan, tags, upsert, snapshot.
#include "host_index.hpp"
#include "host_index_writer.hpp"
#include <QCoreApplication>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>

using namespace deintunes::desktop::qt;
using deintunes::desktop::MediaCategory;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-import-" + std::to_string(device()) + std::to_string(device()));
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
Bytes id3_frame(const std::string& id, const Bytes& payload) {
    Bytes out(id.begin(), id.end());
    const auto size = syncsafe(payload.size());
    out.insert(out.end(), size.begin(), size.end());
    out.push_back(0); out.push_back(0);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
Bytes text_frame(const std::string& id, const std::string& value) {
    Bytes payload{3}; // UTF-8
    payload.insert(payload.end(), value.begin(), value.end());
    return id3_frame(id, payload);
}
void write_mp3(const std::filesystem::path& file, const std::vector<Bytes>& frames) {
    Bytes tag;
    for (const auto& frame : frames) tag.insert(tag.end(), frame.begin(), frame.end());
    Bytes header{'I', 'D', '3', 4, 0, 0};
    const auto size = syncsafe(tag.size());
    header.insert(header.end(), size.begin(), size.end());
    header.insert(header.end(), tag.begin(), tag.end());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test MP3");
    out.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));
    const std::size_t length = 144 * 128000 / 44100;
    Bytes audio(length, 0);
    audio[0] = 0xff; audio[1] = 0xfb; audio[2] = 0x90; audio[3] = 0x00;
    for (std::size_t i = 0; i < 120; ++i)
        out.write(reinterpret_cast<const char*>(audio.data()), static_cast<std::streamsize>(audio.size()));
}

void checks() {
    Temporary temp;
    const auto music = temp.path / "music";
    std::filesystem::create_directories(music / "cd1");
    write_mp3(music / "cd1" / "Song.mp3",
        {text_frame("TIT2", "Song"), text_frame("TPE1", "Band"), text_frame("TALB", "Record"),
         text_frame("TRCK", "3/9"), text_frame("TYER", "2024")});
    write_mp3(music / "Episode.mp3", {text_frame("TIT2", "Folge 1"), id3_frame("PCST", {})});
    { std::ofstream(music / "notes.txt") << "ignored"; }
    const auto index = temp.path / "media-index.sqlite3";

    const auto first = import_media_folder(index, music, true);
    require(first.candidates == 2, "The importer counted non-audio files");
    require(first.tracks_written == 2 && first.skipped == 0, "The importer did not write both tracks");
    require(first.configuration.size() == 64, "The collection key is not a SHA-256 hex digest");

    const auto snapshot = read_host_index(index, first.configuration);
    require(snapshot->host_index && snapshot->tracks.size() == 2, "The written index does not read back");
    std::size_t podcasts = 0, songs = 0;
    for (const auto& row : snapshot->tracks) {
        if (row.category == MediaCategory::podcasts) ++podcasts;
        if (row.category == MediaCategory::music) ++songs;
    }
    require(podcasts == 1 && songs == 1, "Media categories were not preserved");
    bool tagged = false;
    for (const auto& row : snapshot->tracks) {
        if (!row.title || *row.title != "Song") continue;
        tagged = true;
        require(row.artist && *row.artist == "Band", "Artist was lost");
        require(row.album && *row.album == "Record", "Album was lost");
        require(row.duration_ms && *row.duration_ms > 0, "Duration was not measured");
    }
    require(tagged, "Tag titles were not stored");

    // The second run updates in place instead of duplicating rows.
    const auto second = import_media_folder(index, music, true);
    require(second.configuration == first.configuration, "The collection key changed between runs");
    require(read_host_index(index, first.configuration)->tracks.size() == 2, "A second import duplicated rows");

    // Cancellation happens before the index is created and leaves nothing behind.
    const auto other = temp.path / "other.sqlite3";
    std::stop_source stop;
    stop.request_stop();
    bool cancelled = false;
    try {
        (void)import_media_folder(other, music, true, stop.get_token());
    } catch (const std::exception&) {
        cancelled = true;
    }
    require(cancelled, "A cancelled import was accepted");
    require(!std::filesystem::exists(other), "A cancelled import created the index");
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    // Reference parity harness: --import <index> <folder>.
    if (argc >= 4 && QByteArray(argv[1]) == "--import") {
        const auto from_argument = [](const char* value) {
#ifdef _WIN32
            return std::filesystem::path(QString::fromLocal8Bit(value).toStdWString());
#else
            return std::filesystem::path(QString::fromLocal8Bit(value).toUtf8().constData());
#endif
        };
        try {
            const auto result = import_media_folder(from_argument(argv[2]), from_argument(argv[3]), true);
            std::cout << "{\"ok\":true,\"configuration\":\"" << result.configuration
                      << "\",\"candidates\":" << result.candidates
                      << ",\"tracks_written\":" << result.tracks_written
                      << ",\"skipped\":" << result.skipped << "}\n";
            return 0;
        } catch (const std::exception& error) {
            std::cout << "{\"ok\":false}\n";
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
    try {
        checks();
        std::cout << "Validated PC index import: folder scan, tags, categories, upsert and cancellation\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
