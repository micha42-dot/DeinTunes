// SPDX-License-Identifier: MIT
// Photo Database reader (reference: sync/photos.py record layouts).
#include "deintunes/ipod/photo_database.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) bytes[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes join(const std::vector<Bytes>& parts) {
    Bytes out;
    for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
    return out;
}
Bytes record(const char* type, std::size_t header_len, const Bytes& children) {
    Bytes out(header_len, 0);
    for (std::size_t i = 0; i < 4; ++i) out[i] = static_cast<std::uint8_t>(type[i]);
    put(out, 4, header_len);
    put(out, 8, header_len + children.size());
    out.insert(out.end(), children.begin(), children.end());
    return out;
}
// mhli/mhla carry a child count at +8 instead of a total length.
Bytes list_record(const char* type, const std::vector<Bytes>& items) {
    Bytes out(16, 0);
    for (std::size_t i = 0; i < 4; ++i) out[i] = static_cast<std::uint8_t>(type[i]);
    put(out, 4, 16);
    put(out, 8, items.size());
    const auto body = join(items);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}
Bytes mhod_title(const std::string& value) {
    // The Photo-DB MHOD body carries the payload at +12 (photos.py:897-904).
    Bytes body(12, 0);
    put(body, 0, value.size());
    body[4] = 1;
    body.insert(body.end(), value.begin(), value.end());
    auto out = record("mhod", 24, body);
    put(out, 12, 1, 2);
    return out;
}
Bytes photo_item(std::uint32_t image_id, std::uint32_t original_size) {
    auto out = record("mhii", 52, {});
    put(out, 16, image_id);
    put(out, 48, original_size);
    return out;
}
Bytes album_item(std::uint32_t album_id, std::uint8_t album_type, const std::string& name,
                 const std::vector<std::uint32_t>& members) {
    std::vector<Bytes> children{mhod_title(name)};
    for (const auto member : members) {
        auto mhia = record("mhia", 20, {});
        put(mhia, 16, member);
        children.push_back(mhia);
    }
    auto album = record("mhba", 32, join(children));
    put(album, 20, album_id);
    album[30] = album_type;
    return album;
}

