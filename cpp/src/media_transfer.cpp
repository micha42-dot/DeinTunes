// SPDX-License-Identifier: MIT
// Real media probing and staging for the manual transfer path. Format
// reference: ISO/IEC 11172-3 (MPEG audio) and ISO/IEC 14496-12 (MP4).
#include "deintunes/ipod/media_transfer.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>
#include <set>
#include <system_error>
#include <vector>

namespace deintunes::ipod {
namespace {
using Bytes = std::vector<std::uint8_t>;

void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Media transfer cancelled");
}
void check_space(const TransferPlan& plan) {
    if (plan.available_bytes == std::numeric_limits<std::uintmax_t>::max())
        throw std::runtime_error("Cannot read the free space of the device");
    if (plan.reserve_bytes > plan.available_bytes || plan.required_bytes > plan.available_bytes - plan.reserve_bytes)
        throw std::runtime_error("Not enough free space on the device");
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
// The PC index needs presentation duration. Device transfer additionally validates
// codecs and sample tables through inspect_ipod_video below.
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
    if (duration > std::uint64_t(std::numeric_limits<std::uint32_t>::max()) * timescale / 1000)
        throw std::runtime_error("MP4 video duration exceeds the device field");
    const auto duration_ms = duration * 1000 / timescale;
    if (!duration_ms) throw std::runtime_error("MP4 video duration is zero");
    MediaFileFacts facts;
    facts.filetype = m4v_extension ? "m4v" : "mp4";
    facts.size_bytes = static_cast<std::uint32_t>(reader.size());
    facts.duration_ms = static_cast<std::uint32_t>(duration_ms);
    return facts;
}

Bytes box_payload(Reader& reader, const Box& box, std::size_t limit = 64 * 1024 * 1024) {
    const auto size = box.size - box.header;
    if (size > limit) throw std::runtime_error("MP4 metadata exceeds the inspection budget");
    auto bytes = reader.read_bytes(box.offset + box.header, static_cast<std::size_t>(size));
    if (bytes.size() != size) throw std::runtime_error("MP4 metadata is truncated");
    return bytes;
}
Box required_child(Reader& reader, const Box& parent, std::string_view type) {
    const auto result = child(reader, parent, type);
    if (!result) throw std::runtime_error("MP4 is missing " + std::string(type));
    return *result;
}

class VideoBits {
public:
    explicit VideoBits(std::span<const std::uint8_t> bytes, bool escaped = false) {
        // SPS/PPS use escaped bytes; AAC configuration uses its original bits.
        unsigned zeros = 0;
        for (const auto byte : bytes) {
            if (escaped && zeros == 2 && byte == 3) { zeros = 0; continue; }
            data_.push_back(byte);
            zeros = byte == 0 ? zeros + 1 : 0;
        }
    }
    std::uint32_t read(unsigned count) {
        if (count > 32 || count > data_.size() * 8 - at_) throw std::runtime_error("Truncated video configuration");
        std::uint32_t value = 0;
        for (unsigned bit = 0; bit < count; ++bit, ++at_)
            value = (value << 1) | ((data_[at_ / 8] >> (7 - at_ % 8)) & 1);
        return value;
    }
    std::uint32_t exp_golomb() {
        unsigned zeros = 0;
        while (!read(1)) if (++zeros > 24) throw std::runtime_error("Invalid video configuration");
        return ((1U << zeros) - 1) + read(zeros);
    }
private:
    Bytes data_;
    std::size_t at_ = 0;
};

void inspect_avc(std::span<const std::uint8_t> bytes, const DeviceVideoProfile& profile,
                 std::uint32_t width, std::uint32_t height) {
    if (bytes.size() < 9 || bytes[0] != 1 || bytes[1] != 66 || bytes[3] > profile.h264_level ||
        (bytes[4] & 3) != 3 || (bytes[5] & 31) != 1)
        throw std::runtime_error("This iPod needs H.264 Baseline video with a supported level");
    const auto size = (std::size_t(bytes[6]) << 8) | bytes[7];
    if (size < 5 || size > bytes.size() - 8 || (bytes[8] & 31) != 7)
        throw std::runtime_error("Invalid H.264 sequence parameter set");
    if (bytes[9] != bytes[1] || bytes[10] != bytes[2] || bytes[11] != bytes[3])
        throw std::runtime_error("Conflicting H.264 profile declarations");
    VideoBits sps(bytes.subspan(9, size - 1), true);
    (void)sps.read(24);
    (void)sps.exp_golomb();
    if (sps.exp_golomb() > 12) throw std::runtime_error("Unsupported H.264 frame numbering");
    const auto order = sps.exp_golomb();
    if (order == 0) {
        if (sps.exp_golomb() > 12) throw std::runtime_error("Unsupported H.264 picture order");
    } else if (order != 2) throw std::runtime_error("Unsupported H.264 picture order");
    if (sps.exp_golomb() > 1) throw std::runtime_error("This iPod video profile supports one reference frame");
    (void)sps.read(1);
    const auto blocks_wide = std::uint64_t(sps.exp_golomb()) + 1;
    const auto blocks_high = std::uint64_t(sps.exp_golomb()) + 1;
    if (!sps.read(1)) throw std::runtime_error("Interlaced H.264 video needs conversion");
    (void)sps.read(1);
    std::uint64_t crop_width = 0, crop_height = 0;
    if (sps.read(1)) {
        crop_width = (std::uint64_t(sps.exp_golomb()) + sps.exp_golomb()) * 2;
        crop_height = (std::uint64_t(sps.exp_golomb()) + sps.exp_golomb()) * 2;
    }
    if (crop_width >= blocks_wide * 16 || crop_height >= blocks_high * 16 ||
        blocks_wide * 16 - crop_width != width || blocks_high * 16 - crop_height != height)
        throw std::runtime_error("H.264 picture size does not match the video track");
    const auto pps_at = 8 + size;
    if (pps_at + 4 > bytes.size() || bytes[pps_at] != 1)
        throw std::runtime_error("Invalid H.264 picture parameter set");
    const auto pps_size = (std::size_t(bytes[pps_at + 1]) << 8) | bytes[pps_at + 2];
    if (pps_size < 2 || pps_size > bytes.size() - pps_at - 3 ||
        (bytes[pps_at + 3] & 31) != 8) throw std::runtime_error("Truncated H.264 picture parameters");
    VideoBits pps(bytes.subspan(pps_at + 4, pps_size - 1), true);
    (void)pps.exp_golomb();
    (void)pps.exp_golomb();
    if (pps.read(1)) throw std::runtime_error("H.264 CABAC video needs conversion");
}

struct AacConfig {
    std::uint32_t rate = 0, channels = 0, max_bitrate = 0;
};
void inspect_es_descriptor(std::span<const std::uint8_t> bytes, unsigned depth, AacConfig& audio) {
    if (depth > 4) throw std::runtime_error("AAC descriptor nesting exceeds the inspection budget");
    while (!bytes.empty()) {
        const auto tag = bytes.front();
        bytes = bytes.subspan(1);
        std::size_t size = 0;
        unsigned length_bytes = 0;
        std::uint8_t part;
        do {
            if (bytes.empty() || ++length_bytes > 4) throw std::runtime_error("Invalid AAC descriptor");
            part = bytes.front(); bytes = bytes.subspan(1);
            size = (size << 7) | (part & 127);
        } while (part & 128);
        if (size > bytes.size()) throw std::runtime_error("Truncated AAC descriptor");
        auto body = bytes.first(size);
        bytes = bytes.subspan(size);
        if (tag == 3) {
            if (body.size() < 3 || body[2] & 0xe0)
                throw std::runtime_error("Unsupported MPEG-4 audio stream descriptor");
            inspect_es_descriptor(body.subspan(3), depth + 1, audio);
        } else if (tag == 4) {
            if (body.size() < 13 || body[0] != 0x40 || (body[1] >> 2) != 5)
                throw std::runtime_error("The video audio track must be AAC");
            audio.max_bitrate = be32(body.data() + 5);
            inspect_es_descriptor(body.subspan(13), depth + 1, audio);
        } else if (tag == 5) {
            if (audio.rate) throw std::runtime_error("Ambiguous AAC decoder configuration");
            if (body.size() != 2 && body.size() != 5) throw std::runtime_error("Unsupported AAC configuration");
            VideoBits config(body);
            const auto object = config.read(5);
            const auto rate = config.read(4);
            constexpr std::uint32_t rates[]{96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                           22050, 16000, 12000, 11025, 8000, 7350};
            audio.channels = config.read(4);
            if (object != 2 || rate >= std::size(rates) || config.read(3) ||
                audio.channels < 1 || audio.channels > 2)
                throw std::runtime_error("The video audio track must be mono or stereo AAC-LC");
            if (body.size() == 5 && (config.read(11) != 0x2b7 || config.read(5) != 5 ||
                config.read(1) || config.read(7)))
                throw std::runtime_error("HE-AAC video audio needs conversion");
            audio.rate = rates[rate];
        }
    }
}

struct VideoSamples {
    std::uint64_t duration = 0, bytes = 0;
    std::uint32_t timescale = 0;
};
VideoSamples inspect_video_samples(Reader& reader, const Box& mdia, const Box& stbl,
    const std::vector<Box>& payloads, const MediaProbeLimits& limits, bool video, std::stop_token stop) {
    const auto mdhd = box_payload(reader, required_child(reader, mdia, "mdhd"), 64);
    if (mdhd.size() < 20 || mdhd[0] > 1 || (mdhd[0] == 1 && mdhd.size() < 32))
        throw std::runtime_error("Invalid video media duration");
    VideoSamples result;
    result.timescale = be32(mdhd.data() + (mdhd[0] ? 20 : 12));
    result.duration = mdhd[0] ? be64(mdhd.data() + 24) : be32(mdhd.data() + 16);
    if (!result.timescale || !result.duration) throw std::runtime_error("Video track has no duration");
    const auto stsz = box_payload(reader, required_child(reader, stbl, "stsz"));
    if (stsz.size() < 12) throw std::runtime_error("Truncated sample sizes");
    const auto fixed = be32(stsz.data() + 4), count = be32(stsz.data() + 8);
    if (!count || count > limits.max_frames || (!fixed && stsz.size() != 12ULL + count * 4ULL))
        throw std::runtime_error("Video sample sizes exceed the inspection budget");
    std::vector<std::uint32_t> sizes(count, fixed);
    for (std::size_t i = 0; i < count; ++i) {
        check(stop);
        if (!fixed) sizes[i] = be32(stsz.data() + 12 + i * 4);
        if (!sizes[i] || sizes[i] > 16 * 1024 * 1024) throw std::runtime_error("Invalid video sample size");
        result.bytes += sizes[i];
    }
    const auto stts = box_payload(reader, required_child(reader, stbl, "stts"));
    if (stts.size() < 8 || stts.size() != 8ULL + be32(stts.data() + 4) * 8ULL)
        throw std::runtime_error("Invalid video sample timing");
    std::uint64_t samples = 0, duration = 0;
    for (std::size_t at = 8; at < stts.size(); at += 8) {
        check(stop);
        const auto number = be32(stts.data() + at), delta = be32(stts.data() + at + 4);
        if (!number || !delta || (video && std::uint64_t(result.timescale) > std::uint64_t(delta) * 30))
            throw std::runtime_error("The iPod supports video up to 30 frames per second");
        if (samples > count || number > count - samples)
            throw std::runtime_error("Video sample timing exceeds the sample count");
        samples += number; duration += std::uint64_t(number) * delta;
    }
    if (samples != count || duration != result.duration) throw std::runtime_error("Inconsistent video timing");
    const auto stsc = box_payload(reader, required_child(reader, stbl, "stsc"));
    if (stsc.size() < 20 || stsc.size() != 8ULL + be32(stsc.data() + 4) * 12ULL)
        throw std::runtime_error("Invalid video chunk map");
    auto offsets = child(reader, stbl, "stco");
    const bool wide = !offsets;
    if (!offsets) offsets = child(reader, stbl, "co64");
    if (!offsets) throw std::runtime_error("Video chunk offsets are missing");
    const auto table = box_payload(reader, *offsets);
    const auto stride = wide ? 8U : 4U;
    if (table.size() < 8 || table.size() != 8ULL + be32(table.data() + 4) * std::uint64_t(stride))
        throw std::runtime_error("Invalid video chunk offsets");
    const auto chunks = be32(table.data() + 4);
    if (!chunks || chunks > count) throw std::runtime_error("Invalid video chunk count");
    std::uint32_t previous = 0;
    for (std::size_t at = 8; at < stsc.size(); at += 12) {
        const auto first = be32(stsc.data() + at);
        if (first <= previous || first > chunks || (!previous && first != 1) ||
            be32(stsc.data() + at + 8) != 1 || !be32(stsc.data() + at + 4))
            throw std::runtime_error("Unsupported video sample description or chunk map");
        previous = first;
    }
    std::size_t sample = 0, group = 8;
    for (std::uint32_t chunk = 1; chunk <= chunks; ++chunk) {
        check(stop);
        while (group + 12 < stsc.size() && be32(stsc.data() + group + 12) <= chunk) group += 12;
        const auto per_chunk = be32(stsc.data() + group + 4);
        if (per_chunk > sizes.size() - sample) throw std::runtime_error("Video chunk has too many samples");
        std::uint64_t length = 0;
        for (std::uint32_t i = 0; i < per_chunk; ++i) length += sizes[sample++];
        const auto at = table.data() + 8 + (chunk - 1) * stride;
        const auto offset = wide ? be64(at) : be32(at);
        const bool contained = std::any_of(payloads.begin(), payloads.end(), [&](const Box& payload) {
            return offset >= payload.offset + payload.header && offset <= payload.offset + payload.size &&
                   length <= payload.offset + payload.size - offset;
        });
        if (!contained) throw std::runtime_error("Video sample data is missing or truncated");
    }
    if (sample != count) throw std::runtime_error("Video sample chunks are incomplete");
    return result;
}

MediaFileFacts inspect_ipod_video(Reader& reader, bool m4v, const DeviceVideoProfile& profile,
                                  const MediaProbeLimits& limits, std::stop_token stop) {
    auto facts = probe_mp4_video(reader, m4v, limits);
    std::optional<Box> moov;
    std::vector<Box> payloads;
    for (std::uint64_t at = 0; at < reader.size();) {
        check(stop);
        const auto box = read_box(reader, at, reader.size());
        if (!box) throw std::runtime_error("Invalid MP4 structure");
        if (box->type == "moof") throw std::runtime_error("Fragmented MP4 video needs conversion");
        if (box->type == "moov") {
            if (moov) throw std::runtime_error("Ambiguous MP4 movie header");
            moov = box;
        }
        if (box->type == "mdat") payloads.push_back(*box);
        at += box->size;
    }
    if (!moov || payloads.empty()) throw std::runtime_error("MP4 media payload is missing");
    unsigned videos = 0, audios = 0;
    for (auto at = moov->offset + moov->header; at < moov->offset + moov->size;) {
        check(stop);
        const auto trak = read_box(reader, at, moov->offset + moov->size);
        if (!trak) throw std::runtime_error("Invalid MP4 track");
        at += trak->size;
        if (trak->type != "trak") continue;
        const auto mdia = required_child(reader, *trak, "mdia");
        const auto handler = box_payload(reader, required_child(reader, mdia, "hdlr"), 1024);
        if (handler.size() < 12) throw std::runtime_error("Truncated MP4 track handler");
        const auto kind = std::string_view(reinterpret_cast<const char*>(handler.data() + 8), 4);
        const bool video = kind == "vide";
        if (!video && kind != "soun") throw std::runtime_error("Additional video tracks need conversion");
        if ((video && ++videos > 1) || (!video && ++audios > 1))
            throw std::runtime_error("The iPod transfer supports one picture and one audio track");
        const auto stbl = required_child(reader, required_child(reader, mdia, "minf"), "stbl");
        const auto stsd = required_child(reader, stbl, "stsd");
        const auto header = reader.read_bytes(stsd.offset + stsd.header, 8);
        if (header.size() != 8 || be32(header.data() + 4) != 1)
            throw std::runtime_error("Multiple video sample descriptions need conversion");
        const auto sample = read_box(reader, stsd.offset + stsd.header + 8, stsd.offset + stsd.size);
        if (!sample) throw std::runtime_error("Invalid video sample description");
        const auto data = box_payload(reader, *sample, 1024 * 1024);
        if (data.size() < 8 || data[6] != 0 || data[7] != 1)
            throw std::runtime_error("External video sample references are unsupported");
        Box config = *sample;
        if (video) {
            if (sample->type != "avc1" || data.size() < 78) throw std::runtime_error("The iPod transfer needs H.264 video");
            const auto width = (std::uint32_t(data[24]) << 8) | data[25];
            const auto height = (std::uint32_t(data[26]) << 8) | data[27];
            if (!width || !height || width > profile.width || height > profile.height)
                throw std::runtime_error("Video resolution exceeds this iPod's playback limit");
            config.header += 78;
            inspect_avc(box_payload(reader, required_child(reader, config, "avcC"), 65536), profile, width, height);
        } else {
            if (sample->type != "mp4a" || data.size() < 28 || data[8] || data[9])
                throw std::runtime_error("The iPod transfer needs an AAC audio track");
            config.header += 28;
            const auto esds = box_payload(reader, required_child(reader, config, "esds"), 65536);
            if (esds.size() < 4) throw std::runtime_error("Truncated AAC decoder configuration");
            AacConfig audio;
            inspect_es_descriptor(std::span(esds).subspan(4), 0, audio);
            if (!audio.rate || audio.rate > 48000 ||
                audio.max_bitrate > profile.audio_kbps * 1000 ||
                ((std::uint32_t(data[16]) << 8) | data[17]) != audio.channels ||
                (be32(data.data() + 24) >> 16) != audio.rate)
                throw std::runtime_error("AAC audio exceeds this iPod's playback limit");
            facts.sample_rate_hz = audio.rate;
        }
        const auto measured = inspect_video_samples(reader, mdia, stbl, payloads, limits, video, stop);
        const auto duration_ms = measured.duration * 1000.0 / measured.timescale;
        const auto tolerance = video ? 100.0 : 100.0 + 2048.0 * 1000 / facts.sample_rate_hz;
        if (duration_ms < facts.duration_ms - tolerance || duration_ms > facts.duration_ms + tolerance)
            throw std::runtime_error("Edited video timelines need conversion before transfer");
        const auto bitrate = measured.bytes * 8.0 * measured.timescale / measured.duration;
        if (bitrate > (video ? profile.video_kbps : profile.audio_kbps) * 1000.0)
            throw std::runtime_error("Video or audio bitrate exceeds this iPod's playback limit");
    }
    if (videos != 1 || audios != 1) throw std::runtime_error("The video needs a picture and AAC audio track");
    facts.bitrate_kbps = static_cast<std::uint32_t>(std::max<std::uint64_t>(
        1, (std::uint64_t(facts.size_bytes) * 8 + facts.duration_ms - 1) / facts.duration_ms));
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
    // A 1 MiB buffer alone would exhaust the default Windows thread stack.
    std::vector<char> buffer(1U << 20);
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
    std::span<const TransferSource> sources, TransferLimits limits, std::stop_token stop,
    const TransferFileStarted& file_started) {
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
    plan.entries.reserve(sources.size());
    plan.available_bytes = static_cast<std::uintmax_t>(space.available);
    plan.reserve_bytes = limits.free_space_reserve;
    std::uint64_t counter = 0;
    for (const auto& source : sources) {
        check(stop);
        if (file_started) file_started(plan.entries.size());
        MediaProbeLimits probe_limits;
        probe_limits.max_bytes = std::min<std::uintmax_t>(limits.max_total_bytes, std::numeric_limits<std::uint32_t>::max());
        auto facts = probe_media_file(source.file, probe_limits, stop);
        if (is_video(source.kind)) {
            if (!limits.video) throw std::runtime_error("This iPod has no verified video playback profile");
            if (facts.filetype != "mp4" && facts.filetype != "m4v")
                throw std::runtime_error("Select an MP4 or M4V video for this destination");
            Reader reader(source.file);
            facts = inspect_ipod_video(reader, facts.filetype == "m4v", *limits.video, probe_limits, stop);
        } else if (facts.filetype == "mp4" || facts.filetype == "m4v") {
            throw std::runtime_error("Video files belong in Movies or TV Shows");
        }
        // Stop as soon as the batch is too large, before retaining another
        // embedded picture or opening any of the remaining files.
        if (facts.size_bytes > limits.max_total_bytes - plan.required_bytes)
            throw std::runtime_error("Transfer exceeds the batch byte budget");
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
            auto tags = read_media_tags(source.file, probe_limits.max_bytes);
            cover_mime = std::move(tags.cover_art_mime);
            cover = std::move(tags.cover_art);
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
            if (source.kind == MediaKind::tv_show) {
                if (!track.season_number) track.season_number = tags.tv_season;
                if (!track.episode_number) track.episode_number = tags.tv_episode;
            }
            if (!track.track_number) track.track_number = tags.track_number;
            if (!track.total_tracks) track.total_tracks = tags.total_tracks;
            // The record defaults to disc 1/1, so only a real tag value wins.
            if (track.disc_number <= 1 && tags.disc_number) track.disc_number = tags.disc_number;
            if (track.total_discs <= 1 && tags.total_discs) track.total_discs = tags.total_discs;
            // Explicit caller chapter lists win; otherwise the timeline that
            // the file itself carries is used.
            if (track.chapters.empty()) track.chapters = std::move(tags.chapters);
        }
        if (track.title.empty()) {
            const auto stem = source.file.stem().u8string();
            track.title = trim_unicode_whitespace(std::string(reinterpret_cast<const char*>(stem.data()), stem.size()));
        }
        if (track.title.empty()) throw std::invalid_argument("Transfer source needs a nonempty title");
        if (track.filetype_description.empty())
            track.filetype_description = is_video(source.kind) ? "MPEG-4 video file" :
                                        facts.filetype == "mp3" ? "MPEG audio file" : "AAC audio file";
        std::string location;
        for (unsigned attempt = 0; attempt < 1679616; ++attempt) {
            const auto index = counter++;
            const auto stem = device_stem(index);
            if (reserved_stem(stem)) continue;
            const auto folder = limits.first_folder + static_cast<std::uint32_t>(index % limits.folder_count);
            const auto directory = "F" + two_digits(folder);
            const auto filename = stem + "." + facts.filetype;
            auto candidate = ":iPod_Control:Music:" + directory + ":" + filename;
            if (!used.insert(fold_unicode_text(candidate)).second) continue;
            // A previous interrupted copy may have left an unindexed file.
            // Keep it intact and find another slot. The writer also checks
            // the target exclusively in case it changes after planning.
            check(stop);
            const auto path = device_root / "iPod_Control" / "Music" / directory / filename;
            const auto status = std::filesystem::symlink_status(path, error);
            if (error && error != std::errc::no_such_file_or_directory)
                throw std::system_error(error, "Cannot check device media filename");
            if (status.type() != std::filesystem::file_type::not_found) continue;
            location = std::move(candidate);
            break;
        }
        if (location.empty()) throw std::runtime_error("Device media filename space exhausted");
        track.device_location = location;
        plan.required_bytes += facts.size_bytes;
        plan.entries.push_back({source.file, std::move(location), facts, std::move(track),
                                std::move(cover_mime), std::move(cover)});
    }
    if (!limits.defer_space_check_until_staging) check_space(plan);
    return plan;
}
StagedTransfer stage_transfer(const TransferPlan& plan, const std::filesystem::path& staging_root,
    std::stop_token stop, const TransferFileStarted& file_started) {
    check(stop);
    if (plan.entries.empty()) throw std::invalid_argument("Nothing to stage");
    check_space(plan);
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
            if (file_started) file_started(result.files.size());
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
