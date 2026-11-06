// SPDX-License-Identifier: MIT
// The file tags the reference writes next to a track edit. Reference:
// application/jobs.py:1656-1760, which sets TIT2/TPE1/TALB/TPE2/TCON/TCOM/TDRC/
// TRCK/TPOS/COMM through mutagen for mp3, aif, aiff and wav.
//
// The port writes ID3v2.3 itself and nothing else: an existing tag is rewritten
// in place, unknown frames are kept, and the audio data is never touched. MP4
// (the reference's second branch) is not ported.
#pragma once
#include "track_editor.hpp"
#include <QString>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace deintunes::desktop::qt {

// The ten values the reference copies into the file. Zero/empty means "the
// reference would not write this frame".
struct FileTagSet {
    QString title, artist, album, album_artist, genre, composer, comment;
    std::uint32_t year = 0;
    std::uint32_t track_number = 0, total_tracks = 0;
    std::uint32_t disc_number = 0, total_discs = 0;
    bool empty() const noexcept;
};

// The tag set of a track from the editor's field values. Only the fields the
// reference writes reach it; the numbers come from the same rendered text.
FileTagSet file_tags_from_fields(const std::vector<TrackFieldValue>& values);

struct FileTagWriteResult {
    std::vector<std::uint8_t> bytes;
    bool changed = false;
    // Frames this write produced and frames of the old tag it left alone.
    std::size_t frames_written = 0;
    std::size_t frames_kept = 0;
};

// Replaces the tag of an mp3/wav/aiff file: the ID3v2 header at the start is
// rewritten (or added), the audio bytes behind it stay byte-identical. Text is
// written as UTF-16 with a byte order mark (encoding byte 1), which every
// iPod-era player reads; the reference asks mutagen for UTF-8 instead.
FileTagWriteResult write_id3v2_tag(std::span<const std::uint8_t> file,
                                   const FileTagSet& tags);

// The text frames of the tag at the start of `file`, keyed by frame id. Used by
// the tests and by nothing else yet: the port reads its tags from the database.
std::map<std::string, QString> read_id3v2_text_frames(std::span<const std::uint8_t> file);

struct Mp4TagWriteResult {
    std::vector<std::uint8_t> bytes;
    bool changed = false;
    std::size_t atoms_written = 0;
    // Why nothing was written, e.g. a container the port does not understand.
    std::string note;
};

// Replaces the metadata of an MP4/M4A/M4V file: the atoms under
// moov/udta/meta/ilst are rewritten, the media data behind them is untouched.
// The reference does the same through mutagen (jobs.py:1749-1800).
Mp4TagWriteResult write_mp4_tags(std::span<const std::uint8_t> file, const FileTagSet& tags);

// The ilst values of the file, keyed by atom name. Used by the tests.
std::map<std::string, QString> read_mp4_text_tags(std::span<const std::uint8_t> file);

} // namespace deintunes::desktop::qt