Bytes fixture_database() {
    std::vector<Bytes> datasets;
    auto photos = record("mhsd", 16, list_record("mhli", {photo_item(1, 4096), photo_item(2, 8192)}));
    put(photos, 12, 1);
    auto albums = record("mhsd", 16, list_record("mhla", {album_item(7, 2, "Urlaub", {1, 2})}));
    put(albums, 12, 2);
    auto formats = record("mhsd", 16, list_record("mhlf", {}));
    put(formats, 12, 3);
    datasets.push_back(photos);
    datasets.push_back(albums);
    datasets.push_back(formats);
    const auto body = join(datasets);
    Bytes out(132, 0);
    for (std::size_t i = 0; i < 4; ++i) out[i] = static_cast<std::uint8_t>("mhfd"[i]);
    put(out, 4, 132);
    put(out, 8, 132 + body.size());
    out.insert(out.end(), body.begin(), body.end());
    return out;
}
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-photos-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
std::filesystem::path make_device(const std::filesystem::path& base, const Bytes& database) {
    const auto root = base / "ipod";
    std::filesystem::create_directories(root / "Photos");
    std::ofstream out(root / "Photos" / "Photo Database", std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot write the photo fixture");
    out.write(reinterpret_cast<const char*>(database.data()), static_cast<std::streamsize>(database.size()));
    return root;
}
void checks() {
    Temporary temp;
    {
        const auto summary = read_photo_database(make_device(temp.path / "ok", fixture_database()));
        require(summary.present && summary.valid, "A valid Photo Database was rejected");
        require(summary.photos.size() == 2 && summary.photos[0].image_id == 1 &&
                    summary.photos[1].original_size == 8192, "The photo items were misread");
        require(summary.albums.size() == 1 && summary.albums[0].album_id == 7 &&
                    summary.albums[0].album_type == 2, "The album record was misread");
        require(summary.albums[0].name == "Urlaub", "The album title was misread");
        require(summary.albums[0].members == std::vector<std::uint32_t>({1, 2}),
                "The album members were misread");
        require(summary.errors.empty(), "A valid database reported errors");
    }
    {
        const auto root = temp.path / "empty";
        std::filesystem::create_directories(root);
        const auto summary = read_photo_database(root);
        require(!summary.present && !summary.valid && summary.errors.empty(),
                "A missing Photo Database was reported as broken");
    }
    {
        auto foreign = fixture_database();
        foreign[0] = 'x';
        const auto bad = read_photo_database(make_device(temp.path / "magic", foreign));
        require(bad.present && !bad.valid && !bad.errors.empty(), "A foreign magic was accepted");
        auto truncated = fixture_database();
        put(truncated, 8, truncated.size() + 4096);
        require(!read_photo_database(make_device(temp.path / "size", truncated)).valid,
                "Broken size fields were accepted");
        auto unknown = fixture_database();
        put(unknown, 132 + 12, 9);
        require(!read_photo_database(make_device(temp.path / "type", unknown)).valid,
                "An unsupported dataset type was accepted");
    }
    // ── Writer: records the reference serializer produces for the same data. ──
    {
        std::vector<PhotoRecord> photos(2);
        photos[0].image_id = 100;
        photos[0].original_size = 65536;
        photos[0].full_res_size = 131072;
        photos[0].created_at = 1700000000;
        photos[0].digitized_at = 1700000100;
        photos[0].display_name = "Urlaub 2024/IMG_0001.JPG";
        PhotoThumbRecord small;
        small.format_id = 1055;
        small.size = 4096;
        small.width = 100;
        small.height = 80;
        PhotoThumbRecord large;
        large.format_id = 1066;
        large.offset = 4096;
        large.size = 8192;
        large.width = 240;
        large.height = 192;
        large.hpad = 15;
        large.vpad = 24;
        photos[0].thumbs = {large, small}; // written in ascending format order
        photos[1].image_id = 101;
        photos[1].original_size = 2048;
        std::vector<PhotoAlbumRecord> albums(2);
        albums[0].album_id = 100;
        albums[0].name = "Photo Library";
        albums[0].album_type = 1;
        albums[0].members = {100, 101};
        albums[1].album_id = 101;
        albums[1].name = "Urlaub";
        albums[1].members = {100};
        albums[1].slide_duration = 3000;
        albums[1].song_id = 0x0102030405060708ULL;
        const std::vector<std::pair<std::int32_t, std::uint32_t>> formats{{1066, 8192}, {1055, 4096}};
        const auto written = build_photo_database(photos, albums, formats, 102, 6);
        require(written.size() > 132 && std::string(written.begin(), written.begin() + 4) == "mhfd",
                "The written database has no mhfd header");
        require(written[4] == 132 && written[8] == (written.size() & 0xFF), "The mhfd sizes are wrong");
        const auto field = [&written](std::size_t at) {
            return static_cast<std::uint32_t>(written[at]) | (static_cast<std::uint32_t>(written[at + 1]) << 8) |
                   (static_cast<std::uint32_t>(written[at + 2]) << 16) |
                   (static_cast<std::uint32_t>(written[at + 3]) << 24);
        };
        require(field(16) == 6 && field(20) == 3 && field(28) == 102 && field(48) == 2,
                "The mhfd header fields differ from the reference writer");
        const auto summary = read_photo_database(make_device(temp.path / "written", written));
        require(summary.present && summary.valid, "The written database does not read back");
        require(summary.photos.size() == 2 && summary.photos[0].image_id == 100 &&
                    summary.photos[0].original_size == 65536 && summary.photos[1].image_id == 101,
                "The written photo items are wrong");
        require(summary.albums.size() == 2 && summary.albums[0].album_type == 1 &&
                    summary.albums[0].members == std::vector<std::uint32_t>({100, 101}),
                "The written master album is wrong");
        require(summary.albums[1].name == "Urlaub" && summary.albums[1].members == std::vector<std::uint32_t>({100}),
                "The written album is wrong");
        require(photo_db_path_string("Thumbs/F1055_1.ithmb") == ":Thumbs:F1055_1.ithmb",
                "The stored path form differs from the reference");
        require(photo_db_path_string("Full Resolution/iOpenPod/a.jpg") ==
                    ":Full Resolution:iOpenPod:a.jpg",
                "The stored full-resolution path form differs from the reference");
        require(photo_full_res_path(photos[0]) == "Full Resolution/iOpenPod/IMG_0001_00100.jpg",
                "The derived full-resolution path differs from the reference");
        require(photo_full_res_path(photos[1]) == "Full Resolution/iOpenPod/photo00101_00101.jpg",
                "The fallback full-resolution path differs from the reference");
        PhotoRecord awkward;
        awkward.image_id = 7;
        awkward.display_name = "Haus am See (2024)!.jpg";
        require(photo_full_res_path(awkward) == "Full Resolution/iOpenPod/Haus_am_See_2024_00007.jpg",
                "The basename rules differ from _sanitize_photo_basename");
    }
    // ── Album edits on the model (photoBrowser.py:1836-1892). ──
    {
        PhotoDatabaseModel model;
        model.photos.resize(2);
        model.photos[0].image_id = 100;
        model.photos[1].image_id = 101;
        PhotoAlbumRecord master;
        master.album_id = 100;
        master.name = "Photo Library";
        master.album_type = 1;
        master.members = {100, 101};
        model.albums.push_back(master);
        require(available_album_targets(model, 100).empty(), "The master album is offered as a target");
        require(!create_photo_album(model, "   "), "An empty album name was accepted");
        require(!create_photo_album(model, "Photo Library"), "The master album name was reused");
        require(create_photo_album(model, "  Urlaub  "), "A new album was rejected");
        require(model.albums.size() == 2 && model.albums[1].album_id == 101 &&
                    model.albums[1].name == "Urlaub" && model.albums[1].album_type == 2,
                "The new album does not follow the reference");
        require(!create_photo_album(model, "Urlaub"), "A duplicate album name was accepted");
        require(available_album_targets(model, 100) == std::vector<std::string>{"Urlaub"},
                "The available targets are wrong");
        require(add_photo_to_album(model, 100, "Urlaub"), "Adding the photo failed");
        require(add_photo_to_album(model, 100, "Urlaub"), "Adding twice reported a failure");
        require(model.albums[1].members == std::vector<std::uint32_t>({100}),
                "The member was added twice");
        require(available_album_targets(model, 100).empty(), "A member is offered again");
        require(!add_photo_to_album(model, 999, "Urlaub"), "An unknown photo was added");
        require(remove_photo_from_album(model, 100, "Urlaub"), "Removing the membership failed");
        require(model.albums[1].members.empty() && model.photos.size() == 2,
                "Removing the membership touched the photo");
        require(!remove_photo_from_album(model, 100, "Urlaub"), "A missing membership reported success");
    }
    // ── Deleting a photo drops the record and every membership. ──
    {
        PhotoDatabaseModel model;
        PhotoRecord keep, gone;
        gone.image_id = 200;
        keep.image_id = 201;
        model.photos = {gone, keep};
        PhotoAlbumRecord master;
        master.album_id = 100;
        master.name = "Photo Library";
        master.album_type = 1;
        master.members = {200, 201};
        PhotoAlbumRecord trip;
        trip.album_id = 101;
        trip.name = "Urlaub";
        trip.album_type = 2;
        trip.members = {200, 201};
        model.albums = {master, trip};
        require(!remove_photo(model, 999), "An unknown photo was deleted");
        require(remove_photo(model, 200), "Deleting a photo failed");
        require(model.photos.size() == 1 && model.photos[0].image_id == 201,
                "Deleting a photo left the wrong records");
        require(model.albums[0].members == std::vector<std::uint32_t>({201}) &&
                    model.albums[1].members == std::vector<std::uint32_t>({201}),
                "Deleting a photo left its album memberships");
        require(!remove_photo(model, 200), "Deleting twice reported success");
        // The edited model still serializes, so the commit path can write it.
        require(!serialize_photo_model(model).empty(),
                "The model without the photo does not serialize");
    }

    // ── Adding a photo puts it into the master album only once. ──
    {
        PhotoDatabaseModel model;
        PhotoAlbumRecord master;
        master.album_id = 100;
        master.name = "Photo Library";
        master.album_type = 1;
        PhotoAlbumRecord trip;
        trip.album_id = 101;
        trip.name = "Urlaub";
        trip.album_type = 2;
        model.albums = {master, trip};
        PhotoRecord photo;
        photo.image_id = 300;
        require(add_photo(model, photo), "Adding a photo failed");
        require(model.photos.size() == 1 && model.albums[0].members == std::vector<std::uint32_t>({300}),
                "The new photo did not join the master album");
        require(model.albums[1].members.empty(),
                "The new photo was added to a normal album");
        require(!add_photo(model, photo), "A duplicate image id was accepted");
        require(model.photos.size() == 1, "The duplicate changed the database");
        PhotoRecord zero;
        require(!add_photo(model, zero), "An image id of zero was accepted");
    }

    // ── Writing: a commit keeps a backup and replaces the file. ──
    {
        Temporary temp;
        const auto root = temp.path / "write";
        std::filesystem::create_directories(root / "Photos");
        PhotoDatabaseModel model;
        PhotoRecord photo;
        photo.image_id = 100;
        photo.original_size = 4096;
        model.photos.push_back(photo);
        PhotoAlbumRecord album;
        album.album_id = 100;
        album.name = "Photo Library";
        album.album_type = 1;
        album.members = {100};
        model.albums.push_back(album);
        const auto first = commit_photo_model(root, model);
        require(first.bytes != 0 && first.backup.empty(),
                "The first commit wrote nothing or backed up an empty state");
        require(std::filesystem::file_size(root / "Photos" / "Photo Database") == first.bytes,
                "The committed file has the wrong size");
        const auto reread = read_photo_model(root);
        require(reread && reread->photos.size() == 1 && reread->albums.size() == 1,
                "The committed database does not read back");
        // A second commit backs up the previous state.
        model.albums.front().members.push_back(100);
        const auto second = commit_photo_model(root, model);
        require(!second.backup.empty() && std::filesystem::file_size(second.backup) == first.bytes,
                "The backup does not hold the previous file");
        require(!std::filesystem::exists(root / "Photos" / "Photo Database.deintunes-tmp"),
                "The temp file was left behind");
    }
}
} // namespace

