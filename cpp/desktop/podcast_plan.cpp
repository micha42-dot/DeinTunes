// SPDX-License-Identifier: MIT
// Per-feed slot planning. Reference: podcasts/podcast_sync.py.
#include "podcast_plan.hpp"
#include <QString>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace deintunes::desktop::qt {
namespace {

using OnDevice = std::vector<std::pair<std::size_t, const DevicePodcastTrack*>>;

std::string lowered(const std::string& value) {
    if (value.empty()) return {};
    const auto text = QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
    return text.toLower().toUtf8().toStdString();
}

struct TrackIndex {
    std::map<std::string, const DevicePodcastTrack*> by_enclosure;
    std::map<std::pair<std::string, std::string>, const DevicePodcastTrack*> by_title_album;
};

TrackIndex index_tracks(const std::vector<DevicePodcastTrack>& tracks) {
    TrackIndex index;
    for (const auto& track : tracks) {
        if (!(track.media_type & 0x04)) continue;
        if (!track.enclosure_url.empty()) index.by_enclosure[track.enclosure_url] = &track;
        if (!track.title.empty() && !track.album.empty())
            index.by_title_album[{lowered(track.title), lowered(track.album)}] = &track;
    }
    return index;
}

const DevicePodcastTrack* find_track(const TrackIndex& index, const PodcastEpisode& episode,
                                     const PodcastFeed& feed) {
    if (!episode.audio_url.empty())
        if (const auto found = index.by_enclosure.find(episode.audio_url); found != index.by_enclosure.end())
            return found->second;
    if (!episode.title.empty() && !feed.title.empty())
        if (const auto found = index.by_title_album.find({lowered(episode.title), lowered(feed.title)});
            found != index.by_title_album.end())
            return found->second;
    return nullptr;
}

std::uint64_t track_play_count(const DevicePodcastTrack& track) {
    return std::max<std::uint64_t>(track.play_count, track.recent_play_count);
}

// _AGE_THRESHOLDS; -1 for "never" and for values the reference does not know.
std::int64_t age_threshold(const std::string& key) {
    static const std::map<std::string, std::int64_t> thresholds{
        {"immediate", 0},      {"1_day", 86400},     {"3_days", 86400 * 3},
        {"1_week", 86400 * 7}, {"2_weeks", 86400 * 14}, {"1_month", 86400 * 30},
        {"2_months", 86400 * 60}, {"3_months", 86400 * 90}};
    const auto found = thresholds.find(key);
    return found == thresholds.end() ? -1 : found->second;
}

// _should_clear_episode()
bool should_clear(const DevicePodcastTrack& track, const PodcastFeed& feed, std::int64_t now) {
    if (feed.clear_when_listened && track_play_count(track) > 0) return true;
    const auto max_age = age_threshold(feed.clear_older_than);
    if (max_age >= 0 && track.date_added != 0 && now - track.date_added > max_age) return true;
    return false;
}

// _pick_candidates(): the indices of episodes that may fill a slot.
std::vector<std::size_t> pick_candidates(const PodcastFeed& feed, const std::set<std::string>& on_ipod_guids,
                                         std::size_t count, bool restart_when_no_newer) {
    std::vector<std::size_t> available;
    if (count == 0) return available;
    for (std::size_t at = 0; at < feed.episodes.size(); ++at) {
        const auto& episode = feed.episodes[at];
        if (episode.status == podcast_status_on_ipod) continue;
        if (on_ipod_guids.count(episode.guid) != 0) continue;
        if (feed.clear_when_listened && episode_was_listened(episode)) continue;
        if (episode.audio_url.empty()) continue; // a slot needs a download URL
        available.push_back(at);
    }
    if (available.empty()) return available;

    const auto by_date = [&feed](std::size_t left, std::size_t right) {
        return feed.episodes[left].pub_date < feed.episodes[right].pub_date;
    };
    if (feed.fill_mode != "next") {
        // "newest": the most recently published episodes come first.
        std::stable_sort(available.begin(), available.end(),
                         [&by_date](std::size_t left, std::size_t right) {
                             if (by_date(left, right)) return false;
                             if (by_date(right, left)) return true;
                             return false;
                         });
        return {available.begin(), available.begin() + static_cast<std::ptrdiff_t>(std::min(count, available.size()))};
    }

    // "next": continue after the newest episode the device already holds.
    std::stable_sort(available.begin(), available.end(), by_date);
    std::int64_t latest = 0;
    bool has_on_ipod = false;
    for (const auto& episode : feed.episodes) {
        if (on_ipod_guids.count(episode.guid) == 0) continue;
        if (!has_on_ipod || episode.pub_date > latest) latest = episode.pub_date;
        has_on_ipod = true;
    }
    if (has_on_ipod) {
        std::vector<std::size_t> after;
        for (const auto at : available)
            if (feed.episodes[at].pub_date > latest) after.push_back(at);
        if (!after.empty())
            return {after.begin(), after.begin() + static_cast<std::ptrdiff_t>(std::min(count, after.size()))};
        if (!restart_when_no_newer) return {};
    }
    return {available.begin(), available.begin() + static_cast<std::ptrdiff_t>(std::min(count, available.size()))};
}

struct Decision {
    std::vector<std::size_t> remove, add;
};

// _plan_newest_mode(): the device keeps the newest `episode_slots` episodes.
Decision plan_newest_mode(const PodcastFeed& feed, const OnDevice& on_device) {
    std::vector<std::size_t> eligible;
    for (std::size_t at = 0; at < feed.episodes.size(); ++at)
        if (!feed.episodes[at].audio_url.empty()) eligible.push_back(at);
    std::stable_sort(eligible.begin(), eligible.end(), [&feed](std::size_t left, std::size_t right) {
        return feed.episodes[left].pub_date > feed.episodes[right].pub_date;
    });

    std::map<std::string, const DevicePodcastTrack*> track_of;
    for (const auto& entry : on_device) track_of[feed.episodes[entry.first].guid] = entry.second;

    std::vector<std::size_t> wanted;
    std::set<std::string> seen;
    for (const auto at : eligible) {
        if (wanted.size() >= feed.episode_slots) break;
        const auto& episode = feed.episodes[at];
        if (!seen.insert(episode.guid).second) continue;
        if (feed.clear_when_listened) {
            const auto found = track_of.find(episode.guid);
            if (episode_was_listened(episode, found == track_of.end() ? nullptr : found->second)) continue;
        }
        wanted.push_back(at);
    }

    std::set<std::string> wanted_guids, on_ipod_guids;
    for (const auto at : wanted) wanted_guids.insert(feed.episodes[at].guid);
    for (const auto& entry : on_device) on_ipod_guids.insert(feed.episodes[entry.first].guid);

    std::vector<std::size_t> to_remove, to_add;
    for (const auto& entry : on_device)
        if (wanted_guids.count(feed.episodes[entry.first].guid) == 0) to_remove.push_back(entry.first);
    for (const auto at : wanted)
        if (on_ipod_guids.count(feed.episodes[at].guid) == 0) to_add.push_back(at);

    Decision decision;
    const auto paired = std::min(to_remove.size(), to_add.size());
    if (feed.clear_method != "replace") {
        decision.remove = to_remove;
        decision.add = to_add;
        return decision;
    }
    // "replace" only removes with a partner, but an over-budget device is
    // trimmed back to the slot count regardless.
    const auto free_slots = feed.episode_slots > on_device.size() ? feed.episode_slots - on_device.size() : 0;
    const auto extra_adds = std::min(to_add.size() - paired, free_slots);
    const auto final_count = on_device.size() + extra_adds;
    const auto overflow = final_count > feed.episode_slots ? final_count - feed.episode_slots : 0;
    const auto extra_removes = std::min(to_remove.size() - paired, overflow);
    decision.remove.assign(to_remove.begin(),
                           to_remove.begin() + static_cast<std::ptrdiff_t>(paired + extra_removes));
    decision.add.assign(to_add.begin(), to_add.begin() + static_cast<std::ptrdiff_t>(paired + extra_adds));
    return decision;
}

// _plan_next_mode(): clear what matches the rules, then continue after the
// newest episode the device holds.
Decision plan_next_mode(const PodcastFeed& feed, const OnDevice& on_device, std::int64_t now) {
    OnDevice to_clear, staying;
    for (const auto& entry : on_device) {
        if (should_clear(*entry.second, feed, now)) to_clear.push_back(entry);
        else staying.push_back(entry);
    }
    std::set<std::string> staying_guids, current_guids;
    for (const auto& entry : staying) staying_guids.insert(feed.episodes[entry.first].guid);
    for (const auto& entry : on_device) current_guids.insert(feed.episodes[entry.first].guid);

    const auto slots_to_fill = feed.episode_slots > staying.size() ? feed.episode_slots - staying.size() : 0;
    auto candidate_count = slots_to_fill;
    // "replace" also needs candidates to swap with the cleared episodes.
    if (feed.clear_method == "replace" && to_clear.size() > candidate_count) candidate_count = to_clear.size();
    const auto replaces = feed.clear_method == "replace";
    // In "replace" mode the next position is measured from the current device
    // content, so an older unplayed episode is not mistaken for a replacement.
    const auto candidates =
        pick_candidates(feed, replaces ? current_guids : staying_guids, candidate_count, !replaces);

    Decision decision;
    if (replaces) {
        const auto paired = std::min(to_clear.size(), candidates.size());
        for (std::size_t at = 0; at < paired; ++at) decision.remove.push_back(to_clear[at].first);
        const auto on_ipod_after = on_device.size() - paired;
        const auto extra_room = feed.episode_slots > on_ipod_after ? feed.episode_slots - on_ipod_after : 0;
        const auto add_count = std::min(paired + extra_room, candidates.size());
        for (std::size_t at = 0; at < add_count; ++at) decision.add.push_back(candidates[at]);
        return decision;
    }
    for (const auto& entry : to_clear) decision.remove.push_back(entry.first);
    const auto fill_count = std::min(slots_to_fill, candidates.size());
    for (std::size_t at = 0; at < fill_count; ++at) decision.add.push_back(candidates[at]);
    return decision;
}

} // namespace

