// SPDX-License-Identifier: MIT
#include "deintunes/ipod/smart_playlist.hpp"
#include "binary.hpp"
#include "generated_fields.hpp"
#include "text.hpp"
#include <algorithm>
#include <bit>
#include <limits>

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr std::size_t max_blob = 16 * 1024 * 1024, max_nodes = 100000, max_depth = 32;
template<class T> T be(Bytes data, std::size_t at) {
    require_range(data, at, sizeof(T), data.size());
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) value = (value << 8) | data[at + i];
    return static_cast<T>(value);
}
void put(std::vector<std::uint8_t>& data, std::size_t at, std::uint64_t value, std::size_t size, bool big) {
    require_range(data, at, size, data.size());
    for (std::size_t i = 0; i < size; ++i)
        data[at + i] = static_cast<std::uint8_t>(value >> (8 * (big ? size - 1 - i : i)));
}
void append(std::vector<std::uint8_t>& output, Bytes value) {
    if (value.size() > max_blob - output.size())
        throw DatabaseError(DatabaseErrorCode::too_large, output.size(), "Smart playlist exceeds resource limit");
    output.insert(output.end(), value.begin(), value.end());
}
RecordIndex mhod_header(Bytes data, std::uint32_t type) {
    if (data.size() > max_blob) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart playlist exceeds resource limit");
    const auto chunk = chunk_at(data, 0, data.size());
    expect(chunk, "mhod");
    if (chunk.header_length < 24 || chunk.total_length != data.size() || read_le<std::uint32_t>(data, 12) != type)
        throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "Unexpected smart playlist MHOD");
    return chunk;
}
std::vector<std::uint8_t> wrap(const std::vector<std::uint8_t>& source, Bytes body, std::uint32_t type) {
    const auto size = source.empty() ? std::size_t{24} : source.size();
    if (size < 24 || size > max_blob || body.size() > max_blob - size)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Invalid smart playlist size");
    auto header = source;
    if (header.empty()) header.resize(24);
    std::copy_n("mhod", 4, header.begin());
    put(header, 4, header.size(), 4, false);
    put(header, 8, header.size() + body.size(), 4, false);
    put(header, 12, type, 4, false);
    append(header, body);
    return header;
}
SmartRules parse_rules(Bytes body, std::size_t depth, std::size_t& nodes) {
    if (depth > max_depth) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart playlist nesting limit exceeded");
    require_range(body, 0, 136, body.size());
    if (magic_at(body, 0) != "SLst") throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "Expected SLst rules");
    const auto count = be<std::uint32_t>(body, 8);
    if (count > max_nodes - nodes || count > (body.size() - 136) / 56)
        throw DatabaseError(DatabaseErrorCode::invalid_count, 8, "Impossible smart rule count");
    SmartRules result;
    std::copy_n(body.begin(), 136, result.source_header.begin());
    result.version_word = be<std::uint32_t>(body, 4);
    result.conjunction = be<std::uint32_t>(body, 12);
    std::size_t at = 136;
    for (std::uint32_t i = 0; i < count; ++i) {
        if (++nodes > max_nodes) throw DatabaseError(DatabaseErrorCode::too_large, at, "Smart rule budget exceeded");
        require_range(body, at, 56, body.size());
        const auto length = be<std::uint32_t>(body, at + 52);
        require_range(body, at + 56, length, body.size());
        SmartRule rule;
        rule.field = be<std::uint32_t>(body, at); rule.action = be<std::uint32_t>(body, at + 4);
        rule.marker = be<std::uint32_t>(body, at + 8);
        std::copy_n(body.begin() + static_cast<std::ptrdiff_t>(at + 12), 40, rule.opaque_header.begin());
        const auto payload = body.subspan(at + 56, length);
        if (rule.field == 0 && rule.action == 1 && rule.marker == 0x01000000 && payload.size() >= 136 && magic_at(payload, 0) == "SLst")
            rule.group = parse_rules(payload, depth + 1, nodes);
        else rule.payload.assign(payload.begin(), payload.end());
        result.rules.push_back(std::move(rule));
        at += 56 + length;
    }
    result.trailing_bytes.assign(body.begin() + static_cast<std::ptrdiff_t>(at), body.end());
    return result;
}
std::vector<std::uint8_t> encode_rules(const SmartRules& value, std::size_t depth, std::size_t& nodes) {
    if (depth > max_depth || value.rules.size() > max_nodes - nodes)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart rule budget exceeded");
    std::vector<std::uint8_t> output(value.source_header.begin(), value.source_header.end());
    std::copy_n("SLst", 4, output.begin());
    put(output, 4, value.version_word, 4, true); put(output, 8, value.rules.size(), 4, true);
    put(output, 12, value.conjunction, 4, true);
    for (const auto& rule : value.rules) {
        if (++nodes > max_nodes) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart rule budget exceeded");
        if (rule.group && (rule.field != 0 || rule.action != 1 || rule.marker != 0x01000000))
            throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "Invalid nested rule marker");
        const auto nested = rule.group ? encode_rules(*rule.group, depth + 1, nodes) : std::vector<std::uint8_t>{};
        const Bytes payload = rule.group ? Bytes{nested} : Bytes{rule.payload};
        if (payload.size() > max_blob) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart rule payload too large");
        std::vector<std::uint8_t> header(56);
        put(header, 0, rule.field, 4, true); put(header, 4, rule.action, 4, true); put(header, 8, rule.marker, 4, true);
        std::copy(rule.opaque_header.begin(), rule.opaque_header.end(), header.begin() + 12);
        put(header, 52, payload.size(), 4, true);
        append(output, header); append(output, payload);
    }
    append(output, value.trailing_bytes);
    return output;
}
bool is_string(const SmartRule& rule) {
    const auto kind = smart_field_kind(rule.field);
    return kind == 1 || (kind == 0 && (rule.payload.empty() || (rule.action & 0x01000000)));
}
}

