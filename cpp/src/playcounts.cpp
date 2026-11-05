// SPDX-License-Identifier: MIT
// The iPod "Play Counts" file. Reference: itunesdb_parser/playcounts.py.
#include "deintunes/ipod/playcounts.hpp"
#include "deintunes/ipod/record_codec.hpp"
#include "binary.hpp"
#include <algorithm>
#include <fstream>
#include <limits>
#include <string_view>

namespace deintunes::ipod {
namespace {

constexpr std::size_t header_bytes = 16;

std::uint32_t word(std::span<const std::uint8_t> bytes, std::size_t at) {
    return detail::read_le<std::uint32_t>(bytes, at);
}

} // namespace

std::filesystem::path play_counts_path(const std::filesystem::path& device_root) {
    return device_root / "iPod_Control" / "iTunes" / "Play Counts";
}

std::optional<std::vector<PlayCountEntry>> parse_play_counts(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < header_bytes) return std::nullopt;
    if (std::string_view(reinterpret_cast<const char*>(bytes.data()), 4) != "mhdp") return std::nullopt;
    const auto header_length = word(bytes, 4);
    const auto entry_length = word(bytes, 8);
    const auto entry_count = word(bytes, 12);
    // A file shorter than its own header announces is truncated.
    const auto expected = static_cast<std::uint64_t>(header_length) +
                          static_cast<std::uint64_t>(entry_length) * entry_count;
    if (bytes.size() < expected) return std::nullopt;
    if (header_length < header_bytes) return std::nullopt;

    std::vector<PlayCountEntry> entries;
    entries.reserve(std::min<std::size_t>(entry_count, 100000));
    for (std::uint32_t index = 0; index < entry_count; ++index) {
        const auto offset = static_cast<std::size_t>(header_length) +
                            static_cast<std::size_t>(entry_length) * index;
        // entry_length 0 with entries announced: nothing to read, but never
        // read past the buffer either.
        if (offset + 4 > bytes.size()) return std::nullopt;
        PlayCountEntry entry;
        entry.play_count = word(bytes, offset);
        if (entry_length >= 8) entry.last_played_mac = word(bytes, offset + 4);
        if (entry_length >= 12) entry.bookmark_time = word(bytes, offset + 8);
        if (entry_length >= 16) {
            // 0 means "no user interaction" on the device, never "clear it".
            if (const auto raw_rating = word(bytes, offset + 12); raw_rating > 0)
                entry.rating = static_cast<int>(raw_rating);
        }
        if (entry_length >= 24) entry.skip_count = word(bytes, offset + 20);
        if (entry_length >= 28) entry.last_skipped_mac = word(bytes, offset + 24);
        entries.push_back(entry);
    }
    return entries;
}

std::optional<std::vector<PlayCountEntry>> read_play_counts(const std::filesystem::path& device_root,
                                                            std::uintmax_t max_bytes) {
    const auto file = play_counts_path(device_root);
    std::error_code ignored;
    if (!std::filesystem::is_regular_file(file, ignored)) return std::nullopt;
    if (std::filesystem::file_size(file, ignored) > max_bytes) return std::nullopt;
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) return std::nullopt;
    const auto end = input.tellg();
    if (end <= 0) return std::nullopt;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        return std::nullopt;
    return parse_play_counts(bytes);
}

PlayCountMerge merge_play_counts(std::span<const PlayCountEntry> entries,
                                 std::span<PlaybackCounters> tracks, const DeviceTimeContext& time) {
    PlayCountMerge result;
    const auto count = std::min(tracks.size(), entries.size());
    result.merged = count;
    for (std::size_t at = 0; at < count; ++at) {
        const auto& entry = entries[at];
        auto& track = tracks[at];
        // Play counts are additive; the secondary slot survives the device's own
        // Play Counts cleanup, so it grows by the same delta without ever being
        // folded into the main count a second time.
        track.recent_play_count = entry.play_count;
        track.play_count += entry.play_count;
        track.play_count_2 += entry.play_count;
        if (entry.play_count > 0) ++result.plays;

        track.recent_skip_count = entry.skip_count;
        track.skip_count += entry.skip_count;
        if (entry.skip_count > 0) ++result.skips;

        if (entry.rating >= 0 && track.rating != entry.rating) {
            track.app_rating = track.rating; // libgpod keeps the replaced value
            track.rating = entry.rating;
            ++result.ratings;
        }
        // The device always has the newest bookmark.
        if (entry.bookmark_time > 0) track.bookmark_time = entry.bookmark_time;

        if (entry.last_played_mac > 0) {
            const auto unix_time = entry.last_played_unix(time);
            if (unix_time > track.last_played) track.last_played = unix_time;
        }
        if (entry.last_skipped_mac > 0) {
            const auto unix_time = entry.last_skipped_unix(time);
            if (unix_time > track.last_skipped) track.last_skipped = unix_time;
        }
    }
    // Rows the file does not mention received no delta this session.
    for (std::size_t at = count; at < tracks.size(); ++at) {
        tracks[at].recent_play_count = 0;
        tracks[at].recent_skip_count = 0;
    }
    return result;
}

