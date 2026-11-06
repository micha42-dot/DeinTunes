// SPDX-License-Identifier: MIT
#include "track_field_help.hpp"

#include "track_editor.hpp"

#include <map>
#include <string>

namespace deintunes::desktop::qt {
namespace {

// _FIELD_HELP (trackEditorDialog.py:626-696), verbatim. "play_count_2" is German
// in the reference and stays German.
const std::map<std::string_view, const char*> k_help = {
    {"Title", "MHOD type 1. The display name shown by the iPod."},
    {"Artist", "MHOD type 4. Primary track artist."},
    {"Album", "MHOD type 3. Album title used for grouping."},
    {"Album Artist", "MHOD type 22. Album-level artist used by newer iTunes databases."},
    {"Genre", "MHOD type 5. Genre string used by the iPod browser."},
    {"Composer", "MHOD type 12. Composer metadata."},
    {"Grouping", "MHOD type 13. Grouping/work text."},
    {"eq_setting", "MHOD type 7. iTunes equalizer preset name."},
    {"Sort Title", "Sort override for title/name (MHOD type 27). Accepts legacy Sort Name on import."},
    {"Sort Artist", "Sort override for artist."},
    {"Sort Album", "Sort override for album."},
    {"Sort Album Artist", "Sort override for album artist."},
    {"Sort Composer", "Sort override for composer."},
    {"Sort Show", "Sort override for TV show."},
    {"Location", "iPod-internal file path. Changing it would require moving the media file too."},
    {"filetype", "File format/description used when the database is written."},
    {"rating", "iPod star rating stored as 0-100 in 20-point steps."},
    {"checked_flag", "Inverted iPod value: 0 means checked and 1 means unchecked. This is the iTunes checkbox state and does not control normal playback."},
    {"explicit_flag", "Content advisory: 0 none, 1 explicit, 2 clean."},
    {"not_played_flag", "Podcast-style played marker. 2 marks an item unplayed."},
    {"volume", "Signed per-track volume adjustment. Valid range is -255 to +255."},
    {"start_time", "Playback start offset in milliseconds."},
    {"stop_time", "Playback stop offset in milliseconds."},
    {"bookmark_time", "Resume/bookmark position in milliseconds."},
    {"sound_check", "ReplayGain/iTunes sound check normalization value."},
    {"media_type", "iPod media-kind bitfield that controls music/video/podcast/audiobook placement."},
    {"use_podcast_now_playing_flag", "Podcast display flag. libgpod treats 1 and 2 as podcast-style values."},
    {"has_artwork", "Not a plain boolean: libgpod writes 1 for artwork present and 2 for none."},
    {"artwork_id_ref", "Reference into ArtworkDB. It must match generated artwork entries."},
    {"gapless_track_flag", "Marks the track as having gapless playback data."},
    {"gapless_album_flag", "Marks the album as gapless."},
    {"gapless_audio_payload_size", "Raw gapless encoder-delay payload size."},
    {"pregap", "Raw encoder pregap sample count."},
    {"postgap", "Raw encoder padding/postgap sample count."},
    {"sample_count", "Total decoded sample count."},
    {"date_added", "When the item was added to the iPod library. Stored as a Unix timestamp and shown here as local date/time."},
    {"last_modified", "Source file modification date. Stored as a Unix timestamp and shown here as local date/time."},
    {"date_released", "Release date. Stored as a Unix timestamp and shown here as local date/time."},
    {"last_played", "Last play time. Stored as a Unix timestamp and shown here as local date/time."},
    {"last_skipped", "Last skip time. Stored as a Unix timestamp and shown here as local date/time."},
    {"date_added_to_itunes", "Original iTunes add date. Stored as a Unix timestamp and shown here as local date/time."},
    {"play_count_1", "Main play count stored in iTunesDB after Play Counts deltas are merged."},
    {"play_count_2", "Zusätzlicher Zähler aus der iPod-Datenbank. Wird zur Formatkompatibilität unverändert erhalten."},
    {"app_rating", "Application-computed/backup rating slot used by libgpod conventions."},
    {"store_track_id", "iTunes Store content identifier preserved from the database."},
    {"store_encoder_version", "iTunes Store encoder/version metadata preserved from the database."},
    {"store_artist_id", "iTunes Store artist identifier preserved from the database."},
    {"store_album_id", "iTunes Store album identifier preserved from the database."},
    {"store_content_flag", "iTunes Store content flag preserved from the database."},
    {"chapter_data", "MHOD type 17 chapter timeline. Edit chapter titles and start times; existing raw preamble fields are preserved."},

};

} // namespace
namespace {

// _READ_ONLY_REASON_BY_KEY (trackEditorDialog.py:698-706).
const std::map<std::string_view, const char*> k_read_only_reason = {
    {"Location", "the database path must match the actual file on the iPod"},
    {"filetype",
     "changing the codec marker without changing the file can make the track unplayable"},
    {"visible", "the writer currently always emits visible tracks"},
    {"play_count_2",
     "this is a device-format compatibility field and is preserved automatically"},
    {"has_artwork", "it is derived from ArtworkDB entries"},
};

} // namespace

QString track_field_help(std::string_view key) {
    const auto found = k_help.find(key);
    return found == k_help.end() ? QString{} : QString::fromUtf8(found->second);
}

QString track_field_read_only_reason(std::string_view key) {
    if (const auto found = k_read_only_reason.find(key); found != k_read_only_reason.end())
        return QString::fromUtf8(found->second);
    if (track_field_structural(key))
        return QStringLiteral("this is an unknown or raw structural MHIT field");
    const auto group = track_field_group(key);
    if (group == QStringLiteral("Identifiers") || group == QStringLiteral("Store") ||
        group == QStringLiteral("Artwork"))
        return QStringLiteral("it is generated or preserved by the database writer");
    if (track_field_read_only(key))
        return QStringLiteral("it is computed from the media file or another database");
    return QStringLiteral("this field is visible for inspection but is not safely editable yet");
}

QString track_field_tooltip(std::string_view key, bool editable) {
    const auto help = track_field_help(key);
    if (editable) return help;
    const auto reason = track_field_read_only_reason(key);
    const auto suffix = QStringLiteral("Read-only: ") + reason + QLatin1Char('.');
    return help.isEmpty() ? suffix : help + QLatin1Char('\n') + suffix;
}


} // namespace deintunes::desktop::qt
