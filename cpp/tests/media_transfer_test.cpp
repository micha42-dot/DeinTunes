// SPDX-License-Identifier: MIT
#include "deintunes/ipod/media_transfer.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <string>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void rejects(F operation, const char* message) {
    try { operation(); } catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}
void put(Bytes& bytes, std::size_t at, std::uint64_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes header(const char* magic, std::size_t size) {
    Bytes bytes(size);
    std::copy_n(magic, 4, bytes.begin());
    put(bytes, 4, size);
    return bytes;
}
struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::random_device device;
        path = std::filesystem::temp_directory_path() /
               ("deintunes-transfer-" + std::to_string(device()) + std::to_string(device()));
        std::filesystem::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
// 1000 MPEG-1 Layer III frames would be slow in a unit test; 100 frames still
// exercise header parsing, frame length, sample count and the trailing stop.
// Minimal ID3v2.4 tag with one UTF-8 title frame, used to prove that real tags
// win over the filename and that surrounding whitespace is normalized.
void write_tagged_mp3(const std::filesystem::path& file, const std::string& title) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test MP3");
    std::string payload = std::string(1, '\3') + title;
    Bytes body{'T', 'I', 'T', '2'};
    const auto size = payload.size();
    body.insert(body.end(), {static_cast<std::uint8_t>((size >> 21) & 0x7f), static_cast<std::uint8_t>((size >> 14) & 0x7f),
                             static_cast<std::uint8_t>((size >> 7) & 0x7f), static_cast<std::uint8_t>(size & 0x7f), 0, 0});
    body.insert(body.end(), payload.begin(), payload.end());
    out.write("ID3", 3);
    const std::array<std::uint8_t, 3> version{4, 0, 0};
    out.write(reinterpret_cast<const char*>(version.data()), 3);
    const auto tag_size = body.size();
    const std::array<std::uint8_t, 4> encoded{static_cast<std::uint8_t>((tag_size >> 21) & 0x7f),
                                              static_cast<std::uint8_t>((tag_size >> 14) & 0x7f),
                                              static_cast<std::uint8_t>((tag_size >> 7) & 0x7f),
                                              static_cast<std::uint8_t>(tag_size & 0x7f)};
    out.write(reinterpret_cast<const char*>(encoded.data()), 4);
    out.write(reinterpret_cast<const char*>(body.data()), static_cast<std::streamsize>(body.size()));
    const std::size_t length = 144 * 128000 / 44100;
    Bytes frame(length, 0);
    frame[0] = 0xff; frame[1] = 0xfb; frame[2] = 0x90; frame[3] = 0x00;
    for (std::size_t i = 0; i < 40; ++i)
        out.write(reinterpret_cast<const char*>(frame.data()), static_cast<std::streamsize>(frame.size()));
}
void write_mp3(const std::filesystem::path& file, std::size_t frames, bool id3) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test MP3");
    if (id3) {
        const std::array<char, 10> tag{'I', 'D', '3', 4, 0, 0, 0, 0, 0, 0};
        out.write(tag.data(), tag.size());
    }
    const std::size_t length = 144 * 128000 / 44100;
    Bytes frame(length, 0);
    frame[0] = 0xff; frame[1] = 0xfb; frame[2] = 0x90; frame[3] = 0x00;
    for (std::size_t i = 0; i < frames; ++i) out.write(reinterpret_cast<const char*>(frame.data()),
                                                       static_cast<std::streamsize>(frame.size()));
}
void be32_into(Bytes& bytes, std::size_t at, std::uint32_t value) {
    bytes.at(at) = static_cast<std::uint8_t>(value >> 24);
    bytes.at(at + 1) = static_cast<std::uint8_t>(value >> 16);
    bytes.at(at + 2) = static_cast<std::uint8_t>(value >> 8);
    bytes.at(at + 3) = static_cast<std::uint8_t>(value);
}
Bytes box(std::string_view type, const Bytes& payload) {
    Bytes result(8 + payload.size(), 0);
    be32_into(result, 0, static_cast<std::uint32_t>(result.size()));
    std::copy(type.begin(), type.end(), result.begin() + 4);
    std::copy(payload.begin(), payload.end(), result.begin() + 8);
    return result;
}
Bytes concat(std::initializer_list<Bytes> parts) {
    Bytes result;
    for (const auto& part : parts) result.insert(result.end(), part.begin(), part.end());
    return result;
}
// Minimal but structurally valid MP4 audio file with one sound track.
void write_mp4(const std::filesystem::path& file, std::string_view brand, std::uint32_t seconds) {
    Bytes ftyp_payload(16, 0);
    std::copy(brand.begin(), brand.end(), ftyp_payload.begin());
    std::copy_n("M4A ", 4, ftyp_payload.begin() + 8);
    const auto ftyp = box("ftyp", ftyp_payload);
    Bytes mvhd(100, 0);
    be32_into(mvhd, 12, 44100);
    be32_into(mvhd, 16, 44100 * seconds);
    Bytes mdhd(24, 0);
    be32_into(mdhd, 12, 44100);
    be32_into(mdhd, 16, 44100 * seconds);
    Bytes hdlr(24, 0);
    std::copy_n("soun", 4, hdlr.begin() + 8);
    Bytes stsd(44, 0);
    be32_into(stsd, 4, 1);
    be32_into(stsd, 8, 36);
    std::copy_n("mp4a", 4, stsd.begin() + 12);
    stsd[22] = 0; stsd[23] = 1;
    stsd[32] = 0; stsd[33] = 2;
    stsd[34] = 0; stsd[35] = 16;
    be32_into(stsd, 40, 44100U << 16);
    const auto stbl = box("stbl", box("stsd", stsd));
    const auto minf = box("minf", stbl);
    const auto mdia = box("mdia", concat({box("mdhd", mdhd), box("hdlr", hdlr), minf}));
    const auto moov = box("moov", concat({box("mvhd", mvhd), box("trak", mdia)}));
    Bytes mdat_payload(1000, 0x55);
    const auto mdat = box("mdat", mdat_payload);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create test MP4");
    const auto all = concat({ftyp, moov, mdat});
    out.write(reinterpret_cast<const char*>(all.data()), static_cast<std::streamsize>(all.size()));
}
Bytes database_with_track(const std::string& location) {
    auto track = header("mhit", 212);
    put(track, 16, 1);
    put(track, 208, 1);
    auto with_metadata = concat({track, write_mhod_text(1, "Existing"), write_mhod_text(2, location)});
    put(with_metadata, 8, with_metadata.size());
    put(with_metadata, 12, 2);
    auto list = header("mhlt", 12);
    put(list, 8, 1);
    auto tracks = concat({list, with_metadata});
    auto dataset = header("mhsd", 16);
    put(dataset, 12, 1);
    dataset.insert(dataset.end(), tracks.begin(), tracks.end());
    put(dataset, 8, dataset.size());
    auto root = header("mhbd", 244);
    put(root, 12, 0); put(root, 16, 79); put(root, 20, 1);
    put(root, 24, 2000, 8); put(root, 32, 2, 2); put(root, 36, 3000, 8);
    root.insert(root.end(), dataset.begin(), dataset.end());
    put(root, 8, root.size());
    return root;
}
void checks() {
    Temporary temp;
    const auto device = temp.path / "device";
    std::filesystem::create_directories(device / "iPod_Control");

    const auto mp3 = temp.path / "a.mp3";
    write_mp3(mp3, 100, false);
    const auto facts = probe_media_file(mp3);
    require(facts.filetype == "mp3", "MP3 file type is wrong");
    require(facts.sample_rate_hz == 44100, "MP3 sample rate is wrong");
    require(std::abs(static_cast<int>(facts.duration_ms) - 2612) <= 3, "MP3 duration is wrong");
    require(facts.bitrate_kbps >= 126 && facts.bitrate_kbps <= 129, "MP3 bitrate is wrong");
    require(!facts.vbr, "Constant bitrate MP3 was reported as VBR");
    require(facts.size_bytes == 100 * 417, "MP3 size is wrong");

    const auto tagged = temp.path / "b.mp3";
    write_mp3(tagged, 100, true);
    const auto tagged_facts = probe_media_file(tagged);
    require(tagged_facts.duration_ms == facts.duration_ms, "ID3 tag changed the measured duration");
    require(tagged_facts.size_bytes == facts.size_bytes + 10, "ID3 tag size was not measured");

    const auto m4a = temp.path / "c.m4a";
    write_mp4(m4a, "M4A ", 3);
    const auto m4a_facts = probe_media_file(m4a);
    require(m4a_facts.filetype == "m4a", "M4A file type is wrong");
    require(m4a_facts.duration_ms == 3000, "M4A duration is wrong");
    require(m4a_facts.sample_rate_hz == 44100, "M4A sample rate is wrong");

    const auto m4b = temp.path / "d.m4b";
    write_mp4(m4b, "M4B ", 2);
    const auto m4b_facts = probe_media_file(m4b);
    require(m4b_facts.filetype == "m4b", "M4B file type is wrong");
    require(m4b_facts.duration_ms == 2000, "M4B duration is wrong");

    const auto empty = temp.path / "e.mp3";
    std::ofstream(empty, std::ios::binary).close();
    rejects([&] { probe_media_file(empty); }, "Empty media file was accepted");
    const auto unsupported = temp.path / "f.ogg";
    std::filesystem::copy_file(mp3, unsupported);
    rejects([&] { probe_media_file(unsupported); }, "Unsupported format was accepted");
    const auto truncated = temp.path / "g.mp3";
    {
        std::ofstream out(truncated, std::ios::binary);
        const std::array<char, 4> only_header{static_cast<char>(0xff), static_cast<char>(0xfb),
                                              static_cast<char>(0x90), 0x00};
        out.write(only_header.data(), 4);
    }
    rejects([&] { probe_media_file(truncated); }, "Header-only file was accepted");
    const auto noise = temp.path / "h.mp3";
    {
        std::ofstream out(noise, std::ios::binary);
        const std::array<char, 256> bytes{};
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    rejects([&] { probe_media_file(noise); }, "File without MPEG frames was accepted");
    rejects([&] { probe_media_file(temp.path / "missing.mp3"); }, "Missing file was accepted");

    const auto source = read_database(database_with_track(":iPod_Control:Music:F00:0000.mp3"));
    std::vector<TransferSource> requests(2);
    requests[0].file = mp3;
    requests[0].kind = MediaKind::music;
    requests[0].metadata.title = "Song";
    requests[1].file = m4b;
    requests[1].kind = MediaKind::audiobook;
    requests[1].metadata.title = "Book";
    requests[1].metadata.artist = "Narrator";
    std::vector<std::size_t> started;
    const auto report = [&](std::size_t index) { started.push_back(index); };
    const auto plan = plan_transfer(source, device, requests, {}, {}, report);
    require(started == std::vector<std::size_t>{0, 1}, "Probing did not report the current item");
    require(plan.entries.size() == 2, "Plan lost an input");
    // The fixture database already references F00:0000.mp3, so the allocator
    // must skip that name and continue the Fxx round robin.
    require(plan.entries[0].track.device_location == ":iPod_Control:Music:F01:0001.mp3",
        "Existing device path was reused or the round robin changed");
    require(plan.entries[1].track.device_location == ":iPod_Control:Music:F02:0002.m4b",
        "Second device path is wrong");
    require(plan.entries[0].track.filetype == "mp3" && plan.entries[0].track.size_bytes == facts.size_bytes &&
            plan.entries[0].track.duration_ms == facts.duration_ms &&
            plan.entries[0].track.bitrate_kbps == facts.bitrate_kbps,
        "Measured MP3 facts were not applied to the request");
    require(plan.entries[1].track.filetype == "m4b" && plan.entries[1].track.duration_ms == 2000,
        "Measured M4B facts were not applied to the request");
    require(plan.entries[0].track.kind == MediaKind::music &&
            plan.entries[1].track.kind == MediaKind::audiobook, "Media kind was not preserved");
    require(plan.required_bytes == facts.size_bytes + m4b_facts.size_bytes, "Required bytes are wrong");
    require(plan.available_bytes > 0 && plan.reserve_bytes == 64ULL * 1024 * 1024, "Space budget is wrong");

    const auto unindexed = device / "iPod_Control" / "Music" / "F01" / "0001.mp3";
    std::filesystem::create_directories(unindexed.parent_path());
    std::filesystem::copy_file(mp3, unindexed);
    const auto replanned = plan_transfer(source, device, requests);
    require(replanned.entries[0].device_location == ":iPod_Control:Music:F02:0002.mp3" &&
            replanned.entries[0].track.device_location == replanned.entries[0].device_location &&
            replanned.entries[1].device_location == ":iPod_Control:Music:F03:0003.m4b" &&
            std::filesystem::file_size(unindexed) == facts.size_bytes,
        "An unindexed device file was reused instead of taking the next free slot");

    rejects([&] { plan_transfer(source, temp.path / "missing-device", requests); },
        "Missing device root was accepted");
    const auto plain = temp.path / "plain";
    std::filesystem::create_directories(plain);
    rejects([&] { plan_transfer(source, plain, requests); }, "Directory without iPod_Control was accepted");
    auto tight = TransferLimits{};
    tight.free_space_reserve = plan.available_bytes + 1;
    rejects([&] { plan_transfer(source, device, requests, tight); }, "Insufficient free space was accepted");
    tight.free_space_reserve = std::numeric_limits<std::uintmax_t>::max();
    rejects([&] { plan_transfer(source, device, requests, tight); }, "Free-space calculation overflowed");
    tight.defer_space_check_until_staging = true;
    auto reviewed = plan_transfer(source, device, requests, tight);
    // Simulate a device that has room for only the second selection.
    reviewed.reserve_bytes = plan.reserve_bytes;
    reviewed.available_bytes = reviewed.reserve_bytes + m4b_facts.size_bytes;
    const auto reviewed_dir = temp.path / "reviewed";
    rejects([&] { stage_transfer(reviewed, reviewed_dir); }, "Deferred space check did not run");
    require(!std::filesystem::exists(reviewed_dir), "Insufficient space allowed staging to begin");
    reviewed.required_bytes -= reviewed.entries.front().facts.size_bytes;
    reviewed.entries.erase(reviewed.entries.begin());
    require(stage_transfer(reviewed, reviewed_dir).bytes == m4b_facts.size_bytes,
            "A skipped duplicate still used space in the final transfer budget");
    auto limited = TransferLimits{};
    limited.max_files = 1;
    rejects([&] { plan_transfer(source, device, requests, limited); }, "File count limit was ignored");
    auto byte_limit = TransferLimits{};
    byte_limit.max_total_bytes = plan.required_bytes;
    require(plan_transfer(source, device, requests, byte_limit).entries.size() == 2,
            "An exact fit was rejected");
    auto too_large = requests;
    too_large.push_back(requests.front());
    --byte_limit.max_total_bytes;
    started.clear();
    rejects([&] { plan_transfer(source, device, too_large, byte_limit, {}, report); },
            "Cumulative byte limit was ignored");
    require(started == std::vector<std::size_t>{0, 1},
            "Probing continued past the batch byte limit");
    // Without a title the plan falls back to the filename stem; explicit caller
    // values are never replaced by tag or filename data.
    auto untitled = requests;
    untitled[0].metadata.title.clear();
    untitled[0].metadata.artist = "Caller artist";
    const auto fallback = plan_transfer(source, device, untitled);
    require(fallback.entries[0].track.title == "a", "Filename fallback title is wrong");
    require(fallback.entries[0].track.artist == "Caller artist", "Explicit caller metadata was replaced");
    require(fallback.entries[0].track.filetype_description == "MPEG audio file",
        "Default format description is missing");

    // Real tags win over the filename; surrounding whitespace is normalized.
    const auto padded = temp.path / "padded.mp3";
    write_tagged_mp3(padded, "  Getaggter Titel  ");
    std::vector<TransferSource> tagged_request(1);
    tagged_request[0].file = padded;
    tagged_request[0].kind = MediaKind::music;
    const auto tagged_plan = plan_transfer(source, device, tagged_request);
    require(tagged_plan.entries[0].track.title == "Getaggter Titel",
        "Tag title was not used or not normalized");

    const auto staging = temp.path / "staging";
    started.clear();
    const auto staged = stage_transfer(plan, staging, {}, report);
    require(started == std::vector<std::size_t>{0, 1}, "Staging did not report the current item");
    require(staged.files.size() == 2, "Staging lost a file");
    std::error_code size_error;
    const auto staged_size = std::filesystem::file_size(staged.files[0], size_error);
    require(!size_error && staged_size == plan.entries[0].facts.size_bytes, "Staged MP3 size differs");
    require(staged.bytes == plan.required_bytes, "Staged byte count differs");
    rejects([&] { stage_transfer(plan, staging); }, "Non-empty staging directory was accepted");

    std::stop_source stop;
    stop.request_stop();
    const auto cancelled = temp.path / "cancelled";
    rejects([&] { stage_transfer(plan, cancelled, stop.get_token()); }, "Cancelled staging was accepted");
    require(!std::filesystem::exists(cancelled), "Cancelled staging left a directory behind");
}

void video_checks() {
    Temporary temp;
    const auto root = temp.path / "device";
    std::filesystem::create_directories(root / "iPod_Control");
    const auto database = read_database(database_with_track(":iPod_Control:Music:F00:OLD.mp3"));
    const auto file = std::filesystem::path(DEINTUNES_VIDEO_FIXTURE);
    const auto tags = read_media_tags(file);
    require(tags.show_name == "Video-Testreihe" && tags.tv_season == 2 && tags.tv_episode == 3,
            "The real video fixture lost TV metadata");
    TransferSource source{file, MediaKind::tv_show, {}};
    TransferLimits limits;
    limits.video = device_video_profile(*device_model("MB029"));
    const auto plan = plan_transfer(database, root, {&source, 1}, limits);
    require(plan.entries.size() == 1 && plan.entries[0].facts.duration_ms == 1000 &&
            plan.entries[0].facts.sample_rate_hz == 44100 &&
            plan.entries[0].track.season_number == 2 && plan.entries[0].track.episode_number == 3,
            "The real H.264/AAC episode was not measured and classified correctly");
    limits.video = device_video_profile(*device_model("MA002"));
    require(plan_transfer(database, root, {&source, 1}, limits).entries.size() == 1,
            "An original video iPod refused compatible Baseline Level 1.3");
    limits.video.reset();
    rejects([&] { plan_transfer(database, root, {&source, 1}, limits); },
            "A device without video support accepted the transfer");
    source.kind = MediaKind::music;
    rejects([&] { plan_transfer(database, root, {&source, 1}, limits); },
            "Video was transferred into the music destination");
    source.kind = MediaKind::movie;
    limits.video = device_video_profile(*device_model("MB029"));
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    Bytes original(static_cast<std::size_t>(input.tellg()));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(original.data()), static_cast<std::streamsize>(original.size()));
    require(bool(input), "Cannot read real video fixture");
    const auto offset = [&](const char* marker) {
        const auto found = std::search(original.begin(), original.end(), marker, marker + 4);
        require(found != original.end(), "Video regression marker is missing");
        return static_cast<std::size_t>(found - original.begin());
    };
    const auto avcc = offset("avcC"), stco = offset("stco");
    const auto reject_bytes = [&](Bytes bytes, const char* reason) {
        const auto invalid = temp.path / "invalid.mp4";
        std::ofstream out(invalid, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        TransferSource candidate{invalid, MediaKind::movie, {}};
        rejects([&] { plan_transfer(database, root, {&candidate, 1}, limits); }, reason);
    };
    auto invalid = original;
    invalid[avcc + 5] = 100; // High Profile cannot masquerade as Baseline.
    reject_bytes(std::move(invalid), "High Profile video was accepted");
    invalid = original;
    invalid[avcc + 7] = 51;
    reject_bytes(std::move(invalid), "A higher H.264 level was accepted");
    invalid = original;
    invalid[stco + 12] = 0xff;
    reject_bytes(std::move(invalid), "An MP4 chunk pointing outside media data was accepted");
    invalid = original;
    invalid.resize(invalid.size() - 100);
    reject_bytes(std::move(invalid), "Truncated media data was accepted");
    limits.video->width = 160;
    rejects([&] { plan_transfer(database, root, {&source, 1}, limits); }, "Oversized video was accepted");
    const auto staged = stage_transfer(plan, temp.path / "staged");
    require(staged.bytes == std::filesystem::file_size(file), "Video staging lost payload bytes");
}
} // namespace

int main() {
    try {
        checks();
        video_checks();
        std::cout << "Validated real MP3/MP4 probing, free-space budget, device path allocation "
                     "and staged copies\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
