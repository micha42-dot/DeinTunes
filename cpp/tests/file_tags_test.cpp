// SPDX-License-Identifier: MIT
// The tag writers next to a track edit: ID3v2.3 for MP3 and ilst atoms for MP4
// (application/jobs.py:1656-1800).
#include "file_tags.hpp"
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop::qt;

namespace {

using Bytes = std::vector<std::uint8_t>;

const Bytes k_audio{0xAA, 0xBB, 0xCC, 0xDD, 0xEE};

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

void append_le32(Bytes& bytes, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index)
        bytes.push_back(static_cast<std::uint8_t>(value >> (index * 8)));
}

void append_be32(Bytes& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value >> 24));
    bytes.push_back(static_cast<std::uint8_t>(value >> 16));
    bytes.push_back(static_cast<std::uint8_t>(value >> 8));
    bytes.push_back(static_cast<std::uint8_t>(value));
}

Bytes syncsafe(std::uint32_t value) {
    return {static_cast<std::uint8_t>((value >> 21) & 0x7F),
            static_cast<std::uint8_t>((value >> 14) & 0x7F),
            static_cast<std::uint8_t>((value >> 7) & 0x7F),
            static_cast<std::uint8_t>(value & 0x7F)};
}

// An ID3v2 frame: four-letter id, plain size, two flag bytes, payload.
Bytes frame(const char* id, const Bytes& payload) {
    Bytes bytes;
    for (const char* letter = id; *letter != '\0'; ++letter)
        bytes.push_back(static_cast<std::uint8_t>(*letter));
    append_le32(bytes, static_cast<std::uint32_t>(payload.size()));
    bytes.push_back(0);
    bytes.push_back(0);
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    return bytes;
}

Bytes id3_tag(std::uint8_t version, const std::vector<Bytes>& frames) {
    Bytes body;
    for (const auto& part : frames) body.insert(body.end(), part.begin(), part.end());
    Bytes bytes{'I', 'D', '3', version, 0, 0};
    const auto size = syncsafe(static_cast<std::uint32_t>(body.size()));
    bytes.insert(bytes.end(), size.begin(), size.end());
    bytes.insert(bytes.end(), body.begin(), body.end());
    return bytes;
}

Bytes with_audio(const Bytes& prefix) {
    Bytes bytes = prefix;
    bytes.insert(bytes.end(), k_audio.begin(), k_audio.end());
    return bytes;
}

void require_audio_intact(const Bytes& bytes, const std::string& where) {
    require(bytes.size() >= k_audio.size(), where + ": the file lost its audio");
    require(std::equal(k_audio.begin(), k_audio.end(), bytes.end() - k_audio.size()),
            where + ": the audio bytes changed");
}

// An MP4 atom: big-endian size including the header, the type, then the payload.
Bytes mp4_atom(const std::string& type, const Bytes& payload) {
    auto bytes = Bytes{};
    append_be32(bytes, static_cast<std::uint32_t>(8 + payload.size()));
    bytes.insert(bytes.end(), type.begin(), type.begin() + 4);
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    return bytes;
}

Bytes cat(const std::vector<Bytes>& parts) {
    Bytes all;
    for (const auto& part : parts) all.insert(all.end(), part.begin(), part.end());
    return all;
}

// ©nam and friends: the first byte is 0xA9, a single byte inside an atom.
std::string at_name(const char* rest) {
    std::string name(1, static_cast<char>(0xA9));
    name.append(rest);
    return name;
}

FileTagSet tag_set() {
    FileTagSet tags;
    tags.title = QStringLiteral("Song A");
    tags.artist = QStringLiteral("Artist A");
    tags.album = QStringLiteral("Album A");
    tags.album_artist = QStringLiteral("Album Artist A");
    tags.genre = QStringLiteral("Rock");
    tags.composer = QStringLiteral("Composer A");
    tags.comment = QStringLiteral("a comment");
    tags.year = 2001;
    tags.track_number = 3;
    tags.total_tracks = 12;
    tags.disc_number = 1;
    tags.total_discs = 2;
    return tags;
}