PlayCountCommitPlan plan_play_count_commit(const DatabaseContent& database,
                                           std::span<const PlayCountEntry> entries,
                                           const DeviceTimeContext& time, std::stop_token stop) {
    PlayCountCommitPlan plan;
    plan.entries = entries.size();
    for (const auto& entry : entries) plan.has_data |= entry.has_data();
    if (!plan.has_data) return plan;
    const auto count = std::min(database.tracks.size(), entries.size());
    std::vector<PlaybackCounters> counters(count);
    const auto unsigned_field = [&](const RecordIndex& record, std::string_view name) {
        const auto value = database.field(record, name);
        return value && std::holds_alternative<std::uint64_t>(*value)
            ? std::optional<std::uint64_t>(std::get<std::uint64_t>(*value))
            : std::nullopt;
    };
    for (std::size_t at = 0; at < count; ++at) {
        if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Play Count commit cancelled");
        const auto& record = database.tracks[at].chunk;
        auto& counter = counters[at];
        counter.play_count = static_cast<std::uint32_t>(unsigned_field(record, "play_count_1").value_or(0));
        counter.play_count_2 = static_cast<std::uint32_t>(unsigned_field(record, "play_count_2").value_or(0));
        counter.skip_count = static_cast<std::uint32_t>(unsigned_field(record, "skip_count").value_or(0));
        counter.bookmark_time = static_cast<std::uint32_t>(unsigned_field(record, "bookmark_time").value_or(0));
        counter.rating = static_cast<std::int32_t>(unsigned_field(record, "rating").value_or(0));
        // The database stores device Mac time; the counters work in unix seconds.
        const auto played = unsigned_field(record, "last_played").value_or(0);
        const auto skipped = unsigned_field(record, "last_skipped").value_or(0);
        counter.last_played = played ? std::max<std::int64_t>(0, time.mac_to_unix(static_cast<std::uint32_t>(played))) : 0;
        counter.last_skipped = skipped ? std::max<std::int64_t>(0, time.mac_to_unix(static_cast<std::uint32_t>(skipped))) : 0;
    }
    // The counters before the merge: only what the merge really changed may be
    // written, so an untouched timestamp never takes a conversion round trip.
    const auto before = counters;
    plan.merge = merge_play_counts(entries, counters, time);
    plan.replacements.reserve(count);
    for (std::size_t at = 0; at < count; ++at) {
        if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Play Count commit cancelled");
        const auto& row = database.tracks[at];
        const auto& counter = counters[at];
        const auto original = database.bytes({row.chunk.offset, row.chunk.total_length});
        auto record = read_record(original);
        // Only values the merge actually changed are written, so an untouched row
        // keeps every byte. A counter the record cannot hold is left alone: older
        // MHIT profiles have no skip/bookmark fields at all.
        const auto write = [&](std::string_view name, std::uint64_t value) {
            const auto current = unsigned_field(row.chunk, name);
            if (!current || *current == value) return;
            set_record_unsigned(record, name, value);
        };
        write("play_count_1", counter.play_count);
        write("play_count_2", counter.play_count_2);
        write("skip_count", counter.skip_count);
        write("bookmark_time", counter.bookmark_time);
        if (counter.rating >= 0 && counter.rating <= 100)
            write("rating", static_cast<std::uint64_t>(counter.rating));
        if (counter.app_rating && *counter.app_rating >= 0 && *counter.app_rating <= 100)
            write("app_rating", static_cast<std::uint64_t>(*counter.app_rating));
        // Unix seconds go back to device Mac time; a value outside the 32-bit
        // field is refused instead of being truncated silently.
        if (counter.last_played != before[at].last_played && counter.last_played > 0) {
            const auto mac = time.unix_to_mac(counter.last_played);
            if (mac > std::numeric_limits<std::uint32_t>::max())
                throw std::out_of_range("Played timestamp exceeds the device field");
            write("last_played", mac);
        }
        if (counter.last_skipped != before[at].last_skipped && counter.last_skipped > 0) {
            const auto mac = time.unix_to_mac(counter.last_skipped);
            if (mac > std::numeric_limits<std::uint32_t>::max())
                throw std::out_of_range("Skipped timestamp exceeds the device field");
            write("last_skipped", mac);
        }
        auto bytes = write_record(record);
        if (!std::equal(original.begin(), original.end(), bytes.begin(), bytes.end()))
            plan.replacements.push_back(RecordReplacement{row.chunk.offset, std::move(bytes)});
    }
    return plan;
}

} // namespace deintunes::ipod
