// SPDX-License-Identifier: MIT
// The "add" counterpart of materialize_flat_playlist: a complete regular
// playlist row for tracks the device already holds. Format reference: the fresh
// MHYP template and the MHIP writer the retained authoring path uses.
#include "deintunes/ipod/playlist_authoring.hpp"
#include "deintunes/ipod/mhod_codec.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include "generated_authoring.hpp"
#include "binary.hpp"
#include "text.hpp"
#include <stdexcept>
#include <string_view>

namespace deintunes::ipod {
namespace {

constexpr std::uint32_t mhod_title = 1;
constexpr std::size_t max_text_bytes = 64U * 1024 * 1024;

void require_utf8(std::string_view value) {
    if (value.size() > 65536 || value.find('\0') != std::string_view::npos ||
        detail::decode_text({reinterpret_cast<const std::uint8_t*>(value.data()), value.size()},
                            true) != value)
        throw std::invalid_argument("New playlist text requires bounded, NUL-free UTF-8");
}

std::vector<std::uint8_t> strict_text(std::uint32_t type, std::string_view value) {
    require_utf8(value);
    auto bytes = write_mhod_text(type, value);
    if (!bytes.empty() &&
        detail::decode_text(std::span<const std::uint8_t>(bytes).subspan(
                                40, detail::read_le<std::uint32_t>(bytes, 28)),
                            false) != value)
        throw std::invalid_argument("New playlist text exceeds the device text budget");
    return bytes;
}

} // namespace

std::vector<std::uint8_t> author_new_playlist_row(const NewManagedPlaylist& playlist,
                                                  const NewPlaylistAuthoringOptions& options) {
    if (!playlist.playlist_id)
        throw std::invalid_argument("A new playlist needs a managed playlist id");
    if (playlist.title.empty())
        throw std::invalid_argument("A new playlist needs a title");
    if (playlist.tracks.empty() && !options.allow_empty)
        throw std::invalid_argument("A new playlist needs at least one track");
    for (const auto& track : playlist.tracks)
        if (!track.track_id)
            throw std::invalid_argument("A new playlist entry needs a device track id");

    RecordDocument row;
    row.header.assign(detail::fresh_playlist.begin(), detail::fresh_playlist.end());
    // The managed id doubles as the alias, exactly like the retained writer sets
    // it for a row it creates itself (media_addition.cpp:446-450).
    set_record_unsigned(row, "playlist_id", playlist.playlist_id);
    set_record_unsigned(row, "playlist_id_2", playlist.playlist_id);
    set_record_unsigned(row, "db_id_2", options.database_id);
    const auto timestamp = options.device_time.unix_to_mac(options.timestamp_unix);
    set_record_unsigned(row, "timestamp", timestamp);
    set_record_unsigned(row, "timestamp_2", timestamp);
    auto title = strict_text(mhod_title, playlist.title);
    if (title.size() > max_text_bytes)
        throw std::invalid_argument("New playlist title exceeds the text budget");
    row.metadata.push_back(std::move(title));
    row.metadata.emplace_back(detail::fresh_playlist_preferences.begin(),
                              detail::fresh_playlist_preferences.end());
    row.entries.reserve(playlist.tracks.size());
    for (std::size_t at = 0; at < playlist.tracks.size(); ++at) {
        PlaylistEntryValues entry;
        entry.track_id = playlist.tracks[at].track_id;
        entry.track_persistent_id = playlist.tracks[at].track_persistent_id;
        entry.position = static_cast<std::uint32_t>(at);
        row.entries.push_back(
            read_record(write_playlist_entry(entry, options.device_time)));
    }
    return write_record(row);
}

} // namespace deintunes::ipod