void id3_checks() {
    const auto tags = tag_set();

    // ── The tag set of a track comes from the editor's values. ──
    std::vector<TrackFieldValue> values;
    const auto add = [&values](const char* key, const QString& text) {
        TrackFieldValue value;
        value.key = QString::fromLatin1(key);
        value.text = text;
        value.present = !text.isEmpty();
        values.push_back(std::move(value));
    };
    add("Title", tags.title);
    add("Artist", tags.artist);
    add("Album", tags.album);
    add("Album Artist", tags.album_artist);
    add("Genre", tags.genre);
    add("Composer", tags.composer);
    add("Comment", tags.comment);
    add("year", QStringLiteral("2001"));
    add("track_number", QStringLiteral("3"));
    add("total_tracks", QStringLiteral("12"));
    add("disc_number", QStringLiteral("1"));
    add("total_discs", QStringLiteral("2"));
    const auto from_fields = file_tags_from_fields(values);
    require(!from_fields.empty(), "a filled tag set is not empty");
    require(from_fields.year == 2001 && from_fields.track_number == 3 &&
                from_fields.total_discs == 2,
            "the numbers are read");
    require(FileTagSet{}.empty(), "an empty tag set is empty");

    // ── A file without a tag gets one in front of its audio. ──
    const Bytes bare = with_audio({});
    const auto written = write_id3v2_tag(bare, tags);
    require(written.changed, "a bare file gets a tag");
    require(written.frames_written == 10, "the ten frames are written");
    require(written.frames_kept == 0, "a bare file has nothing to keep");
    require(written.bytes[0] == 'I' && written.bytes[1] == 'D' && written.bytes[2] == '3',
            "an ID3 header is written");
    require(written.bytes[3] == 3, "the tag is written as ID3v2.3");
    require_audio_intact(written.bytes, "a fresh tag");
    const auto frames = read_id3v2_text_frames(written.bytes);
    require(frames.at("TIT2") == QStringLiteral("Song A"), "the title round-trips");
    require(frames.at("TPE1") == QStringLiteral("Artist A"), "the artist round-trips");
    require(frames.at("TPE2") == QStringLiteral("Album Artist A"),
            "the album artist round-trips");
    require(frames.at("TCON") == QStringLiteral("Rock"), "the genre round-trips");
    require(frames.at("TCOM") == QStringLiteral("Composer A"), "the composer round-trips");
    require(frames.at("TYER") == QStringLiteral("2001"), "the year round-trips");
    require(frames.at("TRCK") == QStringLiteral("3/12"), "the track number carries its total");
    require(frames.at("TPOS") == QStringLiteral("1/2"), "the disc number carries its total");
    require(frames.at("COMM") == QStringLiteral("a comment"), "the comment round-trips");

    // ── An existing tag keeps the frames the port does not own. ──
    const Bytes foreign{0, 'd', 'e', 's', 'c', 0, 'v', 'a', 'l', 'u', 'e'};
    const Bytes existing = with_audio(id3_tag(3, {frame("TXXX", foreign)}));
    const auto rewritten = write_id3v2_tag(existing, tags);
    require(rewritten.frames_kept == 1, "the foreign frame is kept");
    const auto kept = read_id3v2_text_frames(rewritten.bytes);
    require(kept.count("TXXX") == 1, "the foreign frame survives");
    require(kept.at("TIT2") == QStringLiteral("Song A"), "the title is written next to it");
    require_audio_intact(rewritten.bytes, "a rewritten tag");

    const auto again = write_id3v2_tag(rewritten.bytes, tags);
    require(read_id3v2_text_frames(again.bytes).count("TIT2") == 1,
            "a second write keeps one title");
    require(again.frames_kept == 1, "a second write keeps the foreign frame");

    // ── Nothing to write and no tag leaves the file alone. ──
    const auto untouched = write_id3v2_tag(bare, FileTagSet{});
    require(!untouched.changed && untouched.bytes == bare, "an empty set writes nothing");

    // ── A tag the port cannot read is kept as it is. ──
    const Bytes legacy = with_audio(id3_tag(2, {frame("TT2", {0, 'O', 'l', 'd'})}));
    const auto preserved = write_id3v2_tag(legacy, tags);
    require(!preserved.changed && preserved.bytes == legacy, "an ID3v2.2 tag is left alone");
}


} // namespace

