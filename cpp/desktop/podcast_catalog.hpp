// SPDX-License-Identifier: MIT
// Podcast subscriptions of the open device plus their episode transfers.
// Network work runs on a worker thread; the GUI only reads snapshots and polls
// the progress, so it never blocks on a slow feed or episode.
#pragma once
#include "podcast_feed.hpp"
#include "podcast_sync.hpp"
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

namespace deintunes::desktop::qt {

enum class PodcastTask { idle, fetching, saving, downloading, done, failed, cancelled };
struct PodcastEpisodeIndex {
    int feed = -1;
    int episode = -1;
};
enum class EpisodeChange { remove_download, played, unplayed };
enum class PodcastRemoval { subscription, keep_downloads, delete_downloads };
inline constexpr int max_parallel_downloads = 20;
struct EpisodeTransfer {
    std::int64_t received = 0, total = 0;
};

struct PodcastProgress {
    PodcastTask task = PodcastTask::idle;
    int feed = -1, episode = -1;
    std::int64_t received = 0, total = 0;
    std::string message, error;
    int completed = 0, current = 0;
    // Keyed by submission number, so progress stays in FIFO order.
    std::map<int, EpisodeTransfer> transfers;
    std::vector<PodcastEpisodeIndex> failures;
    bool cancelled = false;
    bool active() const noexcept {
        return task == PodcastTask::fetching || task == PodcastTask::saving ||
               task == PodcastTask::downloading;
    }
};

class PodcastCatalog {
public:
    PodcastCatalog();
    ~PodcastCatalog();
    PodcastCatalog(const PodcastCatalog&) = delete;
    PodcastCatalog& operator=(const PodcastCatalog&) = delete;

    // Loads <root>/iPod_Control/iOpenPodPodcasts/subscriptions.json. A malformed
    // file is reported and left untouched instead of being overwritten.
    // Only the PC's configured download folder is trusted for file removal.
    // A device's own subscriptions.json cannot grant access to local files.
    bool open(const std::filesystem::path& device_root, std::string& error,
              const std::filesystem::path& download_directory = {});
    // The same catalog for the PC side (podcasts/local_store.py): stored under
    // <library_directory>/podcasts/subscriptions.json, so subscribing, refreshing,
    // removing and downloading work without a device.
    bool open_local(const std::filesystem::path& library_directory, std::string& error);
    void close();
    bool opened() const;
    std::filesystem::path root() const;
    std::string load_error() const;
    // Directory of the subscriptions file and its artwork cache: <library>/podcasts for
    // the PC catalogue, <device>/iPod_Control/iOpenPodPodcasts on a device
    // (subscription_store.py:31,57 and local_store.py:35).
    std::filesystem::path podcast_directory() const;
    std::vector<PodcastFeed> feeds() const;
    std::size_t feed_count() const;
    std::optional<PodcastFeed> feed(int index) const;
    std::optional<PodcastEpisode> episode(PodcastEpisodeIndex row) const;

    // Fetches the URL and stores it, or refreshes the entry with that URL.
    void subscribe(const std::string& url);
    // The same with the artwork URL a search hit reported: it is used when the feed
    // itself carries no picture (podcastSearchDialog.py:53 subscribes with both URLs).
    void subscribe(const std::string& url, const std::string& artwork_url);
    void refresh(int index);
    // Refreshes every stored feed. The template loops over the subscriptions inside one
    // worker and writes the document once afterwards (podcastBrowser.py:2612-2623
    // _refresh_all -> store.update_feeds), so the port does the same instead of running
    // one task (and one full store plus list rebuild) per feed.
    void refresh_all();
    // "Alle Feeds aktualisieren" writes the subscription file once at the end: the
    // port's PC file carries every episode description (tens of megabytes), so a store
    // after each of the feeds rewrote the whole document again and again.
    void suspend_store(bool suspended);
    void flush_store();
    // The PC library can keep downloaded episodes after unsubscribing.
    // Device catalogue removal only removes the subscription.
    void remove(int index, PodcastRemoval removal = PodcastRemoval::subscription);
    // Downloads one episode of a feed into `directory` and stores the new state.
    void download(int feed_index, int episode_index, const std::filesystem::path& directory);
    void download_many(std::vector<PodcastEpisodeIndex> rows, const std::filesystem::path& directory);
    // False once the final result is being handed back to the UI.
    bool append_downloads(const std::vector<PodcastEpisodeIndex>& rows);
    void change_episodes(std::vector<PodcastEpisodeIndex> rows, EpisodeChange change);
    // "Als gehört/ungehört markieren" (podcastTree.py:214-215): writes the episode's
    // listening override and stores it. The override stays in charge of the shown state
    // (podcast_sync.cpp keeps a set override over the device signal).
    void set_listened(int feed_index, int episode_index, bool listened);
    // "Zu Favoriten hinzufügen" (show) and "Gefällt mir nicht" (episode): the two marks
    // of the podcast context menu, stored like the listening override.
    void set_favorite(int feed_index, bool favorite);
    void set_disliked(int feed_index, int episode_index, bool disliked);
    // "Download entfernen…" clears the episode's local state. Delete only the last
    // reference to a managed download, preserving imports and iPod entries.
    void remove_download(int feed_index, int episode_index);

    // Applies the per-feed storage rules (slot count, fill mode, clearing) and
    // saves them on the device. Unknown values are ignored, unknown indexes are
    // refused; nothing else in the feed changes.
    bool update_settings(int index, std::uint32_t episode_slots, const std::string& fill_mode,
                         bool clear_when_listened, const std::string& clear_older_than,
                         const std::string& clear_method);

    // Reconciles every stored feed with the podcast tracks the device holds and
    // saves the result. Returns true when something changed. Local file
    // existence is checked on disk, so this never invents a state.
    bool reconcile(const std::vector<DevicePodcastTrack>& tracks);

    void cancel();
    PodcastProgress progress() const;
    // Takes the finished result once; clears the terminal state.
    std::optional<PodcastProgress> take_finished();

private:
    using Work = std::function<void(std::stop_token)>;
    void launch(PodcastTask task, int feed, int episode, Work work);
    // True while the worker thread is still running. Unlike progress().active(),
    // this stays true through store() and the final bookkeeping.
    bool busy() const;
    void finish(PodcastTask task, std::string message, std::string error);
    void publish(PodcastTask task);
    std::vector<PodcastFeed> snapshot_feeds() const;
    void store(const std::vector<PodcastFeed>& feeds);
    void commit_feeds(std::vector<PodcastFeed> updated);

    mutable std::mutex mutex_;
    std::filesystem::path root_;
    std::filesystem::path download_directory_;
    bool opened_ = false;
    // True when the file belongs to the PC (local_store.py) instead of a device.
    bool local_ = false;
    std::string load_error_;
    std::vector<PodcastFeed> feeds_;
    PodcastProgress progress_, finished_;
    std::condition_variable downloads_changed_;
    std::deque<PodcastEpisodeIndex> waiting_;
    bool accepting_downloads_ = false;
    bool has_finished_ = false;
    std::thread worker_;
    std::shared_ptr<std::stop_source> stop_ = std::make_shared<std::stop_source>();
    std::atomic<bool> done_{false};
    // Set for the whole life of a worker thread, including store() and the final
    // bookkeeping. progress().active() goes false too early to guard launch().
    std::atomic<bool> running_{false};
    // "Alle Feeds aktualisieren" sets this so the per-feed tasks skip the store; the
    // window flushes once when the chain ends.
    std::atomic<bool> store_suspended_{false};
};

} // namespace deintunes::desktop::qt
