// SPDX-License-Identifier: MIT
// Cover-art authoring draft. Reference: retained iOpenPod artwork_writer.
#include "deintunes/ipod/artwork_authoring.hpp"
#include "deintunes/ipod/ithmb_codec.hpp"
#include "binary.hpp"
#include <algorithm>
#include <charconv>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <set>

namespace deintunes::ipod {
namespace {
void check(std::stop_token stop) {
    if (stop.stop_requested())
        throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Cover art authoring cancelled");
}
std::vector<std::uint8_t> read_limited(const std::filesystem::path& file, std::uintmax_t limit) {
    if (!std::filesystem::exists(file)) return {};
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot read ArtworkDB");
    const auto end = input.tellg();
    if (end <= 0 || static_cast<std::uintmax_t>(end) > limit)
        throw std::runtime_error("ArtworkDB has an invalid size");
    input.seekg(0);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Cannot read ArtworkDB completely");
    return bytes;
}
// Stored names may carry an "iPod_Control:Artwork:" prefix; only a bare
// basename is ever reused.
std::string shard_basename(std::string_view stored) {
    std::string name(stored);
    if (const auto colon = name.find_last_of(':'); colon != std::string::npos) name.erase(0, colon + 1);
    if (const auto slash = name.find_last_of('/'); slash != std::string::npos) name.erase(0, slash + 1);
    if (name.empty() || name == "." || name == "..") return {};
    for (const char ch : name) {
        const auto byte = static_cast<unsigned char>(ch);
        if (byte < 0x20 || byte > 0x7e || ch == '\\' || ch == ':') return {};
    }
    return name;
}

// Keep the full device document, including private fields, opaque datasets
// and trailers. Only append fresh image and format records and move the ID
// counter forward. The serializer updates structural sizes and counts.
void append_records(ArtworkDatabase& database, ArtworkDatabase fresh) {
    if (database.root.header.empty()) {
        database = std::move(fresh);
        return;
    }
    std::copy_n(fresh.root.header.begin() + 28, 4, database.root.header.begin() + 28);
    auto& datasets = database.root.children;
    for (auto& incoming : fresh.root.children) {
        const auto type = detail::read_le<std::uint16_t>(incoming.header, 12);
        if (type != 1 && type != 3) continue;
        const auto found = std::find_if(datasets.begin(), datasets.end(), [type](const ArtworkChunk& row) {
            return detail::read_le<std::uint16_t>(row.header, 12) == type;
        });
        if (found == datasets.end()) {
            datasets.push_back(std::move(incoming));
            continue;
        }
        auto& destination = found->children.at(0).children;
        auto& source = incoming.children.at(0).children;
        destination.insert(destination.end(), std::make_move_iterator(source.begin()),
                           std::make_move_iterator(source.end()));
    }
}
} // namespace

std::uint32_t next_artwork_image_id(const DeviceInfo& device, std::uintmax_t max_bytes,
                                    std::stop_token stop) {
    return CoverArtBatch(device, max_bytes, stop).next_image_id();
}

CoverArtDraft prepare_cover_art(const DeviceInfo& device, std::uint64_t track_persistent_id,
                                std::span<const CoverArtTarget> targets, std::uintmax_t max_bytes,
                                std::stop_token stop) {
    CoverArtBatch batch(device, max_bytes, stop);
    batch.add(targets);
    return std::move(batch).finish({&track_persistent_id, 1});
}

CoverArtBatch::CoverArtBatch(const DeviceInfo& device, std::uintmax_t max_bytes, std::stop_token stop)
    : stop_(stop), max_bytes_(max_bytes) {
    check(stop_);
    const auto directory = device.ipod_control / "Artwork";
    if (!std::filesystem::exists(directory)) return;
    // Unreferenced files from an earlier interrupted sync must not be reused.
    // The writer also rejects a shard that appears after this snapshot.
    for (const auto& file : std::filesystem::directory_iterator(directory)) {
        check(stop_);
        const auto raw = file.path().filename().u8string();
        if (raw.empty() || (raw[0] != 'F' && raw[0] != 'f')) continue;
        std::string name(raw.begin(), raw.end());
        std::uint32_t format = 0;
        const auto end = name.data() + name.size();
        const auto parsed = std::from_chars(name.data() + 1, end, format);
        if (parsed.ec != std::errc{} || parsed.ptr == end || *parsed.ptr != '_') continue;
        for (auto& ch : name)
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
        name[0] = 'F';
        if (artwork_ithmb_file_index(name, format)) protected_[format].insert(std::move(name));
    }
    source_ = read_limited(directory / "ArtworkDB", max_bytes_);
    if (source_.empty()) return;
    original_ = read_artwork_database(source_, stop_);
    const auto catalog = artwork_catalog(original_, stop_);
    next_ = std::max(1U, catalog.next_image_id);
    for (const auto& entry : catalog.file_formats) formats_.insert(entry.format_id);
    for (const auto& image : catalog.images) {
        check(stop_);
        used_.insert(image.image_id);
        for (const auto& thumbnail : image.thumbnails) {
            if (!thumbnail.filename) continue;
            const auto name = shard_basename(*thumbnail.filename);
            if (name.empty()) continue;
            existing_.push_back({thumbnail.format_id, name, thumbnail.size});
            protected_[thumbnail.format_id].insert(name);
        }
    }
}

std::uint32_t CoverArtBatch::next_image_id() const {
    auto next = next_;
    while (used_.contains(next)) {
        if (next == std::numeric_limits<std::uint32_t>::max())
            throw std::runtime_error("Artwork image ID range exhausted");
        ++next;
    }
    return next;
}

std::uint32_t CoverArtBatch::add(std::span<const CoverArtTarget> targets, std::uint32_t source_size) {
    check(stop_);
    if (targets.empty()) throw std::invalid_argument("Cover art needs at least one target format");
    if (targets.size() > 32) throw std::invalid_argument("Too many cover-art target formats");
    const auto id = next_image_id();
    if (id == std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error("Artwork image ID range exhausted");
    std::vector<ArtworkShardPayload> encoded;
    std::set<std::uint32_t> formats;
    for (const auto& target : targets) {
        check(stop_);
        const auto format = ithmb_format(target.format_id);
        if (!format)
            throw std::invalid_argument("Unknown artwork format " + std::to_string(target.format_id));
        if (!ithmb_pixel_codec_supported(format->pixel_format))
            throw std::invalid_argument("Artwork format has no native codec: " +
                                        std::to_string(target.format_id));
        if (!formats.insert(target.format_id).second)
            throw std::invalid_argument("Duplicate artwork target format: " +
                                        std::to_string(target.format_id));
        const auto layout = ithmb_raster_layout(*format);
        if (target.rgb.size() != static_cast<std::size_t>(layout.width) * layout.height * 3)
            throw std::invalid_argument("Artwork frame does not match format " +
                                        std::to_string(target.format_id));
        encoded.push_back({target.format_id, encode_ithmb_pixels(target.rgb, layout, stop_)});
    }
    images_.push_back({id, source_size, additions_.size(), encoded.size()});
    additions_.insert(additions_.end(), std::make_move_iterator(encoded.begin()), std::make_move_iterator(encoded.end()));
    next_ = id + 1;
    return id;
}

std::uint32_t CoverArtBatch::repeat(std::size_t previous_index) {
    check(stop_);
    auto image = images_.at(previous_index);
    image.id = next_image_id();
    if (image.id == std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error("Artwork image ID range exhausted");
    images_.push_back(image);
    next_ = image.id + 1;
    return image.id;
}

CoverArtDraft CoverArtBatch::finish(std::span<const std::uint64_t> track_ids) && {
    check(stop_);
    if (images_.empty() || track_ids.size() != images_.size())
        throw std::invalid_argument("Cover art and track counts differ");
    const auto plan = plan_artwork_shards(existing_, {}, additions_);
    auto output = write_artwork_shards(plan, additions_, protected_, artwork_ithmb_max_file_bytes, stop_);

    ArtworkCatalog catalog;
    catalog.next_image_id = next_image_id();
    CoverArtDraft draft;
    draft.image_id = images_.front().id;
    std::set<std::uint64_t> owners;
    for (std::size_t index = 0; index < images_.size(); ++index) {
        check(stop_);
        const auto& pending = images_[index];
        ArtworkImage image;
        image.image_id = pending.id;
        image.track_persistent_id = track_ids[index];
        image.source_size = pending.source_size;
        if (!image.track_persistent_id || !owners.insert(image.track_persistent_id).second)
            throw std::invalid_argument("Invalid or repeated artwork track ID");
        for (std::size_t i = pending.first; i < pending.first + pending.count; ++i) {
            const auto format_id = additions_[i].format_id;
            const auto layout = ithmb_raster_layout(*ithmb_format(format_id));
            const auto& frame = output.frames[i];
            ArtworkThumbnail thumbnail;
            thumbnail.format_id = format_id;
            thumbnail.offset = frame.offset;
            thumbnail.size = thumbnail.size_2 = frame.size;
            thumbnail.width = static_cast<std::uint16_t>(layout.width);
            thumbnail.height = static_cast<std::uint16_t>(layout.height);
            thumbnail.filename = ":" + frame.filename;
            image.thumbnails.push_back(std::move(thumbnail));
            if (formats_.insert(format_id).second) catalog.file_formats.push_back({format_id, frame.size});
        }
        catalog.images.push_back(std::move(image));
    }
    for (const auto& entry : additions_) draft.format_ids.push_back(entry.format_id);
    additions_.clear();
    draft.frames = std::move(output.frames);
    draft.expected_source = std::move(source_);

    // Shards first, ArtworkDB last: the database may reference every shard.
    for (auto& [name, bytes] : output.files) draft.files.push_back({name, std::move(bytes)});
    append_records(original_, make_artwork_database(catalog, stop_));
    auto database = write_artwork_database(original_, stop_);
    if (database.size() > max_bytes_) throw std::runtime_error("ArtworkDB exceeds its size limit");
    draft.files.push_back({"ArtworkDB", std::move(database)});
    return draft;
}

} // namespace deintunes::ipod
