// SPDX-License-Identifier: MIT
// Read-only sync preview of the open device (reference: gui/syncReview.py and
// gui/syncSummary.py), composed from plan_podcast_slots and the episode files.
#include "sync_plan.hpp"
#include "podcast_plan.hpp"
#include <cstdio>
#include <filesystem>
#include <utility>

namespace deintunes::desktop::qt {
namespace {

// 1024-based size with one decimal, like the reference's formatter.
std::string human_bytes(std::uint64_t bytes) {
    constexpr double kKb = 1024.0;
    const auto value = static_cast<double>(bytes);
    const auto format = [](double number, const char* unit) {
        char buffer[32];
        std::snprintf(buffer, sizeof buffer, "%.1f %s", number, unit);
        return std::string(buffer);
    };
    if (value >= kKb * kKb * kKb) return format(value / (kKb * kKb * kKb), "GB");
    if (value >= kKb * kKb) return format(value / (kKb * kKb), "MB");
    if (value >= kKb) return format(value / kKb, "KB");
    return std::to_string(bytes) + (bytes == 1 ? " Byte" : " Bytes");
}

std::uint64_t device_size_of(const std::vector<DevicePodcastTrack>& tracks, std::uint32_t track_id) {
    for (const auto& track : tracks)
        if (track.track_id == track_id) return track.size_bytes;
    return 0;
}

// File size of a downloaded episode; 0 when the path is empty or gone.
std::uint64_t downloaded_size(const PodcastEpisode& episode, bool& present) {
    present = false;
    if (episode.downloaded_path.empty()) return 0;
    std::error_code error;
    const std::filesystem::path file(episode.downloaded_path);
    if (!std::filesystem::is_regular_file(file, error) || error) return 0;
    present = true;
    const auto size = std::filesystem::file_size(file, error);
    return error ? 0 : static_cast<std::uint64_t>(size);
}

std::string item_title(const PodcastEpisode& episode) {
    return episode.title.empty() ? episode.guid : episode.title;
}

} // namespace

std::size_t SyncPlan::count(SyncPlanItem::Action action) const {
    std::size_t total = 0;
    for (const auto& item : items)
        if (item.action == action) ++total;
    return total;
}

SyncPlan plan_podcast_sync(const std::vector<PodcastFeed>& feeds,
                           const std::vector<DevicePodcastTrack>& tracks,
                           std::int64_t now, std::uint64_t free_bytes) {
    SyncPlan plan;
    plan.free_bytes = free_bytes;
    const auto slots = plan_podcast_slots(feeds, tracks, now);
    // The preview keeps the planner's order: the removals first, then the
    // additions, so it reads like the list the reference confirms.
    for (const auto& entry : slots.remove) {
        if (entry.feed >= feeds.size() || entry.episode >= feeds[entry.feed].episodes.size()) continue;
        const auto& feed = feeds[entry.feed];
        const auto& episode = feed.episodes[entry.episode];
        SyncPlanItem item;
        item.action = SyncPlanItem::Action::remove;
        item.show = feed.title;
        item.title = item_title(episode);
        if (episode.ipod_db_track_id) item.bytes = device_size_of(tracks, episode.ipod_db_track_id);
        plan.bytes_to_remove += item.bytes;
        plan.items.push_back(std::move(item));
    }
    for (const auto& entry : slots.add) {
        if (entry.feed >= feeds.size() || entry.episode >= feeds[entry.feed].episodes.size()) continue;
        const auto& feed = feeds[entry.feed];
        const auto& episode = feed.episodes[entry.episode];
        SyncPlanItem item;
        item.show = feed.title;
        item.title = item_title(episode);
        bool present = false;
        item.bytes = downloaded_size(episode, present);
        // A wanted episode that is not on disk stays off the device for now.
        item.action = present ? SyncPlanItem::Action::add : SyncPlanItem::Action::skip;
        if (present) plan.bytes_to_add += item.bytes;
        plan.items.push_back(std::move(item));
    }
    // Removals free their space before the additions need it.
    plan.fits = plan.bytes_to_add <= plan.free_bytes + plan.bytes_to_remove;
    return plan;
}

std::string sync_plan_summary(const SyncPlan& plan, bool english) {
    if (!plan.error.empty()) return plan.error;
    const auto pick = [english](const char* german, const char* english_text) {
        return std::string(english ? english_text : german);
    };
    std::string out = std::to_string(plan.count(SyncPlanItem::Action::remove)) +
                      pick(" entfernen · ", " remove · ") +
                      std::to_string(plan.count(SyncPlanItem::Action::add)) +
                      pick(" übertragen · ", " transfer · ") +
                      std::to_string(plan.count(SyncPlanItem::Action::skip)) +
                      pick(" nicht geladen · ", " not downloaded · ") +
                      human_bytes(plan.bytes_to_add) + pick(" benötigt, ", " needed, ") +
                      human_bytes(plan.free_bytes + plan.bytes_to_remove) +
                      pick(" verfügbar", " available");
    if (!plan.fits && plan.count(SyncPlanItem::Action::add) != 0) {
        out += pick("\nDer Platz reicht nicht: die Übertragung würde abgelehnt.",
                    "\nNot enough space: the transfer would be refused.");
    }
    return out;
}

std::vector<std::string> sync_plan_lines(const SyncPlan& plan, bool english) {
    std::vector<std::string> lines;
    lines.reserve(plan.items.size());
    for (const auto& item : plan.items) {
        std::string line = item.action == SyncPlanItem::Action::remove
                               ? "- "
                               : item.action == SyncPlanItem::Action::add ? "+ " : "· ";
        if (!item.show.empty()) line += item.show + " — ";
        line += item.title;
        if (item.bytes != 0) line += " (" + human_bytes(item.bytes) + ")";
        if (item.action == SyncPlanItem::Action::skip)
            line += english ? " [not downloaded]" : " [nicht heruntergeladen]";
        lines.push_back(std::move(line));
    }
    return lines;
}

} // namespace deintunes::desktop::qt


