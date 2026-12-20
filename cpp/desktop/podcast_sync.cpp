// SPDX-License-Identifier: MIT
// Reconciles subscriptions with the podcast tracks the device holds. Reference:
// retained iOpenPod podcasts/podcast_sync.py (PodcastTrackMatcher).
#include "podcast_sync.hpp"
#include "playlist_file.hpp"
#include <QString>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <system_error>
#include <utility>
#include <variant>

namespace deintunes::desktop::qt {
namespace {

using ipod::DatabaseContent;
using ipod::MediaRecord;
using ipod::RecordIndex;

// MHOD types the matcher reads: Title, Album and Podcast Enclosure URL.
constexpr std::uint32_t mhod_title = 1, mhod_album = 3, mhod_podcast_enclosure_url = 15;
// MEDIA_TYPE_PODCAST: the matcher only indexes tracks that carry it.
constexpr std::uint32_t media_type_podcast = 0x04;

std::uint64_t number(const DatabaseContent& database, const RecordIndex& record, std::string_view name) {
    const auto value = database.field(record, name);
    if (!value) return 0;
    if (const auto* unsigned_value = std::get_if<std::uint64_t>(&*value)) return *unsigned_value;
    if (const auto* signed_value = std::get_if<std::int64_t>(&*value))
        return *signed_value < 0 ? 0 : static_cast<std::uint64_t>(*signed_value);
    if (const auto* real = std::get_if<float>(&*value))
        return *real <= 0.0f ? 0 : static_cast<std::uint64_t>(*real);
    return 0; // a range field carries no number
}

// Last definition wins, matching how a parsed track dict is filled.
std::string text_of(const MediaRecord& record, std::uint32_t type) {
    std::string result;
    for (const auto& object : record.metadata)
        if (object.type && *object.type == type && object.text) result = *object.text;
    return result;
}

// Python lowercases with full Unicode semantics, so the device side does too.
std::string lowered(const std::string& value) {
    if (value.empty()) return {};
    const auto text = QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
    return text.toLower().toUtf8().toStdString();
}

std::uint64_t track_play_count(const DevicePodcastTrack& track) {
    return std::max<std::uint64_t>(track.play_count, track.recent_play_count);
}

// _update_episode_playback_from_track()
bool update_playback_from_track(PodcastEpisode& episode, const DevicePodcastTrack& track) {
    bool changed = false;
    const bool not_listened = episode.listened_override && !*episode.listened_override;
    if (track.recent_play_count > 0 && not_listened) {
        episode.listened_override.reset();
        changed = true;
    }
    if (episode.listened_override && !*episode.listened_override) return changed;

    const auto play_count = track_play_count(track);
    if (play_count > episode.play_count) {
        episode.play_count = static_cast<std::uint32_t>(std::min<std::uint64_t>(play_count, 0xffffffffULL));
        changed = true;
    }
    if (track.last_played > episode.last_played) {
        episode.last_played = track.last_played;
        changed = true;
    }
    return changed;
}

// Header field +0x6C: the timezone offset the database was written with.
std::optional<std::int32_t> database_timezone_offset(const std::filesystem::path& database) {
    std::ifstream input(database, std::ios::binary);
    if (!input) return std::nullopt;
    std::array<char, 0x70> head{};
    input.read(head.data(), static_cast<std::streamsize>(head.size()));
    if (input.gcount() < static_cast<std::streamsize>(head.size())) return std::nullopt;
    if (std::string_view(head.data(), 4) != "mhbd") return std::nullopt;
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(head.data() + 0x6c);
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(bytes[0]) |
                                     (static_cast<std::uint32_t>(bytes[1]) << 8) |
                                     (static_cast<std::uint32_t>(bytes[2]) << 16) |
                                     (static_cast<std::uint32_t>(bytes[3]) << 24));
}

std::vector<std::uint8_t> device_preferences(const std::filesystem::path& device_root) {
    std::ifstream input(device_root / "iPod_Control" / "Device" / "Preferences", std::ios::binary);
    if (!input) return {};
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

bool file_present(const std::string& path) {
    if (path.empty()) return false;
    std::error_code ignored;
    return std::filesystem::exists(path_from_utf8(path), ignored);
}

} // namespace

std::vector<DevicePodcastTrack> read_device_podcast_tracks(const DatabaseContent& database,
                                                          const ipod::DeviceTimeContext& time) {
    std::vector<DevicePodcastTrack> tracks;
    tracks.reserve(database.tracks.size());
    for (const auto& row : database.tracks) {
        DevicePodcastTrack track;
        track.track_id = static_cast<std::uint32_t>(number(database, row.chunk, "track_id"));
        track.media_type = static_cast<std::uint32_t>(number(database, row.chunk, "media_type"));
        track.play_count = static_cast<std::uint32_t>(number(database, row.chunk, "play_count_1"));
        track.size_bytes = number(database, row.chunk, "size");
        // The database stores Mac seconds; the retained parser exposes Unix ones.
        const auto played = static_cast<std::uint32_t>(number(database, row.chunk, "last_played"));
        track.last_played = played == 0 ? 0 : time.mac_to_unix(played);
        const auto added = static_cast<std::uint32_t>(number(database, row.chunk, "date_added"));
        track.date_added = added == 0 ? 0 : time.mac_to_unix(added);
        track.title = text_of(row, mhod_title);
        track.album = text_of(row, mhod_album);
        track.enclosure_url = text_of(row, mhod_podcast_enclosure_url);
        tracks.push_back(std::move(track));
    }
    return tracks;
}

ipod::DeviceTimeContext read_device_time(const std::filesystem::path& device_root,
                                         const std::filesystem::path& database) {
    return ipod::read_device_time_context(device_preferences(device_root),
                                          database_timezone_offset(database));
}

ipod::PlayCountMerge apply_play_counts(std::vector<DevicePodcastTrack>& tracks,
                                       std::span<const ipod::PlayCountEntry> entries,
                                       const ipod::DeviceTimeContext& time) {
    // The counters are the merge's working set; the view only keeps the three
    // fields the matcher and the planner read back.
    std::vector<ipod::PlaybackCounters> counters(tracks.size());
    for (std::size_t at = 0; at < tracks.size(); ++at)
        counters[at].play_count = tracks[at].play_count;
    const auto merged = ipod::merge_play_counts(entries, counters, time);
    for (std::size_t at = 0; at < tracks.size(); ++at) {
        tracks[at].play_count = counters[at].play_count;
        tracks[at].recent_play_count = counters[at].recent_play_count;
        if (counters[at].last_played > tracks[at].last_played)
            tracks[at].last_played = counters[at].last_played;
    }
    return merged;
}

bool episode_was_listened(const PodcastEpisode& episode, const DevicePodcastTrack* track) {
    if (episode.listened_override) return *episode.listened_override;
    const auto on_device = track ? track_play_count(*track) : 0;
    return episode.play_count > 0 || on_device > 0;
}

PodcastTrackIndex build_podcast_track_index(const std::vector<DevicePodcastTrack>& tracks) {
    // The index is built once and keeps the last definition of a key, exactly
    // like the reference constructor.
    PodcastTrackIndex index;
    for (const auto& track : tracks) {
        if (!(track.media_type & media_type_podcast)) continue;
        if (!track.enclosure_url.empty()) index.by_enclosure[track.enclosure_url] = &track;
        if (!track.title.empty() && !track.album.empty())
            index.by_title_album[{lowered(track.title), lowered(track.album)}] = &track;
    }
    return index;
}

bool reconcile_feed(PodcastFeed& feed, const PodcastTrackIndex& index,
                    const std::function<bool(const std::string&)>& file_exists) {
    const auto exists = file_exists ? file_exists : file_present;
    const auto feed_title = lowered(feed.title);
    bool changed = false;

    for (auto& episode : feed.episodes) {
        const DevicePodcastTrack* matched = nullptr;
        if (!episode.audio_url.empty()) {
            const auto found = index.by_enclosure.find(episode.audio_url);
            if (found != index.by_enclosure.end()) matched = found->second;
        }
        // The album of a podcast track is the show title, so the fallback key
        // pairs the episode title with the title of its feed.
        if (!matched && !episode.title.empty() && !feed.title.empty()) {
            const auto found = index.by_title_album.find({lowered(episode.title), feed_title});
            if (found != index.by_title_album.end()) matched = found->second;
        }

        if (matched) {
            if (update_playback_from_track(episode, *matched)) changed = true;
            if (episode.ipod_db_track_id != matched->track_id ||
                episode.status != podcast_status_on_ipod) {
                episode.ipod_db_track_id = matched->track_id;
                episode.status = std::string(podcast_status_on_ipod);
                changed = true;
            }
            continue;
        }

        // No longer on the device: clear the stale link and derive the state
        // from the local file, keeping a transfer that is currently running.
        if (episode.ipod_db_track_id != 0) {
            episode.ipod_db_track_id = 0;
            changed = true;
        }
        if (episode.status == podcast_status_downloading) continue;

        const bool has_local_file = !episode.downloaded_path.empty() && exists(episode.downloaded_path);
        if (!has_local_file && !episode.downloaded_path.empty()) {
            episode.downloaded_path.clear();
            changed = true;
        }
        const auto next_status = has_local_file ? podcast_status_downloaded : podcast_status_not_downloaded;
        if (episode.status != next_status) {
            episode.status = std::string(next_status);
            changed = true;
        }
    }
    return changed;
}

bool reconcile_feed(PodcastFeed& feed, const std::vector<DevicePodcastTrack>& tracks,
                    const std::function<bool(const std::string&)>& file_exists) {
    return reconcile_feed(feed, build_podcast_track_index(tracks), file_exists);
}

std::vector<PodcastFeed> device_only_podcast_feeds(const std::vector<DevicePodcastTrack>& tracks,
                                                   const std::vector<PodcastFeed>& feeds) {
    // Everything a subscription already claims stays with that subscription.
    std::set<std::uint32_t> claimed;
    for (const auto& feed : feeds)
        for (const auto& episode : feed.episodes)
            if (episode.ipod_db_track_id != 0) claimed.insert(episode.ipod_db_track_id);

    // The device groups its podcast tracks by show; the show name is the album field
    // (iTunes writes it there, the reference's PodcastTrackMatcher matches on it too).
    std::map<std::string, std::vector<const DevicePodcastTrack*>> groups;
    std::map<std::string, std::string> display;
    for (const auto& track : tracks) {
        if (track.track_id == 0 || claimed.contains(track.track_id)) continue;
        if ((track.media_type & 0x04u) == 0) continue;
        auto name = track.album.empty() ? track.title : track.album;
        if (name.empty()) name = "Podcast";
        auto key = lowered(name);
        if (key.empty()) key = name;
        groups[key].push_back(&track);
        display.emplace(key, name);
    }

    std::vector<PodcastFeed> shows;
    shows.reserve(groups.size());
    for (auto& [key, rows] : groups) {
        PodcastFeed show;
        show.device_only = true;
        show.title = display.at(key);
        show.episodes.reserve(rows.size());
        for (const auto* track : rows) {
            PodcastEpisode episode;
            // A stable identity, so the row keeps its state across reconciliations.
            episode.guid = "device:" + std::to_string(track->track_id);
            episode.title = track->title.empty() ? show.title : track->title;
            episode.audio_url = track->enclosure_url;
            episode.pub_date = track->date_added;
            episode.size_bytes = static_cast<std::uint32_t>(
                std::min<std::uint64_t>(track->size_bytes, 0xffffffffULL));
            episode.ipod_db_track_id = track->track_id;
            episode.play_count = track->play_count;
            episode.last_played = track->last_played;
            episode.status = std::string(podcast_status_on_ipod);
            show.episodes.push_back(std::move(episode));
        }
        // Newest first, the order the page shows a subscribed show in.
        std::stable_sort(show.episodes.begin(), show.episodes.end(),
                         [](const PodcastEpisode& a, const PodcastEpisode& b) {
                             return a.pub_date > b.pub_date;
                         });
        shows.push_back(std::move(show));
    }
    std::sort(shows.begin(), shows.end(), [](const PodcastFeed& a, const PodcastFeed& b) {
        return lowered(a.title) < lowered(b.title);
    });
    return shows;
}

} // namespace deintunes::desktop::qt
