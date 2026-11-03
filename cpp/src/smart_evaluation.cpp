// SPDX-License-Identifier: MIT
// Behavioral reference: retained sync/spl_evaluator.py, native/LICENSE-iOpenPod.
#include "deintunes/ipod/smart_evaluation.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include "generated_fields.hpp"
#include <algorithm>
#include <limits>
#include <numeric>
#include <random>

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr std::size_t max_tracks = 100000, max_nodes = 100000, max_depth = 32;
constexpr std::size_t max_text_bytes = 64 * 1024 * 1024, max_folded_scalars = 8 * 1024 * 1024;
void cancelled(const std::stop_token& stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Smart playlist evaluation cancelled");
}
const SmartHostField& field_kind(std::uint32_t id) {
    const auto field = smart_host_field(id);
    if (!field) throw std::invalid_argument("Unsupported smart playlist field " + std::to_string(id));
    return *field;
}
void require_kind(std::uint32_t field, unsigned kind) {
    const auto actual = field_kind(field).kind;
    if (actual != kind && !(kind == 2 && actual == 7)) throw std::invalid_argument("Wrong smart track value type");
}
struct CompiledRule {
    unsigned kind = 0; // 0 is a conjunction container
    std::uint32_t field = 0, action = 0;
    bool any = false;
    std::u32string text;
    SmartNumericValue numeric;
    std::int64_t from_time = 0, to_time = 0;
    std::vector<CompiledRule> children;
};
bool numeric_action(std::uint32_t action) {
    return action == 1 || action == 0x02000001 || action == 0x10 || action == 0x02000010 ||
           action == 0x40 || action == 0x02000040 || action == 0x100 || action == 0x02000100;
}
std::int64_t absolute_date(std::uint64_t value, const DeviceTimeContext& context) {
    if (value < 2082844800ULL) return static_cast<std::int64_t>(value);
    if (value > 0xffffffffULL) throw std::out_of_range("Absolute smart rule date exceeds the device date domain");
    return context.mac_to_unix(static_cast<std::uint32_t>(value));
}
CompiledRule compile(const SmartRules& source, const SmartEvaluationOptions& options, std::size_t depth,
                     std::size_t& nodes, std::size_t& text_bytes, std::size_t& folded_scalars) {
    cancelled(options.stop);
    if (depth > max_depth || ++nodes > max_nodes || source.rules.size() > max_nodes - nodes)
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart rule compilation budget exceeded");
    if (source.conjunction > 1) throw std::invalid_argument("Unknown smart rule conjunction");
    CompiledRule result; result.any = source.conjunction == 1;
    for (const auto& rule : source.rules) {
        cancelled(options.stop);
        if (rule.group) {
            if (rule.field != 0 || rule.action != 1 || rule.marker != 0x01000000)
                throw std::invalid_argument("Unknown nested smart rule marker");
            result.children.push_back(compile(*rule.group, options, depth + 1, nodes, text_bytes, folded_scalars));
            continue;
        }
        if (++nodes > max_nodes) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart rule compilation budget exceeded");
        if (rule.marker) throw std::invalid_argument("Unknown smart leaf marker");
        CompiledRule leaf;
        leaf.field = rule.field; leaf.action = rule.action; leaf.kind = field_kind(rule.field).kind;
        if (rule.field == 0x3c && (rule.action == 0x400 || rule.action == 0x02000400)) leaf.kind = 7;
        bool supported = false;
        if (leaf.kind == 1) {
            supported = rule.action == 0x01000001 || rule.action == 0x03000001 || rule.action == 0x01000002 || rule.action == 0x03000002 ||
                rule.action == 0x01000004 || rule.action == 0x03000004 || rule.action == 0x01000008 || rule.action == 0x03000008;
            if (rule.payload.size() > 131072) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart rule text exceeds budget");
            const auto text = smart_rule_text(rule);
            if (!text) throw std::invalid_argument("Missing smart text rule payload");
            if (text->size() > max_text_bytes - text_bytes) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart rule text budget exceeded");
            text_bytes += text->size(); leaf.text = fold_unicode_text(*text);
            if (leaf.text.size() > max_folded_scalars - folded_scalars)
                throw DatabaseError(DatabaseErrorCode::too_large, 0, "Compiled smart text exceeds scalar budget");
            folded_scalars += leaf.text.size();
        } else {
            supported = leaf.kind == 2 ? numeric_action(rule.action) : leaf.kind == 4 ? numeric_action(rule.action) || rule.action == 0x200 || rule.action == 0x02000200 :
                leaf.kind == 7 ? rule.action == 0x400 || rule.action == 0x02000400 : rule.action == 1 || rule.action == 0x02000001;
            const auto value = smart_rule_numeric(rule);
            if (!value) throw std::invalid_argument("Missing smart numeric rule payload");
            leaf.numeric = *value;
            if (leaf.kind == 4 && rule.action != 0x200 && rule.action != 0x02000200) {
                leaf.from_time = absolute_date(value->from_value, options.device_time);
                leaf.to_time = absolute_date(value->to_value, options.device_time);
            }
            if (leaf.kind == 5 && (!options.playlists || !options.playlists->contains(value->from_value)))
                throw std::invalid_argument("Referenced smart playlist membership is unavailable");
        }
        if (!supported) throw std::invalid_argument("Unsupported smart playlist action " + std::to_string(rule.action));
        result.children.push_back(std::move(leaf));
    }
    return result;
}
const SmartValue* value(const SmartTrack& track, std::uint32_t field) {
    if (track.unavailable(field)) throw std::invalid_argument("Required smart track field is unavailable: " + std::to_string(field));
    return track.get(field);
}
std::uint64_t number(const SmartTrack& track, std::uint32_t field) {
    const auto found = value(track, field); return found ? std::get<std::uint64_t>(*found) : 0;
}
std::int64_t date(const SmartTrack& track, std::uint32_t field) {
    const auto found = value(track, field); return found ? std::get<std::int64_t>(*found) : 0;
}
bool boolean(const SmartTrack& track, std::uint32_t field) {
    const auto found = value(track, field); return found ? std::get<bool>(*found) : field == 0x1d;
}
template<class T> bool compare(T value, T from, T to, std::uint32_t action) {
    switch (action) {
    case 1: return value == from;
    case 0x02000001: return value != from;
    case 0x10: return value > from;
    case 0x02000010: return value <= from;
    case 0x40: return value < from;
    case 0x02000040: return value >= from;
    case 0x100: return std::min(from, to) <= value && value <= std::max(from, to);
    case 0x02000100: return value < std::min(from, to) || value > std::max(from, to);
    default: throw std::logic_error("Uncompiled smart numeric action");
    }
}
bool newer_than_relative(std::int64_t track, std::int64_t now, const SmartNumericValue& rule) {
    // Compare (track-now) with from_date*from_units without signed overflow or
    // nonportable 128-bit integers, even for extreme imported numeric values.
    const bool delta_negative = track < now;
    const auto delta = delta_negative ? static_cast<std::uint64_t>(now) - static_cast<std::uint64_t>(track) :
                                       static_cast<std::uint64_t>(track) - static_cast<std::uint64_t>(now);
    const auto amount = rule.from_date < 0 ? std::uint64_t{0} - static_cast<std::uint64_t>(rule.from_date) : static_cast<std::uint64_t>(rule.from_date);
    const bool product_negative = rule.from_date < 0 && rule.from_units != 0;
    if (delta_negative != product_negative) return !delta_negative;
    if (rule.from_units && amount > std::numeric_limits<std::uint64_t>::max() / rule.from_units) return product_negative;
    const auto product = amount * rule.from_units;
    return delta_negative ? delta < product : delta > product;
}
class Evaluation {
public:
    explicit Evaluation(const SmartEvaluationOptions& options) : options_(options) {}
    std::uint64_t rule_evaluations() const noexcept { return tests_; }
    const std::u32string& text(const SmartTrack& track, std::uint32_t field) {
        const auto found = value(track, field);
        const std::string_view source = found ? std::string_view{std::get<std::string>(*found)} : std::string_view{};
        if (const auto cached = strings_.find(source); cached != strings_.end()) return cached->second;
        if (source.size() > max_text_bytes - bytes_) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart text cache exceeds budget");
        auto folded = fold_unicode_text(source);
        if (folded.size() > max_folded_scalars - scalars_) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart text cache exceeds scalar budget");
        bytes_ += source.size(); scalars_ += folded.size();
        return strings_.emplace(source, std::move(folded)).first->second;
    }
    bool matches(const CompiledRule& rule, const SmartTrack& track) {
        if ((tests_ & 127) == 0) cancelled(options_.stop);
        if (tests_++ >= options_.max_rule_evaluations) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart evaluation work budget exceeded");
        if (!rule.kind) {
            if (rule.any) { for (const auto& child : rule.children) if (matches(child, track)) return true; return false; }
            for (const auto& child : rule.children) if (!matches(child, track)) return false;
            return true;
        }
        switch (rule.kind) {
        case 1: {
            const auto& actual = text(track, rule.field); const auto& expected = rule.text;
            const auto base = rule.action & ~0x02000000U;
            const bool result = base == 0x01000001 ? actual == expected : base == 0x01000002 ? actual.find(expected) != std::u32string::npos :
                base == 0x01000004 ? actual.starts_with(expected) : actual.ends_with(expected);
            return rule.action & 0x02000000U ? !result : result;
        }
        case 2: return compare(number(track, rule.field), rule.numeric.from_value, rule.numeric.to_value, rule.action);
        case 3: return rule.action == 1 ? boolean(track, rule.field) : !boolean(track, rule.field);
        case 4: {
            const auto actual = date(track, rule.field);
            if (rule.action == 0x200 || rule.action == 0x02000200) {
                const auto result = newer_than_relative(actual, options_.now_unix, rule.numeric);
                return rule.action == 0x200 ? result : !result;
            }
            if (rule.action == 1 || rule.action == 0x02000001) {
                const auto result = rule.from_time <= actual && actual <= (rule.to_time ? rule.to_time : rule.from_time);
                return rule.action == 1 ? result : !result;
            }
            return compare(actual, rule.from_time, rule.to_time, rule.action);
        }
        case 5: {
            const auto member = options_.playlists->at(rule.numeric.from_value).contains(track.track_id);
            return rule.action == 1 ? member : !member;
        }
        case 7: {
            const auto includes = bool(number(track, rule.field) & rule.numeric.from_value);
            return rule.action == 0x400 ? includes : !includes;
        }
        default: throw std::logic_error("Uncompiled smart rule kind");
        }
    }
private:
    const SmartEvaluationOptions& options_;
    std::uint64_t tests_ = 0;
    std::size_t bytes_ = 0, scalars_ = 0;
    std::unordered_map<std::string_view, std::u32string> strings_;
};
std::uint64_t capacity(const SmartPreferences& prefs) {
    const auto multiplier = prefs.limit_type == 1 ? 60000ULL : prefs.limit_type == 2 ? 1048576ULL : prefs.limit_type == 3 ? 1ULL :
                            prefs.limit_type == 4 ? 3600000ULL : prefs.limit_type == 5 ? 1073741824ULL : 0ULL;
    if (!multiplier) throw std::invalid_argument("Unsupported smart playlist limit unit");
    return multiplier * prefs.limit_value;
}
std::uint32_t sort_field(std::uint8_t sort) {
    switch (sort) {
    case 2: return 0;
    case 3: return 2;
    case 4: return 3;
    case 5: return 4;
    case 7: return 8;
    case 16: return 16;
    case 20: return 22;
    case 21: return 23;
    case 23: return 25;
    default: throw std::invalid_argument("Unsupported smart playlist limit sort");
    }
}
}
void SmartTrack::assign(std::uint32_t field, SmartValue value) {
    const auto found = std::lower_bound(fields_.begin(), fields_.end(), field, [](const auto& item, auto key) { return item.id < key; });
    if (found != fields_.end() && found->id == field) found->value = std::move(value);
    else fields_.insert(found, {field, std::move(value)});
    const auto unavailable = std::lower_bound(unavailable_.begin(), unavailable_.end(), field);
    if (unavailable != unavailable_.end() && *unavailable == field) unavailable_.erase(unavailable);
}
void SmartTrack::set_text(std::uint32_t field, std::string value) {
    require_kind(field, 1);
    if (value.size() > 65536) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Smart track text exceeds 64 KiB");
    assign(field, std::move(value));
}
void SmartTrack::set_number(std::uint32_t field, std::uint64_t value) { require_kind(field, 2); assign(field, value); }
void SmartTrack::set_date(std::uint32_t field, std::int64_t value) { require_kind(field, 4); assign(field, value); }
void SmartTrack::set_boolean(std::uint32_t field, bool value) { require_kind(field, 3); assign(field, value); }
const SmartValue* SmartTrack::get(std::uint32_t field) const {
    const auto found = std::lower_bound(fields_.begin(), fields_.end(), field, [](const auto& item, auto key) { return item.id < key; });
    return found != fields_.end() && found->id == field ? &found->value : nullptr;
}
bool SmartTrack::unavailable(std::uint32_t field) const { return std::binary_search(unavailable_.begin(), unavailable_.end(), field); }
void SmartTrack::mark_unavailable(std::uint32_t field) {
    if (field_kind(field).kind == 5) throw std::invalid_argument("Playlist membership belongs to the evaluation context");
    const auto at = std::lower_bound(unavailable_.begin(), unavailable_.end(), field);
    if (at == unavailable_.end() || *at != field) unavailable_.insert(at, field);
    const auto found = std::lower_bound(fields_.begin(), fields_.end(), field, [](const auto& item, auto key) { return item.id < key; });
    if (found != fields_.end() && found->id == field) fields_.erase(found);
}
SmartSelection evaluate_smart_playlist_detailed(const SmartPreferences& prefs, const SmartRules& rules,
                                                 std::span<const SmartTrack> tracks, const SmartEvaluationOptions& options) {
    cancelled(options.stop);
    if (tracks.size() > max_tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Too many smart playlist tracks");
    if (options.order != SmartSelectionOrder::device_preferences && options.order != SmartSelectionOrder::longest_first)
        throw std::invalid_argument("Unknown smart playlist selection order");
    CompiledRule compiled;
    if (prefs.check_rules) { std::size_t nodes = 0, bytes = 0, scalars = 0; compiled = compile(rules, options, 0, nodes, bytes, scalars); }
    const auto budget = prefs.check_limits ? capacity(prefs) : 0;
    const auto sort = prefs.check_limits && options.order == SmartSelectionOrder::device_preferences ? sort_field(prefs.limit_sort) : 0;
    Evaluation evaluation(options);
    std::unordered_set<std::uint64_t> ids;
    std::vector<const SmartTrack*> selected;
    for (const auto& track : tracks) {
        cancelled(options.stop);
        if (!track.track_id || !ids.insert(track.track_id).second) throw std::invalid_argument("Missing or duplicate smart track ID");
        if (prefs.match_checked_only.value_or(0) && !boolean(track, 0x1d)) continue;
        if (!prefs.check_rules || rules.rules.empty() || evaluation.matches(compiled, track)) selected.push_back(&track);
    }
    if (options.order == SmartSelectionOrder::longest_first || (prefs.check_limits && sort)) {
        // Populate/cache sort keys before sorting, keeping comparator work small.
        if (sort == 2 || sort == 3 || sort == 4 || sort == 8)
            for (const auto track : selected) { cancelled(options.stop); (void)evaluation.text(*track, sort); }
        const bool descending = options.order == SmartSelectionOrder::longest_first ||
            ((sort == 16 || sort == 22 || sort == 23 || sort == 25) && !prefs.reverse_sort.value_or(0));
        std::size_t comparisons = 0;
        std::stable_sort(selected.begin(), selected.end(), [&](auto a, auto b) {
            if ((comparisons++ & 1023) == 0) cancelled(options.stop);
            if (options.order == SmartSelectionOrder::longest_first) return number(*a, 13) > number(*b, 13);
            if (sort == 2 || sort == 3 || sort == 4 || sort == 8) return evaluation.text(*a, sort) < evaluation.text(*b, sort);
            if (sort == 16 || sort == 23) return descending ? date(*a, sort) > date(*b, sort) : date(*a, sort) < date(*b, sort);
            return descending ? number(*a, sort) > number(*b, sort) : number(*a, sort) < number(*b, sort);
        });
    } else if (prefs.check_limits && prefs.limit_sort == 2) {
        std::uint64_t seed;
        if (options.random_seed) seed = *options.random_seed;
        else { std::random_device entropy; seed = (static_cast<std::uint64_t>(entropy()) << 32) ^ entropy(); }
        std::mt19937_64 random(seed); std::shuffle(selected.begin(), selected.end(), random);
    }
    std::vector<std::uint64_t> result;
    std::uint64_t total = 0;
    for (const auto track : selected) {
        cancelled(options.stop);
        if (prefs.check_limits) {
            const auto cost = prefs.limit_type == 1 || prefs.limit_type == 4 ? number(*track, 13) :
                              prefs.limit_type == 2 || prefs.limit_type == 5 ? number(*track, 12) : 1ULL;
            if (cost > budget - total) continue;
            total += cost;
        }
        result.push_back(track->track_id);
    }
    return {std::move(result), evaluation.rule_evaluations()};
}
std::vector<std::uint64_t> evaluate_smart_playlist(const SmartPreferences& prefs, const SmartRules& rules,
                                                 std::span<const SmartTrack> tracks, const SmartEvaluationOptions& options) {
    return evaluate_smart_playlist_detailed(prefs, rules, tracks, options).track_ids;
}
} // namespace deintunes::ipod
