// SPDX-License-Identifier: MIT
#pragma once
#include "database.hpp"
#include <array>
#include <string_view>

namespace deintunes::ipod {
struct SmartPreferences {
    std::uint8_t live_update = 1, check_rules = 1, check_limits = 0, limit_type = 3, limit_sort = 2;
    std::uint32_t limit_value = 25;
    std::optional<std::uint8_t> match_checked_only = 0, reverse_sort = 0;
    std::vector<std::uint8_t> source_header, source_body;
};
struct SmartRule;
struct SmartRules {
    std::uint32_t version_word = 0x00010001, conjunction = 0;
    std::array<std::uint8_t, 136> source_header{};
    std::vector<SmartRule> rules;
    std::vector<std::uint8_t> trailing_bytes;
};
struct SmartRule {
    std::uint32_t field = 2, action = 0x01000002, marker = 0;
    std::array<std::uint8_t, 40> opaque_header{};
    std::vector<std::uint8_t> payload;
    std::optional<SmartRules> group;
};
struct SmartRuleDocument {
    SmartRules root;
    std::vector<std::uint8_t> source_header;
};
struct SmartNumericValue {
    std::uint64_t from_value = 0, from_units = 0, to_value = 0, to_units = 0;
    std::int64_t from_date = 0, to_date = 0;
    std::array<std::uint32_t, 5> opaque{};
};
SmartPreferences read_smart_preferences(std::span<const std::uint8_t> mhod);
SmartRuleDocument read_smart_rules(std::span<const std::uint8_t> mhod);
std::vector<std::uint8_t> write_smart_preferences(const SmartPreferences& value);
std::vector<std::uint8_t> write_smart_rules(const SmartRuleDocument& value);
std::optional<std::string> smart_rule_text(const SmartRule& value);
std::optional<SmartNumericValue> smart_rule_numeric(const SmartRule& value);
void set_smart_rule_text(SmartRule& rule, std::string_view utf8);
// Performs the same relative-date identifier normalization as the Python writer.
void set_smart_rule_numeric(SmartRule& rule, SmartNumericValue value);
} // namespace deintunes::ipod