// ftyp, a moov with udta/meta/hdlr/ilst (one foreign atom) and an mdat.
Bytes mp4_file() {
    const Bytes foreign = mp4_atom("covr", {1, 2, 3, 4});
    const Bytes ilst = mp4_atom("ilst", foreign);
    const Bytes hdlr = mp4_atom("hdlr", Bytes(25, 0));
    const Bytes meta = mp4_atom("meta", cat({Bytes{0, 0, 0, 0}, hdlr, ilst}));
    const Bytes udta = mp4_atom("udta", meta);
    const Bytes moov = mp4_atom("moov", cat({mp4_atom("mvhd", Bytes(4, 0)), udta}));
    return cat({mp4_atom("ftyp", {'M', '4', 'A', ' ', 0, 0, 0, 0}), moov,
                mp4_atom("mdat", k_audio)});
}

void mp4_checks() {
    const auto tags = tag_set();
    const auto file = mp4_file();
    const auto written = write_mp4_tags(file, tags);
    require(written.changed, "an MP4 file gets its atoms");
    require(written.atoms_written == 10, "the ten atoms are written");
    require(written.bytes.size() > file.size(), "the metadata grows the file");
    require_audio_intact(written.bytes, "an MP4 tag");

    // A foreign atom survives the rewrite.
    const std::string covr("covr");
    require(std::search(written.bytes.begin(), written.bytes.end(), covr.begin(), covr.end()) !=
                written.bytes.end(),
            "the foreign atom is kept");

    const auto values = read_mp4_text_tags(written.bytes);
    require(values.at(at_name("nam")) == QStringLiteral("Song A"), "the title round-trips");
    require(values.at(at_name("ART")) == QStringLiteral("Artist A"), "the artist round-trips");
    require(values.at(at_name("alb")) == QStringLiteral("Album A"), "the album round-trips");
    require(values.at("aART") == QStringLiteral("Album Artist A"),
            "the album artist round-trips");
    require(values.at(at_name("gen")) == QStringLiteral("Rock"), "the genre round-trips");
    require(values.at(at_name("wrt")) == QStringLiteral("Composer A"),
            "the composer round-trips");
    require(values.at(at_name("day")) == QStringLiteral("2001"), "the year round-trips");
    require(values.at("trkn") == QStringLiteral("3/12"), "the track number carries its total");
    require(values.at("disk") == QStringLiteral("1/2"), "the disc number carries its total");
    require(values.at(at_name("cmt")) == QStringLiteral("a comment"), "the comment round-trips");

    // Writing again replaces the atoms instead of stacking them.
    const auto again = write_mp4_tags(written.bytes, tags);
    require(read_mp4_text_tags(again.bytes).at(at_name("nam")) == QStringLiteral("Song A"),
            "a second write keeps the title");

    // A container the port does not understand stays untouched.
    const Bytes no_moov =
        cat({mp4_atom("ftyp", {'M', '4', 'A', ' ', 0, 0, 0, 0}), mp4_atom("mdat", k_audio)});
    const auto refused = write_mp4_tags(no_moov, tags);
    require(!refused.changed && refused.note == "no moov atom",
            "a file without moov is refused");
    require(refused.bytes == no_moov, "a refused file stays as it is");

    const auto empty = write_mp4_tags(file, FileTagSet{});
    require(!empty.changed && empty.bytes == file, "an empty set writes nothing");
}

int main() {
    try {
        id3_checks();
        mp4_checks();
        std::cout << "Validated the tag writers: the tag set of a track, the ten ID3 frames "
                     "and their audio, the kept foreign frame, the MP4 ilst atoms with a "
                     "foreign atom, a repeated write and the untouched legacy containers\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

