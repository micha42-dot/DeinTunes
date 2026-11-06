// SPDX-License-Identifier: MIT
// iPod library tag normalization: the rules of gui/widgets/ipodTagNormalizer.py
// applied to the tracks of a read-only database snapshot. Nothing here writes a
// device or a database file; the suggestion lists per-track edits and the applier
// in tag_normalizer_apply.hpp turns them into one in-memory database draft.
#pragma once
#include "deintunes/ipod/database_rewrite.hpp"
#include "deintunes/ipod/metadata.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace deintunes::desktop::qt {

// The metadata fields ipodTagNormalizer.py scans (_IPOD_TAG_SCAN_FIELDS).
// compilation_flag is the only non-text field; it is the MHIT header byte at
// offset 30 read as a bool (generated_fields.hpp "compilation_flag").
enum class TagField : std::uint8_t {
    title = 0, artist, album, album_artist, composer,
    sort_title, sort_artist, sort_album, sort_album_artist, sort_composer, sort_show,
    compilation_flag,
};

inline constexpr std::size_t k_tag_text_fields = 11;

// "Title", "Artist", ... — the dictionary keys the reference uses. The applier
// needs the MHOD type; compilation_flag has no MHOD type and returns 0.
std::string_view tag_field_key(TagField field) noexcept;
std::uint32_t tag_field_mhod_type(TagField field) noexcept;

// One scanned track in source order. Absent text stays "" because the reference's
// _clean_text(None) is also "": an absent field can never look dirty, and a rule
// that writes into an absent field simply authors a new MHOD.
struct TagScanTrack {
    ipod::RecordIndex chunk{};
    std::string title, artist, album, album_artist, composer;
    std::string sort_title, sort_artist, sort_album, sort_album_artist, sort_composer, sort_show;
    bool compilation_flag = false;
};

// Reads the 12 scanned fields of every track in source order. A field with two
// MHODs of the same type is ambiguous and stays empty instead of guessing, the
// same contract read_media_tags uses for its text lookups.
std::vector<TagScanTrack> read_tag_scan_tracks(const ipod::DatabaseContent& database);

// ipodTagNormalizer.py IpodTagProfile + ipod_tag_profile().
struct TagProfile {
    std::string label, detail;
    bool has_cover_flow = false, uses_sqlite_db = false;
    bool supports_album_artist_reliably = false, is_shuffle = false;
};
TagProfile ipod_tag_profile(std::string_view family, std::string_view generation,
                            bool uses_sqlite_db = false, bool is_shuffle = false);

// Text edits of one track. The flag edit is separate because the reference queues
// the integer 1 and compares it against a possibly boolean source value.
struct TagChanges {
    std::map<TagField, std::string> text;
    std::optional<bool> compilation_flag;
    bool empty() const noexcept { return text.empty() && !compilation_flag; }
    std::size_t size() const noexcept { return text.size() + (compilation_flag ? 1U : 0U); }
};

// ipodTagNormalizer.py IpodLibraryTagSuggestion: edits keyed by the stable position
// in the scanned vector. Empty change sets never appear.
struct TagFixSuggestion {
    TagProfile profile;
    std::map<std::size_t, TagChanges> changes_by_index;
    std::vector<std::string> warnings;
    std::size_t changed_track_count() const noexcept { return changes_by_index.size(); }
    std::size_t changed_field_count() const noexcept;
};
TagFixSuggestion suggest_ipod_library_tag_fixes(std::span<const TagScanTrack> tracks,
                                                const TagProfile& profile);

// The write half: applies the edits of `suggestion` to `database` and returns one
// database draft. Each changed MHIT record is rewritten in place; an existing
// MHOD of the field's type is replaced, a missing one is appended, and the
// compilation flag becomes the MHIT header byte at offset 30. Records whose
// source offset is not a track of `database` are skipped instead of guessed.
// Nothing here writes a file or a device.
struct TagFixDraft {
    ipod::DatabaseRecordRewrite draft;
    std::size_t rewritten_records = 0;
};
TagFixDraft apply_ipod_tag_fixes(const ipod::DatabaseContent& database,
                                 std::span<const TagScanTrack> tracks,
                                 const TagFixSuggestion& suggestion);

// ipodTagNormalizer.py _clean_text: drop control characters, collapse whitespace,
// trim. Exposed because the applier and the tests need the same rule.
std::string clean_tag_text(std::string_view value);

} // namespace deintunes::desktop::qt
