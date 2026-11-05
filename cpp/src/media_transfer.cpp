// SPDX-License-Identifier: MIT
// Real media probing and staging for the manual transfer path. Format
// reference: ISO/IEC 11172-3 (MPEG audio) and ISO/IEC 14496-12 (MP4).
#include "deintunes/ipod/media_transfer.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <limits>
#include <set>
#include <system_error>

namespace deintunes::ipod {
namespace {
using Bytes = std::vector<std::uint8_t>;

void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Media transfer cancelled");
}
std::uint64_t be64(const std::uint8_t* bytes) {
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value = (value << 8) | bytes[i];
    return value;
}
std::uint32_t be32(const std::uint8_t* bytes) {
    return (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
           (std::uint32_t(bytes[2]) << 8) | std::uint32_t(bytes[3]);
}

class Reader {
public:
    explicit Reader(const std::filesystem::path& file) : file_(file, std::ios::binary) {
        if (!file_.is_open()) throw std::runtime_error("Cannot open media file: " + file.string());
        file_.seekg(0, std::ios::end);
        const auto end = file_.tellg();
        if (end < 0) throw std::runtime_error("Cannot size media file: " + file.string());
        size_ = static_cast<std::uintmax_t>(end);
        file_.seekg(0, std::ios::beg);
    }
    std::uintmax_t size() const { return size_; }
    void seek(std::uint64_t offset) {
        if (offset > size_) throw std::runtime_error("Media file is truncated");
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
        if (!file_) throw std::runtime_error("Cannot seek in media file");
    }
    // Returns the bytes actually read; a short read is reported to the caller.
    std::size_t read(std::uint8_t* out, std::size_t count) {
        file_.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(count));
        return static_cast<std::size_t>(file_.gcount());
    }
    Bytes read_bytes(std::uint64_t offset, std::size_t count) {
        seek(offset);
        Bytes result(count);
        const auto got = read(result.data(), count);
        result.resize(got);
        return result;
    }
private:
    std::ifstream file_;
    std::uintmax_t size_ = 0;
};

struct Mp3Frame {
    unsigned version = 0; // 1, 2 or 25 (MPEG 2.5)
    unsigned layer = 0;
    unsigned bitrate_kbps = 0;
    unsigned sample_rate = 0;
    unsigned samples = 0;
    std::uint32_t length = 0;
};
std::optional<Mp3Frame> parse_frame(const std::uint8_t* header) {
    if (header[0] != 0xff || (header[1] & 0xe0) != 0xe0) return std::nullopt;
    const unsigned version_bits = (header[1] >> 3) & 3, layer_bits = (header[1] >> 1) & 3;
    if (version_bits == 1 || layer_bits == 0) return std::nullopt; // reserved
    Mp3Frame frame;
    frame.version = version_bits == 3 ? 1 : version_bits == 2 ? 2 : 25;
    frame.layer = 4 - layer_bits; // 1, 2 or 3
    const unsigned bitrate_index = (header[2] >> 4) & 0x0f, rate_index = (header[2] >> 2) & 3;
    if (bitrate_index == 0 || bitrate_index == 15 || rate_index == 3) return std::nullopt;
    static constexpr unsigned mpeg1_layer1[]{0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448};
    static constexpr unsigned mpeg1_layer2[]{0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384};
    static constexpr unsigned mpeg1_layer3[]{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static constexpr unsigned mpeg2_layer1[]{0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256};
    static constexpr unsigned mpeg2_layer23[]{0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    const unsigned* table = frame.version == 1
        ? (frame.layer == 1 ? mpeg1_layer1 : frame.layer == 2 ? mpeg1_layer2 : mpeg1_layer3)
        : (frame.layer == 1 ? mpeg2_layer1 : mpeg2_layer23);
    frame.bitrate_kbps = table[bitrate_index];
    static constexpr unsigned rates1[]{44100, 48000, 32000}, rates2[]{22050, 24000, 16000},
        rates25[]{11025, 12000, 8000};
    frame.sample_rate = frame.version == 1 ? rates1[rate_index] : frame.version == 2 ? rates2[rate_index]
                                                                                    : rates25[rate_index];
    const unsigned padding = (header[2] >> 1) & 1;
    const std::uint32_t bits = frame.bitrate_kbps * 1000U;
    if (frame.layer == 1) {
        frame.length = (12 * bits / frame.sample_rate + padding) * 4;
        frame.samples = 384;
    } else if (frame.layer == 3 && frame.version != 1) {
        frame.length = 72 * bits / frame.sample_rate + padding;
        frame.samples = 576;
    } else {
        frame.length = 144 * bits / frame.sample_rate + padding;
        frame.samples = 1152;
    }
    if (frame.length < 4) return std::nullopt;
    return frame;
}
std::uint64_t id3v2_size(const std::uint8_t* header) {
    return 10ULL + ((std::uint64_t(header[6] & 0x7f) << 21) | (std::uint64_t(header[7] & 0x7f) << 14) |
                    (std::uint64_t(header[8] & 0x7f) << 7) | std::uint64_t(header[9] & 0x7f)) +
           ((header[5] & 0x10) ? 10ULL : 0ULL);
}
MediaFileFacts probe_mp3(Reader& reader, const std::filesystem::path& file,
    const MediaProbeLimits& limits, std::stop_token stop) {
    std::uint64_t start = 0;
    std::uint8_t header[10]{};
    if (reader.size() >= 10 && reader.read(header, 10) == 10 && std::memcmp(header, "ID3", 3) == 0) {
        start = id3v2_size(header);
        if (start >= reader.size()) throw std::runtime_error("ID3 tag covers the whole media file");
    }
    // Locate the first sync inside a bounded search window; leading garbage is
    // rejected rather than skipped silently beyond 64 KiB.
    const auto limit = std::min<std::uintmax_t>(start + 65536, reader.size());
    std::uint32_t first_bitrate = 0;
    std::uint64_t position = 0, audio_bytes = 0, samples = 0;
    std::size_t frames = 0;
    bool vbr = false;
    unsigned sample_rate = 0;
    for (auto cursor = start; cursor + 4 <= reader.size();) {
        check(stop);
        reader.seek(cursor);
        std::uint8_t bytes[4]{};
        if (reader.read(bytes, 4) != 4) break;
        const auto frame = parse_frame(bytes);
        if (!frame) {
            if (frames == 0) {
                if (++cursor > limit) throw std::runtime_error("No MPEG audio frame found");
                continue;
            }
            break; // trailing tag or padding after a valid stream
        }
        if (frames == 0) {
            position = cursor;
            sample_rate = frame->sample_rate;
            // Xing/Info proves a VBR header even when all observed frames agree.
            unsigned side = 0;
            if (frame->version == 1) side = ((bytes[3] >> 6) == 3) ? 17 : 32;
            else side = ((bytes[3] >> 6) == 3) ? 9 : 17;
            const auto tag = reader.read_bytes(cursor + 4 + side, 4);
            if (tag.size() == 4 && (std::memcmp(tag.data(), "Xing", 4) == 0 || std::memcmp(tag.data(), "Info", 4) == 0))
                vbr = std::memcmp(tag.data(), "Xing", 4) == 0;
        }
        if (first_bitrate == 0) first_bitrate = frame->bitrate_kbps;
        else if (frame->bitrate_kbps != first_bitrate) vbr = true;
        if (frame->sample_rate != sample_rate) throw std::runtime_error("Inconsistent MPEG sample rate");
        if (++frames > limits.max_frames) throw std::runtime_error("MPEG frame budget exceeded");
        samples += frame->samples;
        audio_bytes += frame->length;
        cursor += frame->length;
    }
    if (frames == 0 || samples == 0 || audio_bytes == 0)
        throw std::runtime_error("Media file contains no complete MPEG audio frame");
    if (audio_bytes > limits.max_bytes || position + audio_bytes > reader.size())
        throw std::runtime_error("MPEG audio stream exceeds the file or the byte budget");
    const auto duration_ms = samples * 1000 / sample_rate;
    if (duration_ms == 0) throw std::runtime_error("MPEG audio duration is zero");
    const auto bitrate = static_cast<std::uint32_t>(audio_bytes * 8 / duration_ms);
    if (!bitrate || bitrate > 640) throw std::runtime_error("Implausible MPEG bitrate");
    MediaFileFacts facts;
    facts.filetype = "mp3";
    facts.size_bytes = static_cast<std::uint32_t>(reader.size());
    facts.duration_ms = static_cast<std::uint32_t>(duration_ms);
    facts.bitrate_kbps = bitrate;
    facts.sample_rate_hz = sample_rate;
    facts.vbr = vbr;
    (void)file;
    return facts;
}
struct Box {
    std::uint64_t offset = 0, size = 0, header = 0;
    std::string type;
};
std::optional<Box> read_box(Reader& reader, std::uint64_t offset, std::uint64_t end) {
    if (offset + 8 > end) return std::nullopt;
    const auto bytes = reader.read_bytes(offset, 16);
    if (bytes.size() < 8) return std::nullopt;
    std::uint64_t size = be32(bytes.data());
    Box box;
    box.offset = offset;
    box.type.assign(reinterpret_cast<const char*>(bytes.data() + 4), 4);
    box.header = 8;
    if (size == 1) {
        if (bytes.size() < 16) return std::nullopt;
        size = be64(bytes.data() + 8);
        box.header = 16;
    } else if (size == 0) {
        size = end - offset;
    }
    if (size < box.header || size > end - offset) return std::nullopt;
    box.size = size;
    return box;
}
std::optional<Box> child(Reader& reader, const Box& parent, std::string_view type) {
    auto offset = parent.offset + parent.header;
    const auto end = parent.offset + parent.size;
    while (offset + 8 <= end) {
        const auto box = read_box(reader, offset, end);
        if (!box) return std::nullopt;
        if (box->type == type) return box;
        offset += box->size;
    }
    return std::nullopt;
}
MediaFileFacts probe_mp4(Reader& reader, bool audiobook_extension, const MediaProbeLimits& limits,
    std::stop_token stop) {
    check(stop);
    std::optional<Box> moov;
    std::string brand;
    for (std::uint64_t offset = 0; offset + 8 <= reader.size();) {
        const auto box = read_box(reader, offset, reader.size());
        if (!box) throw std::runtime_error("Invalid MP4 box structure");
        if (box->type == "ftyp") {
            const auto payload = reader.read_bytes(box->offset + box->header, 4);
            if (payload.size() == 4) brand.assign(reinterpret_cast<const char*>(payload.data()), 4);
        } else if (box->type == "moov") {
            moov = box;
            break;
        }
        offset += box->size;
    }
    if (!moov) throw std::runtime_error("MP4 file has no moov box");
    std::uint32_t movie_timescale = 0;
    std::uint64_t movie_duration = 0;
    if (const auto mvhd = child(reader, *moov, "mvhd")) {
        const auto bytes = reader.read_bytes(mvhd->offset + mvhd->header, 32);
        if (bytes.size() < 20) throw std::runtime_error("Truncated MP4 movie header");
        if (bytes[0] == 1) {
            if (bytes.size() < 32) throw std::runtime_error("Truncated MP4 movie header");
            movie_timescale = be32(bytes.data() + 20);
            movie_duration = be64(bytes.data() + 24);
        } else {
            movie_timescale = be32(bytes.data() + 12);
            movie_duration = be32(bytes.data() + 16);
        }
    }
    std::uint32_t timescale = 0;
    std::uint64_t duration = 0;
    std::uint32_t sample_rate = 0;
    bool found_audio = false;
    for (auto offset = moov->offset + moov->header; offset + 8 <= moov->offset + moov->size;) {
        check(stop);
        const auto trak = read_box(reader, offset, moov->offset + moov->size);
        if (!trak) throw std::runtime_error("Invalid MP4 track structure");
        offset += trak->size;
        if (trak->type != "trak") continue;
        const auto mdia = child(reader, *trak, "mdia");
        if (!mdia) continue;
        bool audio = false;
        if (const auto hdlr = child(reader, *mdia, "hdlr")) {
            const auto bytes = reader.read_bytes(hdlr->offset + hdlr->header, 12);
            if (bytes.size() < 12) throw std::runtime_error("Truncated MP4 handler box");
            audio = std::memcmp(bytes.data() + 8, "soun", 4) == 0;
        }
        if (!audio || found_audio) continue;
        if (const auto mdhd = child(reader, *mdia, "mdhd")) {
            const auto bytes = reader.read_bytes(mdhd->offset + mdhd->header, 32);
            if (bytes.size() < 20) throw std::runtime_error("Truncated MP4 media header");
            if (bytes[0] == 1) {
                if (bytes.size() < 32) throw std::runtime_error("Truncated MP4 media header");
                timescale = be32(bytes.data() + 20);
                duration = be64(bytes.data() + 24);
            } else {
                timescale = be32(bytes.data() + 12);
                duration = be32(bytes.data() + 16);
            }
        }
        if (const auto minf = child(reader, *mdia, "minf")) {
            if (const auto stbl = child(reader, *minf, "stbl")) {
                if (const auto stsd = child(reader, *stbl, "stsd")) {
                    const auto bytes = reader.read_bytes(stsd->offset + stsd->header, 52);
                    if (bytes.size() >= 44) {
                        const auto entries = be32(bytes.data() + 4);
                        const auto format = std::string(reinterpret_cast<const char*>(bytes.data() + 12), 4);
                        if (entries && (format == "mp4a" || format == "alac" || format == "ac-3"))
                            sample_rate = be32(bytes.data() + 40) >> 16;
                    }
                }
            }
        }
        found_audio = true;
    }
    if (!found_audio) throw std::runtime_error("MP4 file has no audio track");
    if (!timescale && movie_timescale) { timescale = movie_timescale; duration = movie_duration; }
    if (!timescale) throw std::runtime_error("MP4 audio track has no timescale");
    const auto duration_ms = duration * 1000 / timescale;
    if (!duration_ms) throw std::runtime_error("MP4 audio duration is zero");
    if (!sample_rate) sample_rate = 44100;
    const auto bitrate = static_cast<std::uint64_t>(reader.size()) * 8 / duration_ms;
    if (!bitrate || bitrate > 640) throw std::runtime_error("Implausible MP4 bitrate");
    if (reader.size() > limits.max_bytes) throw std::runtime_error("MP4 file exceeds the byte budget");
    MediaFileFacts facts;
    facts.filetype = (audiobook_extension || brand == "M4B ") ? "m4b" : "m4a";
    facts.size_bytes = static_cast<std::uint32_t>(reader.size());
    facts.duration_ms = static_cast<std::uint32_t>(duration_ms);
    facts.bitrate_kbps = static_cast<std::uint32_t>(bitrate);
    facts.sample_rate_hz = sample_rate;
    facts.vbr = false;
    return facts;
}
// Video containers have no audio sample table to measure; the movie header's
// presentation duration is what iTunesDB stores. Only the header is read.
MediaFileFacts probe_mp4_video(Reader& reader, bool m4v_extension, const MediaProbeLimits& limits) {
    if (reader.size() > limits.max_bytes) throw std::runtime_error("MP4 file exceeds the byte budget");
    std::optional<Box> moov;
    for (std::uint64_t offset = 0; offset + 8 <= reader.size();) {
        const auto box = read_box(reader, offset, reader.size());
        if (!box) throw std::runtime_error("Invalid MP4 box structure");
        if (box->type == "moov") {
            moov = box;
            break;
        }
        offset += box->size;
    }
    if (!moov) throw std::runtime_error("MP4 file has no moov box");
    const auto mvhd = child(reader, *moov, "mvhd");
    if (!mvhd) throw std::runtime_error("MP4 file has no movie header");
    const auto bytes = reader.read_bytes(mvhd->offset + mvhd->header, 32);
    if (bytes.size() < 20) throw std::runtime_error("Truncated MP4 movie header");
    std::uint32_t timescale = 0;
    std::uint64_t duration = 0;
    if (bytes[0] == 1) {
        if (bytes.size() < 32) throw std::runtime_error("Truncated MP4 movie header");
        timescale = be32(bytes.data() + 20);
        duration = be64(bytes.data() + 24);
    } else {
        timescale = be32(bytes.data() + 12);
        duration = be32(bytes.data() + 16);
    }
    if (!timescale) throw std::runtime_error("MP4 movie header has no timescale");
    const auto duration_ms = duration * 1000 / timescale;
    if (!duration_ms) throw std::runtime_error("MP4 video duration is zero");
    MediaFileFacts facts;
    facts.filetype = m4v_extension ? "m4v" : "mp4";
    facts.size_bytes = static_cast<std::uint32_t>(reader.size());
    facts.duration_ms = static_cast<std::uint32_t>(duration_ms);
    return facts;
}
std::string device_stem(std::uint64_t value) {
    static constexpr char digits[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    std::string stem(4, '0');
    for (int i = 3; i >= 0 && value; --i) {
        stem[static_cast<std::size_t>(i)] = digits[value % 36];
        value /= 36;
    }
    return stem;
}
bool reserved_stem(const std::string& stem) {
    const auto lower = fold_unicode_text(stem);
    if (lower == U"con" || lower == U"prn" || lower == U"aux" || lower == U"nul") return true;
    return lower.size() == 4 && (lower.starts_with(U"com") || lower.starts_with(U"lpt")) &&
           lower[3] >= U'1' && lower[3] <= U'9';
}
std::string two_digits(std::uint32_t value) {
    std::string text = std::to_string(value);
    return text.size() < 2 ? "0" + text : text;
}
void copy_verified(const std::filesystem::path& source, const std::filesystem::path& target,
    std::uintmax_t expected, std::stop_token stop) {
    std::ifstream input(source, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open source media file: " + source.string());
    std::ofstream output(target, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("Cannot create staged media file: " + target.string());
    std::array<char, 1U << 20> buffer{};
    std::uintmax_t written = 0;
    while (input) {
        check(stop);
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto got = static_cast<std::size_t>(input.gcount());
        if (!got) break;
        output.write(buffer.data(), static_cast<std::streamsize>(got));
        if (!output) throw std::runtime_error("Cannot write staged media file");
        written += got;
    }
    if (input.bad()) throw std::runtime_error("Cannot read source media file");
    output.flush();
    if (!output) throw std::runtime_error("Cannot flush staged media file");
    output.close();
    if (written != expected) throw std::runtime_error("Staged media size differs from the source");
}
} // namespace

MediaFileFacts probe_media_file(const std::filesystem::path& file, MediaProbeLimits limits, std::stop_token stop) {
    check(stop);
    std::error_code error;
    if (!std::filesystem::is_regular_file(file, error) || error)
        throw std::runtime_error("Media file is missing or not a regular file: " + file.string());
    const auto size = std::filesystem::file_size(file, error);
    if (error) throw std::runtime_error("Cannot size media file: " + file.string());
    if (!size) throw std::runtime_error("Media file is empty");
    if (size > limits.max_bytes) throw std::runtime_error("Media file exceeds the byte budget");
    if (size > std::numeric_limits<std::uint32_t>::max())
        throw std::runtime_error("Media file exceeds the iTunesDB size field");
    Reader reader(file);
    const auto extension = fold_unicode_text(file.extension().string());
    MediaFileFacts facts;
    if (extension == U".mp3") facts = probe_mp3(reader, file, limits, stop);
    else if (extension == U".m4a" || extension == U".m4b")
        facts = probe_mp4(reader, extension == U".m4b", limits, stop);
    else if (extension == U".m4v" || extension == U".mp4")
        facts = probe_mp4_video(reader, extension == U".m4v", limits);
    else
        throw std::runtime_error("Unsupported media format (expected MP3, M4A, M4B, MP4 or M4V)");
    facts.size_bytes = static_cast<std::uint32_t>(size);
    check(stop);
    return facts;
}
TransferPlan plan_transfer(const DatabaseContent& database, const std::filesystem::path& device_root,
    std::span<const TransferSource> sources, TransferLimits limits, std::stop_token stop) {
    check(stop);
    if (sources.empty()) throw std::invalid_argument("A transfer needs at least one media file");
    if (sources.size() > limits.max_files) throw std::invalid_argument("Too many media files in one transfer");
    if (limits.folder_count == 0 || limits.folder_count > 100 ||
        limits.first_folder + limits.folder_count > 100)
        throw std::invalid_argument("Invalid device folder range");
    std::error_code error;
    if (!std::filesystem::is_directory(device_root, error) || error)
        throw std::runtime_error("Device root is missing or not a directory");
    if (!std::filesystem::is_directory(device_root / "iPod_Control", error) || error)
        throw std::runtime_error("Target is not an iPod (iPod_Control is missing)");
    const auto space = std::filesystem::space(device_root, error);
    if (error) throw std::runtime_error("Cannot read the free space of the device");
    // The database is authoritative for referenced device paths; a file that
    // exists without a track row stays untouched and may be reused by name only
    // after an explicit repair step, so both sets are treated as occupied.
    std::set<std::u32string> used;
    for (const auto& row : database.tracks) {
        check(stop);
        for (const auto& object : row.metadata)
            if (object.type && *object.type == 2 && object.text)
                used.insert(fold_unicode_text(*object.text));
    }
    TransferPlan plan;
    plan.available_bytes = static_cast<std::uintmax_t>(space.available);
    plan.reserve_bytes = limits.free_space_reserve;
    std::uint64_t counter = 0;
    for (const auto& source : sources) {
        check(stop);
        MediaProbeLimits probe_limits;
        probe_limits.max_bytes = std::min<std::uintmax_t>(limits.max_total_bytes, std::numeric_limits<std::uint32_t>::max());
        auto facts = probe_media_file(source.file, probe_limits, stop);
        auto track = source.metadata;
        track.kind = source.kind;
        track.filetype = facts.filetype;
        track.size_bytes = facts.size_bytes;
        track.duration_ms = facts.duration_ms;
        track.bitrate_kbps = facts.bitrate_kbps;
        track.sample_rate_hz = facts.sample_rate_hz;
        track.vbr = facts.vbr;
        // Explicit caller values win; everything else comes from the real tags.
        // The filename is only a last resort for the title.
        std::string cover_mime;
        std::vector<std::uint8_t> cover;
        {
            const auto tags = read_media_tags(source.file, probe_limits.max_bytes);
            cover_mime = tags.cover_art_mime;
            cover = tags.cover_art;
            // The author requires normalized text, and tags frequently carry
            // stray surrounding whitespace.
            const auto fill = [](std::string& target, const std::string& value) {
                if (!target.empty() || value.empty()) return;
                auto trimmed = trim_unicode_whitespace(value);
                if (!trimmed.empty()) target = std::move(trimmed);
            };
            fill(track.title, tags.title);
            fill(track.artist, tags.artist);
            fill(track.album, tags.album);
            fill(track.album_artist, tags.album_artist);
            fill(track.genre, tags.genre);
            fill(track.composer, tags.composer);
            fill(track.comment, tags.comment);
            fill(track.grouping, tags.grouping);
            fill(track.category, tags.category);
            fill(track.description, tags.description);
            fill(track.subtitle, tags.subtitle);
            fill(track.show_name, tags.show_name);
            fill(track.episode_id, tags.episode_id);
            fill(track.network_name, tags.network_name);
            fill(track.keywords, tags.keywords);
            fill(track.sort_show, tags.sort_show);
            fill(track.show_locale, tags.show_locale);
            fill(track.podcast_rss_url, tags.podcast_rss_url);
            if (!track.year) track.year = tags.year;
            if (!track.track_number) track.track_number = tags.track_number;
            if (!track.total_tracks) track.total_tracks = tags.total_tracks;
            // The record defaults to disc 1/1, so only a real tag value wins.
            if (track.disc_number <= 1 && tags.disc_number) track.disc_number = tags.disc_number;
            if (track.total_discs <= 1 && tags.total_discs) track.total_discs = tags.total_discs;
            // Explicit caller chapter lists win; otherwise the timeline that
            // the file itself carries is used.
            if (track.chapters.empty() && !tags.chapters.empty()) track.chapters = tags.chapters;
        }
        if (track.title.empty()) {
            const auto stem = source.file.stem().u8string();
            track.title = trim_unicode_whitespace(std::string(reinterpret_cast<const char*>(stem.data()), stem.size()));
        }
        if (track.title.empty()) throw std::invalid_argument("Transfer source needs a nonempty title");
        if (track.filetype_description.empty())
            track.filetype_description = facts.filetype == "mp3" ? "MPEG audio file" : "AAC audio file";
        std::string location;
        for (unsigned attempt = 0; attempt < 1679616; ++attempt) {
            const auto index = counter++;
            const auto stem = device_stem(index);
            if (reserved_stem(stem)) continue;
            const auto folder = limits.first_folder + static_cast<std::uint32_t>(index % limits.folder_count);
            auto candidate = ":iPod_Control:Music:F" + two_digits(folder) + ":" + stem + "." + facts.filetype;
            if (used.insert(fold_unicode_text(candidate)).second) { location = std::move(candidate); break; }
        }
        if (location.empty()) throw std::runtime_error("Device media filename space exhausted");
        track.device_location = location;
        plan.required_bytes += facts.size_bytes;
        plan.entries.push_back({source.file, std::move(location), facts, std::move(track),
                                std::move(cover_mime), std::move(cover)});
    }
    if (plan.required_bytes > limits.max_total_bytes)
        throw std::runtime_error("Transfer exceeds the batch byte budget");
    if (plan.required_bytes + plan.reserve_bytes > plan.available_bytes)
        throw std::runtime_error("Not enough free space on the device");
    return plan;
}
StagedTransfer stage_transfer(const TransferPlan& plan, const std::filesystem::path& staging_root,
    std::stop_token stop) {
    check(stop);
    if (plan.entries.empty()) throw std::invalid_argument("Nothing to stage");
    std::error_code error;
    const bool existed = std::filesystem::exists(staging_root, error);
    if (error) throw std::runtime_error("Cannot inspect the staging directory");
    if (existed && !std::filesystem::is_directory(staging_root, error))
        throw std::runtime_error("Staging path is not a directory");
    if (existed && !std::filesystem::is_empty(staging_root, error))
        throw std::runtime_error("Staging directory is not empty");
    if (!existed) {
        std::filesystem::create_directories(staging_root, error);
        if (error) throw std::runtime_error("Cannot create the staging directory");
    }
    StagedTransfer result;
    std::filesystem::path current;
    try {
        for (const auto& entry : plan.entries) {
            check(stop);
            const auto name = entry.device_location.substr(entry.device_location.find_last_of(':') + 1);
            current = staging_root / name;
            copy_verified(entry.source, current, entry.facts.size_bytes, stop);
            result.files.push_back(current);
            result.bytes += entry.facts.size_bytes;
            current.clear();
        }
    } catch (...) {
        // A failed or cancelled transfer must leave no half-written payload.
        std::filesystem::remove(current, error);
        error.clear();
        for (const auto& file : result.files) {
            std::filesystem::remove(file, error);
            error.clear();
        }
        if (!existed) std::filesystem::remove_all(staging_root, error);
        throw;
    }
    return result;
}
} // namespace deintunes::ipod
