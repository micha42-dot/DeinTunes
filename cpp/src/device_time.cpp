// SPDX-License-Identifier: MIT
#include "deintunes/ipod/device_time.hpp"
#include "binary.hpp"
#include "generated_timezones.hpp"
#include <algorithm>
#include <bit>
#include <iterator>
#include <limits>
#include <stdexcept>

namespace deintunes::ipod {
namespace {
constexpr std::int64_t epoch_offset = 2082844800LL;
const detail::ZoneDefinition& zone_for(std::string_view name) {
    const auto zones = std::span{detail::zone_definitions};
    const auto found = std::lower_bound(zones.begin(), zones.end(), name,
        [](const auto& zone, auto key) { return zone.name < key; });
    if (found != zones.end() && found->name == name) return *found;
    throw std::invalid_argument("Unknown bundled device timezone");
}
}
DeviceTimeContext DeviceTimeContext::utc() { return {}; }
DeviceTimeContext DeviceTimeContext::fixed_offset(std::int32_t seconds, TimeContextSource source) {
    if (seconds <= -86400 || seconds >= 86400) throw std::invalid_argument("UTC offset must be within 24 hours");
    DeviceTimeContext result;
    result.fixed_ = seconds; result.source_ = source;
    result.name_ = "UTC" + std::string(seconds >= 0 ? "+" : "") + std::to_string(seconds);
    return result;
}
DeviceTimeContext DeviceTimeContext::named_zone(std::string_view name, TimeContextSource source) {
    for (const auto& alias : detail::zone_aliases) if (alias.alias == name) { name = alias.zone; break; }
    const auto& zone = zone_for(name);
    DeviceTimeContext result;
    result.name_ = name; result.named_ = true; result.source_ = source;
    result.zone_index_ = static_cast<std::size_t>(&zone - std::begin(detail::zone_definitions));
    return result;
}
std::int32_t DeviceTimeContext::offset_at_unix(std::int64_t timestamp) const {
    if (!named_) return fixed_;
    if (timestamp < detail::zone_start || timestamp >= detail::zone_end)
        throw std::out_of_range("Timestamp outside bundled iPod timezone domain");
    const auto& zone = detail::zone_definitions[zone_index_];
    const auto found = std::upper_bound(zone.transitions.begin(), zone.transitions.end(), timestamp,
        [](auto at, const auto& transition) { return at < transition.at; });
    return found == zone.transitions.begin() ? zone.initial : (found - 1)->offset;
}
std::int64_t DeviceTimeContext::mac_to_unix(std::uint32_t timestamp) const {
    if (timestamp == 0) return 0;
    const auto local = static_cast<std::int64_t>(timestamp) - epoch_offset;
    auto offset = fixed_;
    if (named_) {
        const auto& zone = detail::zone_definitions[zone_index_];
        const auto found = std::upper_bound(zone.local_transitions.begin(), zone.local_transitions.end(), local,
            [](auto at, const auto& transition) { return at < transition.at; });
        offset = found == zone.local_transitions.begin() ? zone.local_initial : (found - 1)->offset;
    }
    return local - offset;
}
std::uint32_t DeviceTimeContext::unix_to_mac(std::int64_t timestamp) const {
    if (timestamp <= 0) return 0;
    if (timestamp > static_cast<std::int64_t>(std::numeric_limits<std::uint32_t>::max()) - epoch_offset + 86400)
        throw std::out_of_range("Unix timestamp exceeds the iPod u32 date range");
    const auto encoded = timestamp + epoch_offset + offset_at_unix(timestamp);
    if (encoded <= 0 || encoded > std::numeric_limits<std::uint32_t>::max())
        throw std::out_of_range("Device date exceeds the iPod u32 date range");
    return static_cast<std::uint32_t>(encoded);
}
DeviceTimeContext read_device_time_context(std::span<const std::uint8_t> preferences,
                                         std::optional<std::int32_t> database_offset) {
    using detail::read_le;
    const auto source = TimeContextSource::device_preferences;
    if (preferences.size() == 2892) {
        const auto raw = std::bit_cast<std::int16_t>(read_le<std::uint16_t>(preferences, 0xb10));
        if (raw >= 0 && raw <= 48)
            return DeviceTimeContext::fixed_offset(((raw - 0x19) >> 1) * 3600 + (raw & 1 ? 3600 : 0), source);
    } else if (preferences.size() == 2924) {
        const auto raw = std::bit_cast<std::int16_t>(read_le<std::uint16_t>(preferences, 0xb22));
        return DeviceTimeContext::fixed_offset(raw * 60 - 8 * 3600, source);
    } else if (preferences.size() == 2952 || preferences.size() == 2956 || preferences.size() == 2960) {
        const auto city = read_le<std::uint16_t>(preferences, 0xb70);
        for (const auto& entry : detail::city_zones)
            if (entry.city == city) return DeviceTimeContext::named_zone(entry.zone, source);
    }
    return database_offset ? DeviceTimeContext::fixed_offset(*database_offset) : DeviceTimeContext::utc();
}
bool timezone_changed_since_database(const DeviceTimeContext& context, std::optional<std::int32_t> database_offset,
                                     std::int64_t now) {
    return database_offset && context.source() == TimeContextSource::device_preferences &&
           context.offset_at_unix(now) != *database_offset;
}
} // namespace deintunes::ipod
