// SPDX-License-Identifier: MIT
#include "smart_library.hpp"
#include "itunes_library.hpp"
#include "playback_store.hpp"
#include "playlist_file.hpp"
#include "podcast_model.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include <QFileInfo>
#include <QDateTime>
#include <QJsonArray>
#include <QDir>
#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace deintunes::desktop::qt {
namespace {
void references(const SmartRuleGroup& group, std::set<std::uint64_t>& ids) {
    for (const auto& entry : group.entries)
        if (entry.is_group && entry.group) references(*entry.group, ids);
        else if (!entry.is_group && entry.rule.field_id == 0x28) ids.insert(entry.rule.from_value);
}
}
std::shared_ptr<const LibrarySnapshot> playlist_library_snapshot(
    const LibrarySnapshot* indexed, const std::vector<PodcastFeed>& feeds,
    const std::filesystem::path& directory, bool include_archived) {
    auto result = indexed ? std::make_shared<LibrarySnapshot>(*indexed) : std::make_shared<LibrarySnapshot>();
    result->host_index = true; result->host_playlist_projection = true;
    if (!indexed) result->source_path = directory / "podcasts" / "subscriptions.json";
    // Building the duplicate and ID tables for the entire music collection is
    // only necessary if an episode could actually join it.
    const bool has_candidates = std::any_of(feeds.begin(), feeds.end(), [&](const auto& feed) {
        return std::any_of(feed.episodes.begin(), feed.episodes.end(), [&](const auto& episode) {
            return !episode.downloaded_path.empty() || (include_archived && episode.archived);
        });
    });
    std::unordered_map<std::string, std::size_t> paths;
    std::unordered_set<std::uint32_t> ids;
    if (has_candidates) {
        paths.reserve(result->tracks.size());
        ids.reserve(result->tracks.size());
        for (std::size_t i = 0; i < result->tracks.size(); ++i) {
            const auto& row = result->tracks[i]; ids.insert(row.id);
            if (row.local_path) paths.emplace(PlaybackStore::key(*row.local_path), i);
        }
    }
    std::uint32_t next = 1;
    for (const auto& feed : feeds) for (const auto& episode : feed.episodes) {
        const bool remote = include_archived && episode.archived;
        if (episode.downloaded_path.empty() && !remote) continue;
        const auto file = path_from_utf8(episode.downloaded_path);
        const QFileInfo info(QString::fromStdWString(file.wstring()));
        const bool local = !file.empty() && info.isFile();
        if (!local && !remote) continue;
        const auto episode_key = remote ? itunes_episode_key(feed,episode) : std::string{};
        const auto key = local ? PlaybackStore::key(file) : episode_key;
        const auto existing = paths.find(key);
        if (existing != paths.end()) {
            auto& row = result->tracks[existing->second];
            row.category = MediaCategory::podcasts; row.media_type = 4;
            if (remote) row.episode_key = episode_key;
            continue;
        }
        while (ids.contains(next)) {
            if (next == std::numeric_limits<std::uint32_t>::max()) throw std::runtime_error("No host track identity available");
            ++next;
        }
        LibraryTrack row{}; row.id = next; ids.insert(next);
        if (local) row.local_path = file;
        row.episode_key = episode_key;
        row.title = episode.title; row.artist = feed.author;
        row.album = feed.title; row.genre = feed.category;
        row.category = MediaCategory::podcasts; row.media_type = 4;
        if (episode.duration_seconds) row.duration_ms = static_cast<std::uint64_t>(episode.duration_seconds) * 1000;
        if (episode.pub_date > 0) row.date_released_mac = static_cast<std::uint64_t>(episode.pub_date) + 2082844800ULL;
        if (info.birthTime().isValid() && info.birthTime().toSecsSinceEpoch() > 0)
            row.date_added_mac = static_cast<std::uint64_t>(info.birthTime().toSecsSinceEpoch()) + 2082844800ULL;
        auto metadata = std::make_shared<ipod::SmartTrack>();
        metadata->set_number(0x0C, local ? static_cast<std::uint64_t>(info.size()) : episode.size_bytes);
        metadata->set_number(0x16, episode.play_count);
        metadata->set_date(0x17, episode.last_played);
        metadata->set_date(0x0A, info.lastModified().toSecsSinceEpoch());
        metadata->set_text(0x09, info.suffix().toUtf8().toStdString());
        metadata->set_text(0x36, podcast_plain_description(episode.description).toUtf8().toStdString());
        metadata->set_text(0x37, feed.category);
        metadata->mark_unavailable(0x25); // A feed URL is not proof of cached artwork.
        row.smart_metadata = metadata;
        paths.emplace(key, result->tracks.size()); result->tracks.push_back(std::move(row));
    }
    // Indexed title/artist/album/genre keys are already normalized. Keep them
    // and normalize only real downloads appended to the playlist source.
    if (!indexed || result->search_keys.size() != indexed->tracks.size()) result->search_keys.clear();
    const auto first_key = result->search_keys.size(); result->search_keys.reserve(result->tracks.size());
    for (auto index = first_key; index < result->tracks.size(); ++index) {
        const auto& row = result->tracks[index];
        LibrarySearchKeys keys;
        const std::optional<std::string>* values[]{&row.title, &row.artist, &row.album, &row.genre};
        for (std::size_t i = 0; i < 4; ++i) if (*values[i]) keys.text[i] = ipod::fold_unicode_text(**values[i]);
        result->search_keys.push_back(std::move(keys));
    }
    return result;
}

