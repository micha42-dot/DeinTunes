// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace deintunes::ipod {
enum class TimeContextSource { utc, database_header, device_preferences };
class DeviceTimeContext {
public:
    static DeviceTimeContext utc();
    static DeviceTimeContext fixed_offset(std::int32_t seconds, TimeContextSource source = TimeContextSource::database_header);
    static DeviceTimeContext named_zone(std::string_view name, TimeContextSource source = TimeContextSource::device_preferences);
    std::int32_t offset_at_unix(std::int64_t timestamp) const;
    std::int64_t mac_to_unix(std::uint32_t timestamp) const;
    std::uint32_t unix_to_mac(std::int64_t timestamp) const;
    TimeContextSource source() const noexcept { return source_; }
    const std::string& name() const noexcept { return name_; }
private:
    std::string name_ = "UTC";
    std::int32_t fixed_ = 0;
    bool named_ = false;
    std::size_t zone_index_ = 0;
    TimeContextSource source_ = TimeContextSource::utc;
};
DeviceTimeContext read_device_time_context(std::span<const std::uint8_t> preferences,
                                         std::optional<std::int32_t> database_offset = std::nullopt);
bool timezone_changed_since_database(const DeviceTimeContext& context, std::optional<std::int32_t> database_offset,
                                     std::int64_t now);
} // namespace deintunes::ipod
