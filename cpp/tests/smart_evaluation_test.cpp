// SPDX-License-Identifier: MIT
#include "deintunes/ipod/smart_evaluation.hpp"
#include <algorithm>
#include <iostream>
#include <limits>
#include <type_traits>

using namespace deintunes::ipod;
namespace {
using IDs = std::vector<std::uint64_t>;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class Error, class Operation> void rejects(Operation operation, const char* message) {
    try { operation(); } catch (const Error&) { return; }
    throw std::runtime_error(message);
}
SmartTrack track(std::uint64_t id, std::uint64_t length = 1000) {
    SmartTrack result; result.track_id = id; result.set_number(13, length); return result;
}
SmartRules numeric(std::uint32_t field, std::uint32_t action, SmartNumericValue value = {}) {
    SmartRule rule; rule.field = field; rule.action = action; set_smart_rule_numeric(rule, value);
    SmartRules result; result.rules.push_back(std::move(rule)); return result;
}
SmartRules text(std::string_view expected, std::uint32_t action = 0x01000001) {
    SmartRule rule; rule.field = 2; rule.action = action; set_smart_rule_text(rule, expected);
    SmartRules result; result.rules.push_back(std::move(rule)); return result;
}
SmartRules imported_relative(SmartNumericValue value) {
    auto rules = numeric(16, 0x200, value);
    // Authors normalize positive relative amounts to negative. Imported payloads
    // may still contain positive signed amounts; evaluate their actual bytes.
    for (unsigned i = 0; i < 8; ++i)
        rules.rules[0].payload[8 + i] = static_cast<std::uint8_t>(static_cast<std::uint64_t>(value.from_date) >> (8 * (7 - i)));
    return rules;
}
SmartRules nested(SmartRules inner) {
    SmartRule rule; rule.field = 0; rule.action = 1; rule.marker = 0x01000000; rule.group = std::move(inner);
    SmartRules result; result.rules.push_back(std::move(rule)); return result;
}
void string_checks() {
    std::vector<SmartTrack> rows{track(1), track(2), track(3), track(4)};
    rows[0].set_text(2, "Stra\xc3\x9f" "e"); rows[1].set_text(2, "\xc3\xa9");
    rows[2].set_text(2, "e\xcc\x81"); rows[3].set_text(2, "The Alpha");
    const SmartPreferences prefs; const SmartEvaluationOptions options{0};
    require(evaluate_smart_playlist(prefs, text("STRASSE"), rows, options) == IDs{1}, "Unicode casefold failed");
    require(evaluate_smart_playlist(prefs, text("\xc3\xa9"), rows, options) == IDs{2}, "Smart rules incorrectly use NFKD");
    require(evaluate_smart_playlist(prefs, text("Alpha"), rows, options).empty(), "Smart rules incorrectly strip articles");
    rows[0].mark_unavailable(2);
    rejects<std::invalid_argument>([&] { evaluate_smart_playlist(prefs, text(""), rows, options); }, "Unavailable source text was treated as empty");
    rows[0].set_text(2, "Restored");
    require(!rows[0].unavailable(2), "Setter did not restore field availability");
    rejects<std::invalid_argument>([&] { rows[0].set_number(2, 42); }, "Wrong field type accepted");
    rejects<DatabaseError>([&] { rows[0].set_text(2, std::string(65537, 'x')); }, "Track text budget ignored");
    require(std::get<std::string>(*rows[0].get(2)) == "Restored", "Failed setter changed input");
}
void date_and_number_checks() {
    const auto maximum = std::numeric_limits<std::uint64_t>::max();
    const auto minimum = std::numeric_limits<std::int64_t>::min();
    const auto latest = std::numeric_limits<std::int64_t>::max();
    std::vector<SmartTrack> rows{track(1), track(2), track(3)};
    rows[0].set_number(22, maximum); rows[1].set_number(22, 1);
    const SmartPreferences prefs; SmartEvaluationOptions options{0};
    require(evaluate_smart_playlist(prefs, numeric(22, 1, {maximum}), rows, options) == IDs{1}, "u64 play count was truncated");
    SmartNumericValue range; range.from_value = maximum; range.to_value = 1;
    require(evaluate_smart_playlist(prefs, numeric(22, 0x100, range), rows, options) == IDs({1, 2}), "Inclusive reversed range failed");
    rows[0].set_date(16, -1); rows[1].set_date(16, 0); rows[2].set_date(16, 1);
    SmartNumericValue relative; relative.from_date = -1; relative.from_units = 1;
    require(evaluate_smart_playlist(prefs, numeric(16, 0x200, relative), rows, options) == IDs({2, 3}), "Relative date boundary is not strict");
    require(evaluate_smart_playlist(prefs, numeric(16, 0x02000200, relative), rows, options) == IDs{1}, "Negated relative date boundary failed");
    relative.from_date = minimum; relative.from_units = maximum;
    require(evaluate_smart_playlist(prefs, numeric(16, 0x200, relative), rows, options) == IDs({1, 2, 3}), "Negative date product overflow");
    relative.from_date = latest;
    require(evaluate_smart_playlist(prefs, imported_relative(relative), rows, options).empty(), "Positive date product overflow");
    relative.from_date = -1; relative.from_units = maximum; options.now_unix = latest;
    rows[0].set_date(16, minimum);
    require(evaluate_smart_playlist(prefs, numeric(16, 0x200, relative), rows, options) == IDs({2, 3}), "Full signed date delta overflow");
    options.now_unix = minimum; relative.from_date = 1; relative.from_units = maximum;
    rows[0].set_date(16, latest);
    require(evaluate_smart_playlist(prefs, imported_relative(relative), rows, options).empty(), "Positive full-width delta equality failed");
    rows[0].set_number(0x3c, 5); rows[1].set_number(0x3c, 2);
    require(evaluate_smart_playlist(prefs, numeric(0x3c, 0x400, {4}), rows, options) == IDs{1}, "Media-type bitmask failed");
}
void groups_and_memberships() {
    std::vector<SmartTrack> rows{track(0xfedcba9889abcdefULL), track(2)};
    SmartRules empty_or; empty_or.conjunction = 1;
    const SmartPreferences prefs; SmartEvaluationOptions options{0};
    require(evaluate_smart_playlist(prefs, empty_or, rows, options).size() == 2, "Empty root must select all");
    require(evaluate_smart_playlist(prefs, nested(empty_or), rows, options).empty(), "Nested empty OR must be false");
    require(evaluate_smart_playlist(prefs, nested({}), rows, options).size() == 2, "Nested empty AND must be true");
    rows[1].set_boolean(0x1d, false);
    auto checked = prefs; checked.match_checked_only = 1;
    require(evaluate_smart_playlist(checked, {}, rows, options) == IDs{rows[0].track_id}, "Semantic checked flag failed");
    auto membership = numeric(40, 1, {0xabcdef0123456789ULL});
    rejects<std::invalid_argument>([&] { evaluate_smart_playlist(prefs, membership, rows, options); }, "Missing membership snapshot was guessed");
    SmartMemberships sets{{0xabcdef0123456789ULL, {rows[0].track_id}}, {9, {}}}; options.playlists = &sets;
    require(evaluate_smart_playlist(prefs, membership, rows, options) == IDs{rows[0].track_id}, "64-bit membership identity lost");
    require(evaluate_smart_playlist(prefs, numeric(40, 1, {9}), rows, options).empty(), "Known empty playlist failed");
    rejects<std::invalid_argument>([&] { evaluate_smart_playlist(prefs, numeric(40, 1, {10}), rows, options); }, "Unknown playlist mistaken for empty");
    auto disabled = prefs; disabled.check_rules = 0;
    require(evaluate_smart_playlist(disabled, numeric(40, 1, {10}), rows, options).size() == 2, "Disabled rules unexpectedly evaluated");
}
void limit_checks() {
    std::vector<SmartTrack> rows;
    for (unsigned i = 1; i <= 3600; ++i) rows.push_back(track(i));
    SmartPreferences prefs; prefs.check_limits = 1; prefs.limit_type = 1; prefs.limit_value = 1; prefs.limit_sort = 20;
    SmartEvaluationOptions options{0};
    require(evaluate_smart_playlist(prefs, {}, rows, options).size() == 60, "One-minute exact limit lost a title");
    prefs.limit_type = 4;
    require(evaluate_smart_playlist(prefs, {}, rows, options).size() == 3600, "One-hour exact limit lost a title");
    rows = {track(1, 70000), track(2, 30000), track(3, 30000), track(4, 1), track(5, 0)};
    prefs.limit_type = 1;
    require(evaluate_smart_playlist(prefs, {}, rows, options) == IDs({2, 3, 5}), "Oversized items blocked later fitting titles");
    prefs.limit_value = 0;
    require(evaluate_smart_playlist(prefs, {}, rows, options) == IDs{5}, "Zero-cost item should fit zero duration budget");
    prefs.limit_type = 2; prefs.limit_value = 1;
    for (auto& row : rows) row.set_number(12, std::numeric_limits<std::uint64_t>::max());
    rows[1].set_number(12, 1048576);
    require(evaluate_smart_playlist(prefs, {}, rows, options) == IDs{2}, "Exact byte capacity or overflow check failed");
    prefs.limit_type = 3; prefs.limit_value = 3;
    rows[0].set_number(22, 7); rows[1].set_number(22, 7); rows[2].set_number(22, 9);
    require(evaluate_smart_playlist(prefs, {}, rows, options) == IDs({3, 1, 2}), "Stable descending sort failed");
    prefs.reverse_sort = 1;
    require(evaluate_smart_playlist(prefs, {}, rows, options) == IDs({4, 5, 1}), "Ascending numeric sort failed");
    options.order = SmartSelectionOrder::longest_first;
    require(evaluate_smart_playlist(prefs, {}, rows, options) == IDs({1, 2, 3}), "Host longest order failed");
    prefs.check_limits = 0;
    require(evaluate_smart_playlist(prefs, {}, rows, options) == IDs({1, 2, 3, 4, 5}), "Unlimited longest order failed");
    options.order = SmartSelectionOrder::device_preferences; prefs.check_limits = 1;
    prefs.limit_sort = 2; prefs.limit_value = 5; options.random_seed = 1234;
    const auto shuffled = evaluate_smart_playlist(prefs, {}, rows, options);
    require(shuffled == evaluate_smart_playlist(prefs, {}, rows, options), "Explicit seed is not reproducible");
    auto sorted = shuffled; std::sort(sorted.begin(), sorted.end());
    require(sorted == IDs({1, 2, 3, 4, 5}), "Random order lost or duplicated titles");
    options.random_seed.reset();
    sorted = evaluate_smart_playlist(prefs, {}, rows, options); std::sort(sorted.begin(), sorted.end());
    require(sorted == IDs({1, 2, 3, 4, 5}), "System entropy random order failed");
}
void safety_checks() {
    std::vector<SmartTrack> rows{track(1), track(2)};
    const SmartPreferences prefs; SmartEvaluationOptions options{0};
    std::stop_source source; source.request_stop(); options.stop = source.get_token();
    try { evaluate_smart_playlist(prefs, {}, rows, options); throw std::runtime_error("Cancellation returned a selection"); }
    catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong cancellation error"); }
    options.stop = {}; options.max_rule_evaluations = 0;
    rejects<DatabaseError>([&] { evaluate_smart_playlist(prefs, numeric(22, 1), rows, options); }, "Work budget ignored");
    options.max_rule_evaluations = 20000000;
    SmartRules deep;
    for (unsigned i = 0; i < 34; ++i) deep = nested(std::move(deep));
    rejects<DatabaseError>([&] { evaluate_smart_playlist(prefs, deep, rows, options); }, "Rule depth budget ignored");
    SmartRules wide; wide.rules.resize(100001);
    rejects<DatabaseError>([&] { evaluate_smart_playlist(prefs, wide, rows, options); }, "Rule count budget ignored");
    auto unknown = numeric(22, 1); unknown.rules[0].field = 0x9f;
    rejects<std::invalid_argument>([&] { evaluate_smart_playlist(prefs, unknown, rows, options); }, "Unsupported field silently evaluated");
    rows[1].track_id = 1;
    rejects<std::invalid_argument>([&] { evaluate_smart_playlist(prefs, {}, rows, options); }, "Duplicate input identity accepted");
    rows[1].track_id = 0;
    rejects<std::invalid_argument>([&] { evaluate_smart_playlist(prefs, {}, rows, options); }, "Missing input identity accepted");
    require(rows[0].track_id == 1 && std::get<std::uint64_t>(*rows[0].get(13)) == 1000, "Failed selection mutated source");
    static_assert(!std::is_default_constructible_v<SmartEvaluationOptions>, "A clock must be provided explicitly");
}
}
int main() {
    try {
        string_checks(); date_and_number_checks(); groups_and_memberships(); limit_checks(); safety_checks();
        std::cout << "Validated smart rule semantics, exact budgets, random selection, cancellation and resource bounds\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