PodcastSlotPlan plan_podcast_slots(const std::vector<PodcastFeed>& feeds,
                                   const std::vector<DevicePodcastTrack>& tracks, std::int64_t now) {
    const auto index = index_tracks(tracks);
    PodcastSlotPlan plan;
    for (std::size_t feed_at = 0; feed_at < feeds.size(); ++feed_at) {
        const auto& feed = feeds[feed_at];
        if (!feed.subscribed) continue;
        // Only episodes linked to a real device track take part.
        OnDevice on_device;
        for (std::size_t at = 0; at < feed.episodes.size(); ++at) {
            const auto& episode = feed.episodes[at];
            if (episode.status != podcast_status_on_ipod || episode.ipod_db_track_id == 0) continue;
            if (const auto* track = find_track(index, episode, feed)) on_device.emplace_back(at, track);
        }
        auto decision = feed.fill_mode == "newest" ? plan_newest_mode(feed, on_device)
                                                   : plan_next_mode(feed, on_device, now);

        // Final trim: never leave the feed above its slot count, even when
        // nothing was cleared (for example after reducing the slots).
        std::set<std::uint32_t> removed_ids;
        for (const auto at : decision.remove) removed_ids.insert(feed.episodes[at].ipod_db_track_id);
        OnDevice staying;
        for (const auto& entry : on_device)
            if (removed_ids.count(feed.episodes[entry.first].ipod_db_track_id) == 0) staying.push_back(entry);
        const auto total_after = staying.size() + decision.add.size();
        if (total_after > feed.episode_slots) {
            const auto overflow = total_after - feed.episode_slots;
            std::stable_sort(staying.begin(), staying.end(), [](const auto& left, const auto& right) {
                return left.second->date_added < right.second->date_added;
            });
            for (std::size_t at = 0; at < std::min(overflow, staying.size()); ++at)
                decision.remove.push_back(staying[at].first);
        }

        std::map<std::size_t, const DevicePodcastTrack*> track_of;
        for (const auto& entry : on_device) track_of[entry.first] = entry.second;
        for (const auto at : decision.remove) {
            plan.remove.push_back(PlannedEpisode{feed_at, at});
            if (const auto found = track_of.find(at); found != track_of.end())
                plan.bytes_to_remove += found->second->size_bytes;
        }
        for (const auto at : decision.add) {
            plan.add.push_back(PlannedEpisode{feed_at, at});
            plan.bytes_to_add += feed.episodes[at].size_bytes;
        }
    }
    return plan;
}

} // namespace deintunes::desktop::qt
