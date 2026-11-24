// SPDX-License-Identifier: MIT
#include "smart_selection.hpp"
#include "playback_store.hpp"

#include <algorithm>
#include <set>
#include <stdexcept>
#include <limits>

namespace deintunes::desktop::qt {
namespace {

// mhod_slst_conjunction: 0 is AND, everything else OR.
std::uint32_t conjunction_of(const QString& value) {
    return value.compare(QLatin1String("OR"), Qt::CaseInsensitive) == 0 ? 1u : 0u;
}

ipod::SmartRules rules_of(const SmartRuleGroup& group);

ipod::SmartRule rule_of(const SmartRule& rule) {
    ipod::SmartRule native;
    native.field = rule.field_id;
    native.action = rule.action_id;
    const auto* info = smart_field(rule.field_id);
    const auto type = info != nullptr ? info->type : SmartFieldType::integer;
    if (type == SmartFieldType::string) {
        // A text rule stores UTF-16; set_smart_rule_text refuses a numeric rule.
        ipod::set_smart_rule_text(native, rule.string_value.toStdString());
        return native;
    }
    ipod::SmartNumericValue value;
    value.from_value = rule.from_value;
    value.to_value = rule.to_value;
    value.from_units = rule.from_units;
    value.to_units = rule.to_units;
    value.from_date = rule.from_date;
    value.to_date = rule.to_date;
    // set_smart_rule_numeric normalizes a relative date into the marker form the
    // device expects, exactly like the reference writer.
    ipod::set_smart_rule_numeric(native, value);
    return native;
}

ipod::SmartRules rules_of(const SmartRuleGroup& group) {
    ipod::SmartRules native;
    native.conjunction = conjunction_of(group.conjunction);
    native.rules.reserve(group.entries.size());
    for (const auto& entry : group.entries) {
        if (entry.is_group && entry.group) {
            ipod::SmartRule nested;
            nested.field = 0;              // the evaluator's group requirement
            nested.action = 1;
            nested.marker = 0x01000000;    // SPL_GROUP_MARKER
            nested.group = rules_of(*entry.group);
            native.rules.push_back(std::move(nested));
        } else {
            native.rules.push_back(rule_of(entry.rule));
        }
    }
    return native;
}

} // namespace

ipod::SmartPreferences smart_preferences_of(const QJsonObject& data) {
    const auto prefs = parse_smart_preferences(data);
    ipod::SmartPreferences native;
    native.live_update = prefs.live_update ? 1 : 0;
    native.check_rules = prefs.check_rules ? 1 : 0;
    native.check_limits = prefs.check_limits ? 1 : 0;
    native.limit_type = static_cast<std::uint8_t>(prefs.limit_type);
    // The stored limit sort carries the reference's reverse flag in bit 31
    // (spl_evaluator.py:369-370: base = limit_sort & 0x7FFFFFFF, reverse = bit 31).
    // Passing the value through unchanged lost the flag, so "least recently added"
    // picked the newest rows like "most recently added" did.
    const auto stored_sort = static_cast<std::uint32_t>(prefs.limit_sort);
    native.limit_sort = static_cast<std::uint8_t>(stored_sort & 0x7fffffffu);
    native.limit_value = static_cast<std::uint32_t>(std::max<std::int64_t>(0, prefs.limit_value));
    native.match_checked_only = prefs.match_checked_only ? 1 : 0;
    native.reverse_sort = (stored_sort & 0x80000000u) != 0 ? 1 : 0;
    return native;
}

ipod::SmartRules smart_rules_of(const QJsonObject& rules) {
    return rules_of(parse_smart_rules(rules));
}
namespace {

// The fields an opened PC index really carries. Everything else is marked
// unavailable, so a rule that needs it raises instead of matching nothing.
ipod::SmartTrack track_of(const LibraryTrack& track, std::uint64_t id, const PlaybackFacts& playback) {
    ipod::SmartTrack smart = track.smart_metadata ? *track.smart_metadata : ipod::SmartTrack{};
    smart.track_id = id;
    smart.persistent_id = track.id;
    std::set<std::uint32_t> provided;
    for (const auto& info : smart_fields()) if (smart.get(info.id)) provided.insert(info.id);

    const auto set_text = [&](std::uint32_t field, const std::optional<std::string>& value) {
        smart.set_text(field, value.value_or(std::string{}));
        provided.insert(field);
    };
    set_text(0x02, track.title);
    set_text(0x03, track.album);
    set_text(0x04, track.artist);
    set_text(0x08, track.genre);
    smart.set_number(0x85, 1); provided.insert(0x85); // Actual local file, no cloud placeholder.
    if (track.duration_ms) {
        smart.set_number(0x0D, *track.duration_ms);
        provided.insert(0x0D);
    }
    if (track.media_type) {
        smart.set_number(0x3C, *track.media_type);
        provided.insert(0x3C);
        smart.set_number(0x39, (*track.media_type & 4) != 0 ? 1 : 0);
        provided.insert(0x39);
    }
    if (track.date_added_mac &&
        *track.date_added_mac > static_cast<std::uint64_t>(k_mac_epoch_offset)) {
        smart.set_date(0x10,
                       static_cast<std::int64_t>(*track.date_added_mac) - k_mac_epoch_offset);
        provided.insert(0x10);
    }
    // Capture listening facts once per evaluation, including live references.
    // Do not bake journal counters into a snapshot and add them again later.
    if (track.local_path) {
        const auto fact = playback.find(PlaybackStore::key(*track.local_path));
        if (fact != playback.end()) {
            const auto* base = smart.get(0x16);
            const auto imported = base ? std::get<std::uint64_t>(*base) : 0;
            const auto local = static_cast<std::uint64_t>(std::max<std::int64_t>(0, fact->second.first));
            if (local > std::numeric_limits<std::uint64_t>::max() - imported) throw std::runtime_error("Play count overflow");
            smart.set_number(0x16, track.category == MediaCategory::podcasts ? std::max(imported, local) : imported + local);
            const auto* last = smart.get(0x17);
            smart.set_date(0x17, std::max(last ? std::get<std::int64_t>(*last) : 0, fact->second.second));
            provided.insert(0x16); provided.insert(0x17);
        }
    }
    // The index carries an artwork reference, not the check box state; a host
    // track counts as checked, exactly like the reference's rows
    // (local_playlists.py sets checked_flag 0).
    if (!smart.get(0x25) && !smart.unavailable(0x25)) smart.set_boolean(0x25, track.artwork_id.has_value() && *track.artwork_id != 0);
    provided.insert(0x25);
    if (!smart.get(0x1D)) smart.set_boolean(0x1D, true);
    provided.insert(0x1D);

    for (const auto& info : smart_fields()) {
        // The playlist field is resolved by the evaluator itself.
        if (info.id == 0x28) continue;
        // Fields outside the native evaluator's supported table are rejected
        // during compilation; they cannot be marked on a native SmartTrack.
        if (!info.authorable && info.id != 0x39 && info.id != 0x3E && info.id != 0x3F) continue;
        if (provided.count(info.id) != 0) continue;
        smart.mark_unavailable(info.id);
    }
    return smart;
}

} // namespace

SmartSelection select_smart_playlist(const QJsonObject& payload,
                                     std::span<const LibraryTrack> tracks,
                                     std::int64_t now_unix,
                                     const ipod::SmartMemberships& memberships,
                                     std::stop_token stop, const PlaybackFacts& playback) {
    SmartSelection selection;
    const auto rules_json = payload.value(QStringLiteral("smart_playlist_rules"));
    if (rules_json.isUndefined()) {
        // local_playlists.py:155-160: without rules the stored paths are the list.
        selection.applicable = false;
        return selection;
    }
    if (!rules_json.isObject()) {
        selection.error = QStringLiteral("Invalid smart playlist rules document");
        return selection;
    }
    const auto data = payload.value(QStringLiteral("smart_playlist_data"));
    const auto prefs = smart_preferences_of(data.isObject() ? data.toObject() : QJsonObject{});
    // Match unchecked means all media remain candidates; native evaluation
    // still applies limits, checked-only and ordering preferences.

    try {
        if (prefs.check_rules) validate_smart_rules_shape(rules_json.toObject());
        std::vector<ipod::SmartTrack> rows;
        std::vector<std::string> paths;
        rows.reserve(tracks.size());
        paths.reserve(tracks.size());
        std::uint64_t id = 0;
        for (const auto& track : tracks) {
            // A host track without a local file cannot be part of a local playlist.
            if (!track.local_path) continue;
            ++id;
            rows.push_back(track_of(track, id, playback));
            #ifdef _WIN32
            paths.push_back(QString::fromStdWString(track.local_path->native()).toUtf8().toStdString());
            #else
            paths.push_back(track.local_path->generic_string());
            #endif
        }

        ipod::SmartEvaluationOptions options(now_unix);
        options.playlists = memberships.empty() ? nullptr : &memberships;
        options.stop = stop;
        // Periodic live refreshes should not reshuffle unchanged candidates.
        if (const auto id = payload.value("playlist_id").toInteger(); id != 0)
            options.random_seed = static_cast<std::uint64_t>(id);
        if (payload.value("local_order").toString() == QLatin1String("longest"))
            options.order = ipod::SmartSelectionOrder::longest_first;
        const auto rules = prefs.check_rules ? smart_rules_of(rules_json.toObject()) : ipod::SmartRules{};
        const auto result = ipod::evaluate_smart_playlist_detailed(prefs, rules, rows, options);
        selection.rule_evaluations = result.rule_evaluations;
        selection.paths.reserve(result.track_ids.size());
        for (const auto track_id : result.track_ids) {
            if (track_id < 1 || track_id > paths.size()) continue;
            selection.paths.push_back(paths[static_cast<std::size_t>(track_id - 1)]);
        }
    } catch (const std::exception& failure) {
        selection.error = QString::fromUtf8(failure.what());
    }
    return selection;
}

} // namespace deintunes::desktop::qt