std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> parts;
    std::string current;
    for (const char value : text) {
        if (value == separator) { parts.push_back(current); current.clear(); }
        else current.push_back(value);
    }
    parts.push_back(current);
    return parts;
}
std::uint64_t number(const std::string& text) {
    return text.empty() ? 0 : std::stoull(text);
}
// "--photo-db <spec> <out>": the parity harness builds the database from a
// key=value spec (photo|thumb|album|format lines) so the reference can produce
// the same bytes from the same numbers.
Bytes build_from_spec(const std::filesystem::path& spec, std::uint32_t& next_image_id,
                      std::uint32_t& unknown2) {
    std::vector<PhotoRecord> photos;
    std::vector<PhotoAlbumRecord> albums;
    std::vector<std::pair<std::int32_t, std::uint32_t>> formats;
    std::vector<std::pair<std::uint32_t, PhotoThumbRecord>> thumbs;
    std::ifstream input(spec);
    require(bool(input), "Cannot read the photo spec");
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        const auto equals = line.find('=');
        if (equals == std::string::npos) continue;
        const auto key = line.substr(0, equals);
        const auto value = line.substr(equals + 1);
        const auto fields = split(value, '|');
        if (key == "next_image_id") {
            next_image_id = static_cast<std::uint32_t>(number(value));
        } else if (key == "mhfd_unknown2") {
            unknown2 = static_cast<std::uint32_t>(number(value));
        } else if (key == "format" && fields.size() == 2) {
            formats.emplace_back(static_cast<std::int32_t>(number(fields[0])),
                                 static_cast<std::uint32_t>(number(fields[1])));
        } else if (key == "photo" && fields.size() == 7) {
            PhotoRecord photo;
            photo.image_id = static_cast<std::uint32_t>(number(fields[0]));
            photo.original_size = static_cast<std::uint32_t>(number(fields[1]));
            photo.full_res_size = static_cast<std::uint32_t>(number(fields[2]));
            photo.created_at = static_cast<std::uint32_t>(number(fields[3]));
            photo.digitized_at = static_cast<std::uint32_t>(number(fields[4]));
            photo.full_res_path = fields[5];
            photo.display_name = fields[6];
            photos.push_back(std::move(photo));
        } else if (key == "thumb" && fields.size() == 9) {
            PhotoThumbRecord thumb;
            thumb.format_id = static_cast<std::int32_t>(number(fields[1]));
            thumb.offset = static_cast<std::int32_t>(number(fields[2]));
            thumb.size = static_cast<std::uint32_t>(number(fields[3]));
            thumb.width = static_cast<std::uint16_t>(number(fields[4]));
            thumb.height = static_cast<std::uint16_t>(number(fields[5]));
            thumb.hpad = static_cast<std::int16_t>(number(fields[6]));
            thumb.vpad = static_cast<std::int16_t>(number(fields[7]));
            thumb.filename = fields[8];
            thumbs.emplace_back(static_cast<std::uint32_t>(number(fields[0])), std::move(thumb));
        } else if (key == "album" && fields.size() == 13) {
            PhotoAlbumRecord album;
            album.album_id = static_cast<std::uint32_t>(number(fields[0]));
            album.name = fields[1];
            album.album_type = static_cast<std::uint8_t>(number(fields[2]));
            if (!fields[3].empty())
                for (const auto& member : split(fields[3], ','))
                    album.members.push_back(static_cast<std::uint32_t>(number(member)));
            album.playmusic = static_cast<std::uint8_t>(number(fields[4]));
            album.repeat = static_cast<std::uint8_t>(number(fields[5]));
            album.random = static_cast<std::uint8_t>(number(fields[6]));
            album.show_title = static_cast<std::uint8_t>(number(fields[7]));
            album.transition_direction = static_cast<std::uint8_t>(number(fields[8]));
            album.slide_duration = static_cast<std::uint32_t>(number(fields[9]));
            album.transition_duration = static_cast<std::uint32_t>(number(fields[10]));
            album.song_id = number(fields[11]);
            album.previous_album_id = static_cast<std::uint32_t>(number(fields[12]));
            albums.push_back(std::move(album));
        }
    }
    for (auto& [image_id, thumb] : thumbs) {
        const auto match = std::find_if(photos.begin(), photos.end(),
                                        [image_id](const PhotoRecord& photo) { return photo.image_id == image_id; });
        require(match != photos.end(), "A thumbnail references an unknown photo");
        match->thumbs.push_back(std::move(thumb));
    }
    return build_photo_database(photos, albums, formats, next_image_id, unknown2);
}

