// SPDX-License-Identifier: MIT
#include "deintunes/ipod/device_time.hpp"
#include "deintunes/ipod/smart_playlist.hpp"
#include <functional>
#include <iostream>
#include <limits>

using namespace deintunes::ipod;
using Bytes = std::vector<std::uint8_t>;
namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
template<class Error, class Operation> void rejects(Operation operation, const char* message) {
    try { operation(); }
    catch (const Error&) { return; }
    throw std::runtime_error(message);
}
void put32(Bytes& bytes, std::size_t at, std::uint32_t value, bool big = false) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> ((big ? 3 - i : i) * 8));
}
void clock_checks() {
    const auto utc = DeviceTimeContext::utc();
    require(utc.unix_to_mac(0) == 0 && utc.mac_to_unix(0) == 0, "Missing date sentinel lost");
    require(utc.mac_to_unix(1) == -2082844799LL, "Earliest device date lost");
    require(utc.unix_to_mac(2212122495LL) == 0xffffffffU, "Final device date lost");
    rejects<std::out_of_range>([&] { utc.unix_to_mac(2212122496LL); }, "Device date overflow accepted");
    rejects<std::out_of_range>([&] { utc.unix_to_mac(std::numeric_limits<std::int64_t>::max()); }, "Signed date overflow accepted");
    for (const auto offset : {-86399, -12600, 0, 20700, 86399}) {
        const auto fixed = DeviceTimeContext::fixed_offset(offset);
        require(fixed.mac_to_unix(fixed.unix_to_mac(1700000000)) == 1700000000, "Fixed offset roundtrip differs");
    }
    rejects<std::invalid_argument>([] { DeviceTimeContext::fixed_offset(86400); }, "Invalid offset accepted");
    rejects<std::invalid_argument>([] { DeviceTimeContext::named_zone("No/Such_Zone"); }, "Unknown timezone invented");
    const auto berlin = DeviceTimeContext::named_zone("Europe/Berlin");
    require(berlin.offset_at_unix(1774745999) == 3600 && berlin.offset_at_unix(1774746000) == 7200, "Spring transition differs");
    require(berlin.offset_at_unix(1792889999) == 7200 && berlin.offset_at_unix(1792890000) == 3600, "Autumn transition differs");
    require(berlin.mac_to_unix(3857596200U) == 1774747800, "Nonexistent local time interpretation differs");
    require(berlin.mac_to_unix(3875740200U) == 1792888200, "Ambiguous local time fold differs");
    const auto greenland = DeviceTimeContext::named_zone("America/Godthab");
    require(greenland.mac_to_unix(greenland.unix_to_mac(1698541201)) == 1698537601, "TZif/POSIX boundary differs");
    Bytes preferences(2892);
    preferences[0xb10] = 25;
    const auto device = read_device_time_context(preferences, 0);
    require(device.source() == TimeContextSource::device_preferences && device.offset_at_unix(1700000000) == 3600, "Device preferences ignored");
    require(timezone_changed_since_database(device, 0, 1700000000), "Changed device clock ignored");
    require(!timezone_changed_since_database(utc, 3600, 1700000000), "Fallback clock treated as device change");
    require(read_device_time_context({}, 20700).offset_at_unix(1700000000) == 20700, "Database fallback lost");
}
SmartRule nested(SmartRules group) {
    SmartRule rule;
    rule.field = 0; rule.action = 1; rule.marker = 0x01000000;
    rule.group = std::move(group);
    return rule;
}
void smart_checks() {
    auto bytes = write_smart_preferences({});
    auto preferences = read_smart_preferences(bytes);
    require(bytes == write_smart_preferences(preferences), "Preference bytes changed on roundtrip");
    preferences.limit_value = 1234;
    require(read_smart_preferences(write_smart_preferences(preferences)).limit_value == 1234, "Preference edit lost");
    bytes[24] = 0xff; bytes.back() = 0xa5;
    require(write_smart_preferences(read_smart_preferences(bytes)) == bytes, "Opaque preference bytes lost");
    for (std::size_t n = 0; n < 36; ++n) {
        Bytes prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(n));
        if (n >= 12) put32(prefix, 8, static_cast<std::uint32_t>(n));
        rejects<DatabaseError>([&] { read_smart_preferences(prefix); }, "Truncated preferences accepted");
    }
    SmartRule title;
    set_smart_rule_text(title, "Gr\xc3\xbc\xc3\x9f" "e \xf0\x9f\x8e\xa7");
    SmartRule date;
    date.field = 0x10; date.action = 0x200;
    SmartNumericValue number;
    number.from_value = 7 * 86400; number.from_units = 86400; number.opaque[4] = 0xaabbccdd;
    set_smart_rule_numeric(date, number);
    const auto numeric = *smart_rule_numeric(date);
    require(numeric.from_date == -7 && numeric.from_value == 0x2dae2dae2dae2daeULL, "Relative date normalization differs");
    SmartRuleDocument document;
    document.root.rules = {title, nested(SmartRules{}), date};
    document.root.rules[1].group->rules = {title};
    document.root.rules[1].opaque_header[39] = 0xa5;
    document.root.trailing_bytes = {1, 2, 3};
    bytes = write_smart_rules(document);
    auto parsed = read_smart_rules(bytes);
    require(write_smart_rules(parsed) == bytes, "Nested rules or opaque bytes changed");
    require(smart_rule_text(parsed.root.rules[0]) == smart_rule_text(title), "Unicode smart text lost");
    require(smart_rule_numeric(parsed.root.rules[2])->opaque[4] == 0xaabbccdd, "Numeric opaque field lost");
    require(!smart_rule_numeric(title) && !smart_rule_text(date), "Smart rule type invented");
    rejects<std::invalid_argument>([&] { set_smart_rule_text(date, "invalid"); }, "Numeric rule accepted text");
    auto broken = bytes;
    put32(broken, 24 + 8, 0xffffffff, true);
    rejects<DatabaseError>([&] { read_smart_rules(broken); }, "Impossible smart count accepted");
    broken = bytes; put32(broken, 24 + 136 + 52, 0xffffffff, true);
    rejects<DatabaseError>([&] { read_smart_rules(broken); }, "Oversize smart payload accepted");
    document.root.rules = {date}; document.root.trailing_bytes.clear();
    bytes = write_smart_rules(document);
    for (std::size_t n = 0; n < bytes.size(); ++n) {
        Bytes prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(n));
        if (n >= 12) put32(prefix, 8, static_cast<std::uint32_t>(n));
        rejects<DatabaseError>([&] { read_smart_rules(prefix); }, "Truncated rule accepted");
    }
    // Assemble a deeply nested input independently of the guarded writer.
    Bytes body(136); body[0] = 'S'; body[1] = 'L'; body[2] = 's'; body[3] = 't';
    for (unsigned i = 0; i < 34; ++i) {
        Bytes outer(192); outer[0] = 'S'; outer[1] = 'L'; outer[2] = 's'; outer[3] = 't';
        put32(outer, 8, 1, true); put32(outer, 140, 1, true); put32(outer, 144, 0x01000000, true);
        put32(outer, 188, static_cast<std::uint32_t>(body.size()), true);
        outer.insert(outer.end(), body.begin(), body.end()); body = std::move(outer);
    }
    bytes.resize(24); bytes.insert(bytes.end(), body.begin(), body.end()); put32(bytes, 8, static_cast<std::uint32_t>(bytes.size()));
    rejects<DatabaseError>([&] { read_smart_rules(bytes); }, "Read nesting limit ignored");
    for (unsigned i = 0; i < 34; ++i) {
        SmartRules outer; outer.rules.push_back(nested(std::move(document.root))); document.root = std::move(outer);
    }
    rejects<DatabaseError>([&] { write_smart_rules(document); }, "Write nesting limit ignored");
    document = {}; document.root.rules.resize(100001);
    rejects<DatabaseError>([&] { write_smart_rules(document); }, "Write node limit ignored");
    document = {}; document.root.trailing_bytes.resize(16 * 1024 * 1024);
    rejects<DatabaseError>([&] { write_smart_rules(document); }, "Write blob budget ignored");
}
}
int main() {
    try {
        clock_checks(); smart_checks();
        std::cout << "Validated device dates, clock transitions, smart rule edits, preservation and resource limits\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
