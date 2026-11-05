// SPDX-License-Identifier: MIT
// Photo Database (`Photos/Photo Database`): read-only summary plus the record
// writer. Reference: retained iOpenPod sync/photos.py (PhotoEntry, PhotoAlbum,
// _write_mhfd … _write_mhod_string).
#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace deintunes::ipod {

// One thumbnail a photo carries: the MHNI block of an mhii child.
struct PhotoThumbRecord {
    std::int32_t format_id = 0;
    // Offset inside the format's .ithmb file.
    std::int32_t offset = 0;
    std::uint32_t size = 0;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::int16_t hpad = 0;
    std::int16_t vpad = 0;
    // "F1055_1.ithmb"; empty derives it from the format id.
    std::string filename;
};

struct PhotoRecord {
    std::uint32_t image_id = 0;
    std::uint32_t original_size = 0;
    std::uint32_t full_res_size = 0;
    std::uint32_t created_at = 0;
    std::uint32_t digitized_at = 0;
    // Relative to Photos/. Empty derives
    // "Full Resolution/iOpenPod/<display_name>_<image_id>.jpg".
    std::string full_res_path;
    std::string display_name;
    std::vector<PhotoThumbRecord> thumbs; // written in ascending format order
};

struct PhotoAlbumRecord {
    std::uint32_t album_id = 0;
    std::string name;
    std::uint8_t album_type = 2; // 1 = master album
    std::vector<std::uint32_t> members;
    std::uint8_t playmusic = 0, repeat = 0, random = 0, show_title = 0, transition_direction = 0;
    std::uint32_t slide_duration = 0, transition_duration = 0;
    std::uint64_t song_id = 0;
    std::uint32_t previous_album_id = 0;
};

struct PhotoEntry {
    std::uint32_t image_id = 0;
    std::uint32_t original_size = 0;
    // Size of the full-resolution picture the mhod(5) block names.
    std::uint32_t full_res_size = 0;
    // Full-resolution picture, relative to Photos/; empty when the record has no
    // mhod(5) block.
    std::string full_res_path;
    // Thumbnails the record references (mhod(2) -> mhni -> mhod(3) path).
    std::vector<PhotoThumbRecord> thumbs;
};
struct PhotoAlbumEntry {
    std::uint32_t album_id = 0;
    std::uint8_t album_type = 0;
    std::string name;
    std::vector<std::uint32_t> members;
};
// Whole database in the writer's model, so a read file can be edited and
// written back without losing records (photos.py:merge_photo_sync_plan rebuilds
// through the same writers).
struct PhotoDatabaseModel {
    std::vector<PhotoRecord> photos;
    std::vector<PhotoAlbumRecord> albums;
    std::vector<std::pair<std::int32_t, std::uint32_t>> format_sizes;
    std::uint32_t next_image_id = 100;
    std::uint32_t mhfd_unknown2 = 6;
};

struct PhotoDatabaseSummary {
    // False when the file is missing, malformed or fails the reference's size
    // and type checks; `errors` then names the reason. Never throws.
    bool valid = false;
    bool present = false;
    std::vector<PhotoEntry> photos;
    std::vector<PhotoAlbumEntry> albums;
    std::vector<std::string> errors;
    // The same content in the writer's structs, filled while parsing.
    PhotoDatabaseModel model;
};

// Validates mhfd -> mhsd (types 1/2/3) and collects image items (mhii) and
// albums (mhba with their MHOD 1 title and mhia members). Read-only.
PhotoDatabaseSummary read_photo_database(const std::filesystem::path& device_root,
                                         std::uintmax_t max_bytes = 64ULL * 1024 * 1024);

// Reads the whole file into the writer's model (std::nullopt when it is missing
// or malformed) and serializes that model again; a read file survives the round
// trip byte for byte, which is the basis for the photo edits.
std::optional<PhotoDatabaseModel> read_photo_model(const std::filesystem::path& device_root);
std::vector<std::uint8_t> serialize_photo_model(const PhotoDatabaseModel& model);

// ── album edits of the model (photoBrowser.py:1836-1892) ──────────────────
// A new album follows the reference: next id above the existing ones (at least
// _MIN_PHOTO_ID), type 2, no members. A name that is empty after trimming, equal
// to the master album's or already taken yields false and leaves the model alone.
bool create_photo_album(PhotoDatabaseModel& model, const std::string& name);
// Adds the photo to the named album when both exist and it is not a member yet;
// adding twice is a no-op that reports true.
bool add_photo_to_album(PhotoDatabaseModel& model, std::uint32_t image_id, const std::string& album);
// Removes the membership; the picture stays on the device (the reference's hint
// "Die Fotodatei bleibt erhalten").
bool remove_photo_from_album(PhotoDatabaseModel& model, std::uint32_t image_id, const std::string& album);
// Deletes the photo record and its album memberships from the model
// (photoBrowser.py:287-303 _delete_photo_fast_path). The picture file is the
// caller's business, because only the device paths know where it sits; false
// when the model holds no such photo.
bool remove_photo(PhotoDatabaseModel& model, std::uint32_t image_id);
// Adds a prepared record and puts it into the master album (the album of type 1
// that holds every photo). A duplicate image id is refused, so an import can
// never overwrite an existing picture.
bool add_photo(PhotoDatabaseModel& model, PhotoRecord record);
// Album names a photo is not part of yet (photoBrowser.py:_available_album_targets).
std::vector<std::string> available_album_targets(const PhotoDatabaseModel& model, std::uint32_t image_id);

// ── writing (photos.py:_commit_photo_metadata, _replace_bytes_durably) ────
struct PhotoCommitResult {
    std::uintmax_t bytes = 0;
    // Backup of the previous file; empty when there was nothing to back up.
    std::filesystem::path backup;
};
// Serializes the model and replaces Photos/Photo Database: the previous file is
// copied to "Photo Database.backup", the new bytes are written to a temp sibling
// and renamed over it. Only the Photos tree is touched, a linked directory or
// file is refused. Throws std::runtime_error on any failure.
PhotoCommitResult commit_photo_model(const std::filesystem::path& device_root,
                                     const PhotoDatabaseModel& model);

// ── writer (photos.py:1222-1414) ──────────────────────────────────────────
// Serializes the whole database the way protect/write paths of the reference do:
// dataset 1 (mhli with one mhii per photo), dataset 2 (mhla with one mhba per
// album) and dataset 3 (mhlf with one mhif per format). `format_sizes` holds the
// per-format payload sizes of dataset 3; `next_image_id` and `mhfd_unknown2`
// become the mhfd header fields of photos.py:1401-1414.
std::vector<std::uint8_t> build_photo_database(
    const std::vector<PhotoRecord>& photos, const std::vector<PhotoAlbumRecord>& albums,
    const std::vector<std::pair<std::int32_t, std::uint32_t>>& format_sizes,
    std::uint32_t next_image_id = 100, std::uint32_t mhfd_unknown2 = 6);

// "Full Resolution/iOpenPod/<stem>_<id>.jpg" of photos.py:531-533 with the
// basename rules of _sanitize_photo_basename (photos.py:471-475).
std::string photo_full_res_path(const PhotoRecord& photo);
// ":Full:Resolution:…:file.jpg" — the ":"-separated form stored in MHOD 3.
std::string photo_db_path_string(const std::string& relative_path);

} // namespace deintunes::ipod
