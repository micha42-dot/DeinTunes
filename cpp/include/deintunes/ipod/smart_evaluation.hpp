// SPDX-License-Identifier: MIT
#pragma once
#include "smart_playlist.hpp"
#include "device_time.hpp"
#include "metadata.hpp"
#include <stop_token>
#include <unordered_map>
#include <unordered_set>
#include <variant>

namespace deintunes::ipod {
using SmartValue = std::variant<std::string, std::uint64_t, std::int64_t, bool>;
class SmartTrack {
public:
    std::uint64_t track_id = 0; // Host persistent IDs may exceed device u32 IDs.
    std::uint64_t persistent_id = 0;
    void set_text(std::uint32_t field, std::string value);
    void set_number(std::uint32_t field, std::uint64_t value);
    void set_date(std::uint32_t field, std::int64_t unix_seconds);
    // Field 0x1d is the semantic "checked" value, NOT the inverted device flag.
    void set_boolean(std::uint32_t field, bool value);
    void mark_unavailable(std::uint32_t field);
    const SmartValue* get(std::uint32_t field) const;
    bool unavailable(std::uint32_t field) const;
    bool operator==(const SmartTrack&) const = default;
private:
    struct Field {
        std::uint32_t id;
        SmartValue value;
        bool operator==(const Field&) const = default;
    };
    std::vector<Field> fields_;
    std::vector<std::uint32_t> unavailable_;
    void assign(std::uint32_t field, SmartValue value);
};
using SmartMemberships = std::unordered_map<std::uint64_t, std::unordered_set<std::uint64_t>>;
enum class SmartSelectionOrder { device_preferences, longest_first };
struct SmartEvaluationOptions {
    explicit SmartEvaluationOptions(std::int64_t clock_unix) : now_unix(clock_unix) {}
    std::int64_t now_unix; // Capture one actual clock instant at job creation.
    DeviceTimeContext device_time = DeviceTimeContext::utc();
    const SmartMemberships* playlists = nullptr;
    std::optional<std::uint64_t> random_seed; // Absent: real system entropy.
    SmartSelectionOrder order = SmartSelectionOrder::device_preferences;
    std::uint64_t max_rule_evaluations = 20000000;
    std::stop_token stop;
};
// Pure computation: no I/O or mutation. Unknown rules, unavailable required
// fields and missing referenced playlists raise rather than inventing matches.
// Cancellation raises DatabaseErrorCode::cancelled, never an empty selection.
struct SmartSelection {
    std::vector<std::uint64_t> track_ids;
    std::uint64_t rule_evaluations = 0;
};
// Actual visited rule nodes, allowing a multi-playlist job to share one budget.
SmartSelection evaluate_smart_playlist_detailed(const SmartPreferences& preferences,
                                               const SmartRules& rules,
                                               std::span<const SmartTrack> tracks,
                                               const SmartEvaluationOptions& options);
std::vector<std::uint64_t> evaluate_smart_playlist(const SmartPreferences& preferences,
                                                 const SmartRules& rules,
                                                 std::span<const SmartTrack> tracks,
                                                 const SmartEvaluationOptions& options);
std::vector<SmartTrack> smart_tracks_from_database(const DatabaseContent& database,
                                                  const DeviceTimeContext& time,
                                                  std::stop_token stop = {});
SmartMemberships smart_memberships_from_database(const DatabaseContent& database, std::stop_token stop = {});
} // namespace deintunes::ipod
