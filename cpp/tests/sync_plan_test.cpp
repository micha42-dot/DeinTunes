// SPDX-License-Identifier: MIT
// Checks the read-only sync preview: removals, transfers, missing downloads,
// byte accounting and the space check. Reference: gui/syncReview.py and
// gui/syncSummary.py on top of plan_podcast_slots.
#include "sync_plan.hpp"
#include "path_text.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop::qt;
namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

constexpr std::int64_t kNow = 1'700'000'000;

struct Temporary {
    std::filesystem::path path;
    Temporary() {
        std::error_code error;
        for (int attempt = 0; attempt < 100; ++attempt) {
            const auto candidate = std::filesystem::temp_directory_path(error) /
                                   ("deintunes-sync-plan-" + std::to_string(attempt));
            if (std::filesystem::create_directories(candidate, error) && !error) {
                path = candidate;
                return;
            }
            error.clear();
        }
        throw std::runtime_error("Cannot create the sync-plan fixture directory");
    }
    ~Temporary() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

PodcastEpisode episode(std::string guid, std::int64_t pub_date) {
    PodcastEpisode entry;
    entry.guid = std::move(guid);
    entry.title = entry.guid;
    entry.audio_url = "https://example.invalid/" + entry.guid + ".mp3";
    entry.pub_date = pub_date;
    entry.size_bytes = 100;
    return entry;
}

void mark_on_ipod(PodcastEpisode& entry, std::uint32_t track_id) {
    entry.status = std::string(podcast_status_on_ipod);
    entry.ipod_db_track_id = track_id;
}

DevicePodcastTrack track(std::uint32_t id, const std::string& guid, std::uint64_t size = 100) {
    DevicePodcastTrack entry;
    entry.track_id = id;
    entry.media_type = 0x04;
    entry.title = guid;
    entry.album = "Sendung";
    entry.enclosure_url = "https://example.invalid/" + guid + ".mp3";
    entry.size_bytes = size;
    entry.date_added = kNow - 3600;
    return entry;
}

PodcastFeed feed(std::string title, std::vector<PodcastEpisode> episodes, std::uint32_t slot_count = 1) {
    PodcastFeed result;
    result.feed_url = "https://example.invalid/" + title + ".xml";
    result.title = std::move(title);
    result.episode_slots = slot_count;
    result.fill_mode = "newest";
    result.clear_method = "remove";
    result.episodes = std::move(episodes);
    return result;
}

std::string download(const std::filesystem::path& directory, const std::string& name, std::size_t bytes) {
    const auto file = directory / fs_path(QString::fromStdString(name));
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    require(bool(out), "Cannot create the downloaded episode");
    const std::string payload(bytes, 'x');
    out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    out.close();
    return qt_path(file).toStdString();
}


bool contains(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

void checks() {
    Temporary temp;
    // ── Nothing to plan. ──
    {
        const auto plan = plan_podcast_sync({}, {}, kNow, 1024);
        require(plan.empty() && plan.fits, "An empty library produced a plan");
        require(plan.count(SyncPlanItem::Action::remove) == 0 &&
                    plan.count(SyncPlanItem::Action::add) == 0 &&
                    plan.count(SyncPlanItem::Action::skip) == 0,
                "An empty plan counts items");
        const auto summary = sync_plan_summary(plan, false);
        require(contains(summary, "0 entfernen") && contains(summary, "0 übertragen") &&
                    contains(summary, "0 nicht geladen"),
                "The empty summary does not report the reference counts");
        require(sync_plan_lines(plan, false).empty(), "An empty plan rendered lines");
    }
    // ── One downloaded episode to add, one that is still missing. ──
    std::vector<PodcastFeed> feeds;
    auto first = episode("ep-1", kNow - 7200);
    first.status = std::string(podcast_status_downloaded);
    first.downloaded_path = download(temp.path, "Grüße aus 東京.mp3", 1000);
    feeds.push_back(feed("Sendung A", {first}, 1));
    reconcile_feed(feeds.front(), std::vector<DevicePodcastTrack>{});
    require(feeds.front().episodes.front().downloaded_path == first.downloaded_path,
            "Reconciliation dropped a downloaded episode on a Unicode path");
    auto missing = episode("ep-2", kNow - 3600);
    feeds.push_back(feed("Sendung B", {missing}, 1));
    {
        const auto plan = plan_podcast_sync(feeds, {}, kNow, 0);
        require(plan.count(SyncPlanItem::Action::add) == 1 &&
                    plan.count(SyncPlanItem::Action::skip) == 1 &&
                    plan.count(SyncPlanItem::Action::remove) == 0,
                "The downloaded and the missing episode were not separated");
        require(plan.bytes_to_add == 1000 && plan.bytes_to_remove == 0,
                "The transfer size is wrong");
        require(!plan.fits, "A plan without free space still reports that it fits");
        const auto summary = sync_plan_summary(plan, false);
        require(contains(summary, "1 übertragen") && contains(summary, "1 nicht geladen") &&
                    contains(summary, "1000 Bytes benötigt") && contains(summary, "Der Platz reicht nicht"),
                "The German summary misses counts, size or the space warning");
        const auto english_summary = sync_plan_summary(plan, true);
        require(contains(english_summary, "0 remove") && contains(english_summary, "1 transfer") &&
                    contains(english_summary, "Not enough space"),
                "The English summary misses counts or the space warning");
        const auto lines = sync_plan_lines(plan, false);
        require(lines.size() == 2, "The plan did not render one line per item");
        require(contains(lines[0], "+ Sendung A") && contains(lines[0], "ep-1") &&
                    contains(lines[0], "1000 Bytes"),
                "The transfer line differs from the reference shape");
        require(contains(lines[1], "· Sendung B") && contains(lines[1], "[nicht heruntergeladen]"),
                "The missing episode is not marked");
        require(contains(sync_plan_lines(plan, true)[1], "[not downloaded]"),
                "The English missing marker is absent");
    }
    // ── A device episode the rules drop frees its space. ──
    {
        auto on_device = episode("ep-3", kNow - 10800);
        mark_on_ipod(on_device, 42);
        auto library = feeds;
        library.push_back(feed("Sendung C", {on_device}, 0));
        const auto plan = plan_podcast_sync(library, {track(42, "ep-3", 5000)}, kNow, 0);
        require(plan.count(SyncPlanItem::Action::remove) == 1, "The dropped episode is not planned");
        require(plan.bytes_to_remove == 5000, "The removal size does not come from the device track");
        require(plan.fits, "The freed space was not taken into account");
        const auto lines = sync_plan_lines(plan, false);
        require(!lines.empty() && contains(lines[0], "- Sendung C") && contains(lines[0], "4.9 KB"),
                "The removal line differs from the reference shape");
    }
}
} // namespace

int main() {
    try {
        checks();
        std::cout << "Validated the read-only sync preview: removals, transfers, missing downloads and space\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