SmartPreferences read_smart_preferences(std::span<const std::uint8_t> mhod) {
    const auto header = mhod_header(mhod, 50);
    const auto body = mhod.subspan(header.header_length);
    require_range(body, 0, 12, body.size());
    SmartPreferences result;
    result.source_header.assign(mhod.begin(), mhod.begin() + header.header_length);
    result.source_body.assign(body.begin(), body.end());
    result.live_update = body[0]; result.check_rules = body[1]; result.check_limits = body[2];
    result.limit_type = body[3]; result.limit_sort = body[4]; result.limit_value = read_le<std::uint32_t>(body, 8);
    result.match_checked_only = body.size() >= 13 ? std::optional<std::uint8_t>{body[12]} : std::nullopt;
    result.reverse_sort = body.size() >= 14 ? std::optional<std::uint8_t>{body[13]} : std::nullopt;
    return result;
}
SmartRuleDocument read_smart_rules(std::span<const std::uint8_t> mhod) {
    const auto header = mhod_header(mhod, 51);
    std::size_t nodes = 0;
    return {parse_rules(mhod.subspan(header.header_length), 0, nodes), {mhod.begin(), mhod.begin() + header.header_length}};
}
std::vector<std::uint8_t> write_smart_preferences(const SmartPreferences& value) {
    if (value.source_body.size() > max_blob) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Preferences too large");
    auto body = value.source_body;
    if (body.empty()) body.resize(72);
    body.resize(std::max(body.size(), std::size_t{value.reverse_sort ? 14U : value.match_checked_only ? 13U : 12U}));
    body[0] = value.live_update; body[1] = value.check_rules; body[2] = value.check_limits;
    body[3] = value.limit_type; body[4] = value.limit_sort; put(body, 8, value.limit_value, 4, false);
    if (value.match_checked_only) body[12] = *value.match_checked_only;
    if (value.reverse_sort) body[13] = *value.reverse_sort;
    return wrap(value.source_header, body, 50);
}
std::vector<std::uint8_t> write_smart_rules(const SmartRuleDocument& value) {
    std::size_t nodes = 0;
    return wrap(value.source_header, encode_rules(value.root, 0, nodes), 51);
}
std::optional<std::string> smart_rule_text(const SmartRule& rule) {
    if (rule.group || !is_string(rule)) return std::nullopt;
    auto little = rule.payload;
    for (std::size_t n = 0; n + 1 < little.size(); n += 2) std::swap(little[n], little[n + 1]);
    return detail::decode_text(little, false);
}
std::optional<SmartNumericValue> smart_rule_numeric(const SmartRule& rule) {
    if (rule.group || is_string(rule) || rule.payload.size() < 68) return std::nullopt;
    const auto& data = rule.payload;
    SmartNumericValue result;
    result.from_value = be<std::uint64_t>(data, 0); result.from_date = std::bit_cast<std::int64_t>(be<std::uint64_t>(data, 8));
    result.from_units = be<std::uint64_t>(data, 16); result.to_value = be<std::uint64_t>(data, 24);
    result.to_date = std::bit_cast<std::int64_t>(be<std::uint64_t>(data, 32)); result.to_units = be<std::uint64_t>(data, 40);
    for (std::size_t i = 0; i < 5; ++i) result.opaque[i] = be<std::uint32_t>(data, 48 + i * 4);
    return result;
}
void set_smart_rule_text(SmartRule& rule, std::string_view utf8) {
    if (rule.group || !is_string(rule)) throw std::invalid_argument("Rule is not a text rule");
    rule.payload = detail::encode_utf16be(utf8);
    if (rule.payload.size() > 4096) rule.payload.resize(4096);
}
void set_smart_rule_numeric(SmartRule& rule, SmartNumericValue value) {
    if (rule.group || is_string(rule)) throw std::invalid_argument("Rule is not a numeric rule");
    if (smart_field_kind(rule.field) == 4 && (rule.action == 0x200 || rule.action == 0x02000200)) {
        if (value.from_date > 0) value.from_date = -value.from_date;
        else if (value.from_date == 0 && value.from_value) {
            const auto signed_value = std::bit_cast<std::int64_t>(value.from_value);
            auto amount = signed_value < 0 ? std::uint64_t{0} - value.from_value : value.from_value;
            if (value.from_units > 1 && amount >= value.from_units && amount % value.from_units == 0) amount /= value.from_units;
            value.from_date = std::bit_cast<std::int64_t>(std::uint64_t{0} - amount);
        }
        value.from_value = value.to_value = 0x2dae2dae2dae2daeULL;
        value.to_date = 0; value.to_units = 1;
    }
    if (rule.payload.size() < 68) rule.payload.resize(68);
    put(rule.payload, 0, value.from_value, 8, true); put(rule.payload, 8, std::bit_cast<std::uint64_t>(value.from_date), 8, true);
    put(rule.payload, 16, value.from_units, 8, true); put(rule.payload, 24, value.to_value, 8, true);
    put(rule.payload, 32, std::bit_cast<std::uint64_t>(value.to_date), 8, true); put(rule.payload, 40, value.to_units, 8, true);
    for (std::size_t i = 0; i < 5; ++i) put(rule.payload, 48 + i * 4, value.opaque[i], 4, true);
}
} // namespace deintunes::ipod
