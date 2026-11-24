// SPDX-License-Identifier: MIT
// Evaluating a stored smart playlist against the host library.
//
// Reference: sync/spl_evaluator.py (spl_update_from_parsed), the writers
// itunesdb_writer/mhod_spl_writer.py (prefs_from_parsed, rules_from_parsed) and
// application/local_playlists.py:40-48/150-183, which evaluates a playlist and
// stores the matches as its `local_paths`.
//
// The port has no second evaluator: the JSON payload is turned into the native
// rule structures of smart_playlist.hpp and handed to the ported evaluator
// (smart_evaluation.hpp). The rows come from an opened PC index, so a rule on a
// field that index does not carry is *unavailable* and raises instead of quietly
// matching nothing.
#pragma once
#include "deintunes/desktop/library.hpp"
#include "deintunes/ipod/smart_evaluation.hpp"
#include "smart_rules.hpp"
#include <QJsonObject>
#include <QString>
#include <cstdint>
#include <span>
#include <map>
#include <utility>
#include <stop_token>
#include <string>
#include <vector>

namespace deintunes::desktop::qt {
using PlaybackFacts = std::map<std::string, std::pair<std::int64_t, std::int64_t>>;

// smart_playlist_data / smart_playlist_rules of a stored payload, as the native
// structures the evaluator compiles.
ipod::SmartPreferences smart_preferences_of(const QJsonObject& data);
ipod::SmartRules smart_rules_of(const QJsonObject& rules);

struct SmartSelection {
    // The matching files in the evaluator's order, ready for `local_paths`.
    std::vector<std::string> paths;
    std::uint64_t rule_evaluations = 0;
    // False only for a regular playlist without a rules object. Unchecking
    // Match still applies checked-only, limits and ordering to all candidates.
    bool applicable = true;
    // Why the playlist cannot be evaluated (an unsupported field, a missing
    // playlist, a broken rule). Empty on success.
    QString error;
};

// Evaluates `payload` against the tracks of an opened PC index. Tracks without a
// local path cannot be part of a local playlist and are skipped.
SmartSelection select_smart_playlist(const QJsonObject& payload,
                                     std::span<const LibraryTrack> tracks,
                                     std::int64_t now_unix,
                                     const ipod::SmartMemberships& memberships = {},
                                     std::stop_token stop = {}, const PlaybackFacts& playback = {});

} // namespace deintunes::desktop::qt