std::string dump_summary(const PhotoDatabaseSummary& summary) {
    std::string out = "{\"present\":";
    out += summary.present ? "true" : "false";
    out += ",\"valid\":";
    out += summary.valid ? "true" : "false";
    out += ",\"photos\":[";
    for (std::size_t i = 0; i < summary.photos.size(); ++i) {
        if (i) out += ",";
        out += "[" + std::to_string(summary.photos[i].image_id) + "," +
               std::to_string(summary.photos[i].original_size) + "]";
    }
    out += "],\"albums\":[";
    for (std::size_t i = 0; i < summary.albums.size(); ++i) {
        if (i) out += ",";
        out += "[" + std::to_string(summary.albums[i].album_id) + "," +
               std::to_string(summary.albums[i].album_type) + ",\"" + summary.albums[i].name + "\",[";
        for (std::size_t m = 0; m < summary.albums[i].members.size(); ++m) {
            if (m) out += ",";
            out += std::to_string(summary.albums[i].members[m]);
        }
        out += "]]";
    }
    out += "]}";
    return out;
}

int main(int argc, char** argv) {
    try {
        // Reference parity harness: --photo-db <spec> <out>, --photo-dump <root>.
        if (argc >= 3 && std::string(argv[1]) == "--photo-dump") {
            std::cout << dump_summary(read_photo_database(argv[2])) << '\n';
            return 0;
        }
        if (argc >= 4 && std::string(argv[1]) == "--photo-model") {
            // Reads the file into the writer's model and writes it back.
            const auto model = read_photo_model(argv[2]);
            require(model.has_value(), "The photo database could not be read into the model");
            const auto bytes = serialize_photo_model(*model);
            std::ofstream out(argv[3], std::ios::binary | std::ios::trunc);
            require(bool(out), "Cannot write the rebuilt photo database");
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            out.close();
            std::cout << "{\"bytes\":" << bytes.size() << ",\"photos\":" << model->photos.size()
                      << ",\"albums\":" << model->albums.size() << "}\n";
            return 0;
        }
        if (argc >= 4 && std::string(argv[1]) == "--photo-db") {
            std::uint32_t next_image_id = 100, unknown2 = 6;
            const auto bytes = build_from_spec(argv[2], next_image_id, unknown2);
            std::ofstream out(argv[3], std::ios::binary | std::ios::trunc);
            if (!out) throw std::runtime_error("Cannot write the photo database");
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            out.close();
            std::cout << "{\"bytes\":" << bytes.size() << "}\n";
            return 0;
        }
        checks();
        std::cout << "Validated Photo Database summary and record writer: photos, albums, titles, embedded thumbnails and fail-closed parsing\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