SmartSelection evaluate_smart_library(const QJsonObject& payload,
    std::span<const LibraryTrack> tracks, const QJsonObject& lookup, std::int64_t now, const PlaybackFacts& playback) {
    ipod::SmartMemberships memberships;
    std::unordered_map<std::string, std::uint64_t> paths;
    std::uint64_t evaluations = 0;
    std::set<std::uint64_t> active;
    const auto root_id = static_cast<std::uint64_t>(payload.value("playlist_id").toInteger());
    if (root_id) active.insert(root_id);
    std::function<void(std::uint64_t)> resolve;
    resolve = [&](std::uint64_t id) {
        if (memberships.contains(id)) return;
        if (active.contains(id)) throw std::runtime_error("Playlist reference cycle");
        if (active.size() >= 32 || memberships.size() >= 256) throw std::runtime_error("Playlist dependency budget exceeded");
        const auto value = lookup.value(QString::number(id));
        if (!value.isObject()) throw std::runtime_error("Referenced playlist is missing: " + std::to_string(id));
        active.insert(id);
        const auto object = value.toObject();
        const auto prefs = parse_smart_preferences(object.value("smart_playlist_data").toObject());
        QJsonArray selected = object.value("local_paths").toArray();
        if (object.value("smart_playlist_rules").isObject() && prefs.live_update) {
            std::set<std::uint64_t> dependencies;
            if (prefs.check_rules) references(parse_smart_rules(object.value("smart_playlist_rules").toObject()), dependencies);
            for (const auto dependency : dependencies) resolve(dependency);
            const auto result = select_smart_playlist(object, tracks, now, memberships, {}, playback);
            if (!result.error.isEmpty()) throw std::runtime_error(result.error.toUtf8().toStdString());
            evaluations += result.rule_evaluations;
            if (evaluations > 20000000) throw std::runtime_error("Playlist evaluation budget exceeded");
            selected = {}; for (const auto& path : result.paths) selected.append(QString::fromStdString(path));
        }
        auto& members = memberships[id];
        for (const auto& path : selected) {
            if (!path.isString()) throw std::runtime_error("Invalid playlist membership path");
            const auto found = paths.find(PlaybackStore::key(path_from_utf8(path.toString().toUtf8().toStdString())));
            if (found != paths.end()) members.insert(found->second);
        }
        active.erase(id);
    };
    try {
        std::set<std::uint64_t> dependencies;
        if (parse_smart_preferences(payload.value("smart_playlist_data").toObject()).check_rules)
            references(parse_smart_rules(payload.value("smart_playlist_rules").toObject()), dependencies);
        if (!dependencies.empty()) {
            paths.reserve(tracks.size());
            std::uint64_t row_id = 0;
            for (const auto& row : tracks)
                if (row.local_path) paths.emplace(PlaybackStore::key(*row.local_path), ++row_id);
        }
        for (const auto id : dependencies) resolve(id);
        auto result = select_smart_playlist(payload, tracks, now, memberships, {}, playback);
        result.rule_evaluations += evaluations;
        if (result.rule_evaluations > 20000000) throw std::runtime_error("Playlist evaluation budget exceeded");
        return result;
    } catch (const std::exception& failure) { SmartSelection result; result.error = QString::fromUtf8(failure.what()); return result; }
}
}
