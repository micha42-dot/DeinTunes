// SPDX-License-Identifier: MIT
#pragma once
#include "device_time.hpp"
#include "database.hpp"
#include <string_view>

namespace deintunes::ipod {
// An editable, owning snapshot of one MHIT/MHYP/MHIP/MHIA/MHII record.
// Construct on demand in a worker, not for every row displayed by the GUI.
struct RecordDocument {
    std::vector<std::uint8_t> header;
    std::vector<std::vector<std::uint8_t>> metadata;
    std::vector<RecordDocument> entries; // MHYP only, containing MHIP records
    std::vector<std::uint8_t> trailing_bytes;
    // Keep noncanonical/future string-count conventions on unchanged playlists.
    std::int32_t playlist_string_count_bias = 0;
};
RecordDocument read_record(std::span<const std::uint8_t> record);
std::vector<std::uint8_t> write_record(const RecordDocument& record);

// Raw device units; callers explicitly convert dates via DeviceTimeContext.
// Missing version-dependent fields, wrong field kinds and overflow are rejected.
// Structural counts are managed by write_record and cannot be set here.
void set_record_unsigned(RecordDocument& record, std::string_view name, std::uint64_t value);
void set_record_signed(RecordDocument& record, std::string_view name, std::int64_t value);
void set_record_float(RecordDocument& record, std::string_view name, float value);
void set_record_bytes(RecordDocument& record, std::string_view name, std::span<const std::uint8_t> value);

struct PlaylistEntryValues {
    std::uint32_t track_id = 0, position = 0, group_id = 0, podcast_group_flag = 0, group_id_ref = 0;
    std::int64_t timestamp_unix = 0;
    std::uint64_t track_persistent_id = 0, entry_persistent_id = 0;
};
std::vector<std::uint8_t> write_playlist_position(std::uint32_t position);
std::vector<std::uint8_t> write_playlist_entry(const PlaylistEntryValues& values,
                                             const DeviceTimeContext& time = DeviceTimeContext::utc());
} // namespace deintunes::ipod
