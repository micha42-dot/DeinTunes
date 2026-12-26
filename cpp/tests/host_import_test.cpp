// SPDX-License-Identifier: MIT
// End-to-end check of the first PC index writer: scan, tags, upsert, snapshot.
#include "host_index.hpp"
#include "host_index_fixture.hpp"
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
void write_mp4_video(const std::filesystem::path& file) {
    // ftyp + moov/mvhd only: the probe stores the movie duration and the tag
    // reader finds no ilst, which is a legitimate video file.
    const auto be32 = [](std::uint32_t value) {
        return Bytes{static_cast<std::uint8_t>(value >> 24), static_cast<std::uint8_t>(value >> 16),
                     static_cast<std::uint8_t>(value >> 8), static_cast<std::uint8_t>(value)};
    };
    const auto box = [](const std::string& type, const Bytes& payload) {
        const auto size = static_cast<std::uint32_t>(payload.size() + 8);
        Bytes out{static_cast<std::uint8_t>(size >> 24), static_cast<std::uint8_t>(size >> 16),
                  static_cast<std::uint8_t>(size >> 8), static_cast<std::uint8_t>(size)};
        out.insert(out.end(), type.begin(), type.end());
        out.insert(out.end(), payload.begin(), payload.end());
        return out;
    };
    Bytes mvhd(12, 0); // version/flags, creation, modification
    const auto timescale = be32(1000);
    const auto duration = be32(5000);
    mvhd.insert(mvhd.end(), timescale.begin(), timescale.end());
    mvhd.insert(mvhd.end(), duration.begin(), duration.end());
    Bytes ftyp{'M', '4', 'V', ' ', 0, 0, 0, 0, 'M', '4', 'V', ' ', 'i', 's', 'o', 'm'};
    auto moov = box("moov", box("mvhd", mvhd));
    auto prefix = box("ftyp", ftyp);
    prefix.insert(prefix.end(), moov.begin(), moov.end());
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test video");
    out.write(reinterpret_cast<const char*>(prefix.data()), static_cast<std::streamsize>(prefix.size()));
}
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
    write_mp4_video(music / "Movie.m4v");
    { std::ofstream(music / "notes.txt") << "ignored"; }
    const auto index = temp.path / "media-index.sqlite3";

    const auto first = import_media_folder(index, music, true, {}, {"music", "video"});
    require(first.candidates == 3, "The importer counted non-media files");
    require(first.tracks_written == 3 && first.skipped == 0, "The importer did not write every track");
    require(first.configuration.size() == 64, "The collection key is not a SHA-256 hex digest");

    const auto snapshot = read_host_index(index, first.configuration);
    require(snapshot->host_index && snapshot->tracks.size() == 3, "The written index does not read back");
    std::size_t podcasts = 0, songs = 0, movies = 0;
    for (const auto& row : snapshot->tracks) {
        if (row.category == MediaCategory::podcasts) ++podcasts;
        if (row.category == MediaCategory::music) ++songs;
        if (row.category == MediaCategory::movies) {
            ++movies;
            require(row.title && *row.title == "Movie", "The video title did not fall back to the filename");
            require(row.duration_ms && *row.duration_ms == 5000, "The movie duration was not read");
        }
    }
    require(podcasts == 1 && songs == 1 && movies == 1, "Media categories were not preserved");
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
    const auto second = import_media_folder(index, music, true, {}, {"music", "video"});
    require(second.configuration == first.configuration, "The collection key changed between runs");
    require(read_host_index(index, first.configuration)->tracks.size() == 3, "A second import duplicated rows");

    // ── explicit files join the collection of their own folder ──
    const auto singles = temp.path / "single.sqlite3";
    const auto picked = import_media_files(singles, {music / "Episode.mp3"},
                                           {}, {"music", "video"});
    require(picked.candidates == 1 && picked.tracks_written == 1,
            "The file import did not write the picked file");
    require(picked.configuration == configuration_key(music, false, {"music", "video"}),
            "The file import used another collection than a folder import would");
    require(read_host_index(singles, picked.configuration)->tracks.size() == 1,
            "The file import is not readable");

    // A second selection extends that collection instead of replacing it.
    const auto more = import_media_files(singles, {music / "Movie.m4v"}, {},
                                         {"music", "video"});
    require(more.configuration == picked.configuration, "The second selection changed the key");
    require(read_host_index(singles, more.configuration)->tracks.size() == 2,
            "The second selection replaced the collection instead of extending it");

    // A file from another folder lands in that folder's own collection.
    const auto collected = import_media_files(
        singles, {music / "Episode.mp3", music / "cd1" / "Song.mp3"}, {}, {"music", "video"});
    require(collected.candidates == 2 && collected.tracks_written == 2,
            "The mixed selection did not import both files");
    require(collected.configuration == configuration_key(music, false, {"music", "video"}),
            "A mixed selection did not name its first collection");
    require(read_host_index(singles, configuration_key(music / "cd1", false, {"music", "video"}))
                ->tracks.size() == 1,
            "The file from the second folder did not join its own collection");

    // A selection without media is refused instead of writing an empty collection.
    bool refused_selection = false;
    try {
        (void)import_media_files(singles, {music / "notes.txt"}, {}, {"music", "video"});
    } catch (const std::exception&) {
        refused_selection = true;
    }
    require(refused_selection, "A selection without media files was accepted");

    // Cancellation happens before the index is created and leaves nothing behind.
    const auto other = temp.path / "other.sqlite3";
    std::stop_source stop;
    stop.request_stop();
    bool cancelled = false;
    try {
        (void)import_media_folder(other, music, true, stop.get_token(), {"music", "video"});
    } catch (const std::exception&) {
        cancelled = true;
    }
    require(cancelled, "A cancelled import was accepted");
    require(!std::filesystem::exists(other), "A cancelled import created the index");

    // Both import paths refresh tags in the same row used by iTunes reimport.
    // Only the original key tells it that this song already has a new location.
    {
        const auto relocated = temp.path / "relocated.sqlite3";
        const auto folder = music / "cd1";
        const auto file = folder / "Song.mp3";
        import_media_files(relocated, {file});
        host_fixture::Connection connection(QFileInfo(relocated).filePath());
        QSqlQuery query(connection.database);
        host_fixture::sql(query, "UPDATE tracks SET metadata=json_set(metadata,'$.itunes_original_key','old-key')");
        for (const bool folder_scan : {false, true}) {
            host_fixture::sql(query, "UPDATE tracks SET metadata=json_set(metadata,'$.title','stale')");
            if (folder_scan) import_media_folder(relocated, folder);
            else import_media_files(relocated, {file});
            host_fixture::sql(query, "SELECT json_extract(metadata,'$.itunes_original_key'),"
                                     "json_extract(metadata,'$.title') FROM tracks");
            require(query.next() && query.value(0).toString() == "old-key" &&
                    query.value(1).toString() == "Song" && !query.next(),
                    "Refreshing file tags lost the confirmed iTunes location or duplicated the song");
        }
    }

    // Both imports must distinguish media read failures from index write failures.
    const auto fresh = music / "A-new.mp3";
    write_mp3(fresh, {text_frame("TIT2", "New track")});
    for (bool folder_scan : {true, false}) {
        const auto& target = folder_scan ? index : singles;
        host_fixture::Connection connection(QFileInfo(target).filePath());
        QSqlQuery query(connection.database);
        host_fixture::sql(query, "CREATE TRIGGER reject_episode BEFORE INSERT ON tracks "
                                 "WHEN NEW.path LIKE '%Episode.mp3' "
                                 "BEGIN SELECT RAISE(ABORT, 'fixture write failure'); END");
        bool reported = false;
        try {
            if (folder_scan) import_media_folder(target, music, true, {}, {"music", "video"});
            else import_media_files(target, {fresh, music / "Episode.mp3"}, {}, {"music", "video"});
        } catch (const std::runtime_error& error) {
            reported = std::string(error.what()).find("fixture write failure") != std::string::npos;
        }
        require(reported, "The import silently skipped a database write failure");
        host_fixture::sql(query, "SELECT COUNT(*) FROM tracks WHERE path LIKE '%A-new.mp3'");
        require(query.next() && query.value(0).toInt() == 0, "A partial import was committed");
    }

    // One file selection can span multiple collections. A failed write to
    // the second folder must roll back both the first track and its snapshot.
    {
        const auto rejected = music / "cd1" / "Episode.mp3";
        std::filesystem::copy_file(music / "Episode.mp3", rejected);
        bool reported = false;
        try {
            import_media_files(singles, {fresh, rejected}, {}, {"music", "video"});
        } catch (const std::runtime_error& error) {
            reported = std::string(error.what()).find("fixture write failure") != std::string::npos;
        }
        require(reported, "The second collection did not report its write error");
        host_fixture::Connection db(QFileInfo(singles).filePath());
        QSqlQuery query(db.database);
        host_fixture::sql(query, "SELECT COUNT(*) FROM tracks WHERE path LIKE '%A-new.mp3'");
        require(query.next() && query.value(0).toInt() == 0, "A failed multi-folder import left a partial track");
        host_fixture::sql(query, "SELECT COUNT(*) FROM snapshots WHERE paths LIKE '%A-new.mp3%'");
        require(query.next() && query.value(0).toInt() == 0, "A failed multi-folder import left a partial snapshot");
    }

    // ── maintenance: flags, play counter, invalidation and removal ──
    const auto song = music / "cd1" / "Song.mp3";
    const std::vector<std::filesystem::path> one{song};
    set_index_checked(index, one, false);
    record_index_play(index, song);
    invalidate_index_entries(index, one);
    require(read_host_index(index, first.configuration)->tracks.size() == 3,
            "Maintenance changed the readable collection");
    require(remove_index_entries(index, one) == 1, "The maintenance removal did not remove the row");
    require(remove_index_entries(index, one) == 0, "A missing row was reported as removed");
    require(read_host_index(index, first.configuration)->tracks.size() == 2,
            "The removed row is still readable");
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    // Reference parity harness: --import <index> <folder>, optionally with video.
    const auto import_mode = argc >= 4 ? QByteArray(argv[1]) : QByteArray();
    if (import_mode == "--import" || import_mode == "--import-video") {
        const auto from_argument = [](const char* value) {
#ifdef _WIN32
            return std::filesystem::path(QString::fromLocal8Bit(value).toStdWString());
#else
            return std::filesystem::path(QString::fromLocal8Bit(value).toUtf8().constData());
#endif
        };
        try {
            const std::vector<std::string> types =
                import_mode == "--import-video" ? std::vector<std::string>{"music", "video"}
                                                : std::vector<std::string>{"music"};
            const auto result =
                import_media_folder(from_argument(argv[2]), from_argument(argv[3]), true, {}, types);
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
    // Reference parity harness: index maintenance modes.
    if (argc >= 4 && QByteArray(argv[1]).startsWith("--maintain-")) {
        const auto from_argument = [](const char* value) {
#ifdef _WIN32
            return std::filesystem::path(QString::fromLocal8Bit(value).toStdWString());
#else
            return std::filesystem::path(QString::fromLocal8Bit(value).toUtf8().constData());
#endif
        };
        const auto mode = QByteArray(argv[1]);
        try {
            const auto index = from_argument(argv[2]);
            if (mode == "--maintain-play") {
                record_index_play(index, from_argument(argv[3]));
                std::cout << "{\"ok\":true}\n";
                return 0;
            }
            std::vector<std::filesystem::path> paths;
            int first = 3;
            if (mode == "--maintain-check") {
                // --maintain-check <index> <0|1> <path...>
                first = 4;
            }
            for (int at = first; at < argc; ++at) paths.push_back(from_argument(argv[at]));
            if (mode == "--maintain-check") set_index_checked(index, paths, QByteArray(argv[3]) == "1");
            else if (mode == "--maintain-invalidate") invalidate_index_entries(index, paths);
            else {
                const auto removed = remove_index_entries(index, paths);
                std::cout << "{\"ok\":true,\"removed\":" << removed << "}\n";
                return 0;
            }
            std::cout << "{\"ok\":true}\n";
            return 0;
        } catch (const std::exception& error) {
            std::cout << "{\"ok\":false}\n";
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
    try {
        checks();
        std::cout << "Validated PC index import: folder scan, explicit file collections, tags, "
                     "categories, upsert, merge and cancellation\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
