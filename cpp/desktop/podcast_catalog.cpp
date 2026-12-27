// SPDX-License-Identifier: MIT
// Podcast subscriptions of the open device. Every task runs on its own thread
// and reports through the polled progress, mirroring TransferController.
#include "podcast_catalog.hpp"
#include "playlist_file.hpp"
#include "user_error.hpp"
#include "podcast_artwork.hpp"
#include "podcast_download.hpp"
#include "podcast_fetch.hpp"
#include "podcast_store.hpp"
#include "path_text.hpp"
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QThreadPool>
#include <algorithm>
#include <set>
#include <stdexcept>

namespace deintunes::desktop::qt {
namespace {

QString download_key(QString path) {
#ifdef _WIN32
    return path.toCaseFolded();
#else
    return path;
#endif
}

QFileInfo downloaded_file(const PodcastEpisode& episode) {
    return QFileInfo(QString::fromStdString(episode.downloaded_path));
}

void clear_download(PodcastEpisode& episode) {
    episode.downloaded_path.clear();
    episode.status = episode.ipod_db_track_id || episode.status == podcast_status_on_ipod
        ? podcast_status_on_ipod : podcast_status_not_downloaded;
}

// A PC or device catalogue may reference original iTunes files and several
// episodes can share one download. Count references once per removal run so
// deleting a selection follows exactly the same rules as deleting a whole show.
class DownloadReferences {
public:
    DownloadReferences(const std::filesystem::path& directory, const std::vector<PodcastFeed>& feeds,
                       std::stop_token stop) {
        if (directory.empty()) return;
        const QFileInfo cache(qt_path(directory));
        if (!cache.isDir() || cache.isSymLink() || cache.isJunction()) return;
        cache_path_ = download_key(cache.canonicalFilePath());
        if (cache_path_.isEmpty()) return;
        for (const auto& feed : feeds) {
            for (const auto& episode : feed.episodes) {
                if (stop.stop_requested()) return;
                if (episode.downloaded_path.empty()) continue;
                const auto file = downloaded_file(episode).canonicalFilePath();
                if (!file.isEmpty()) ++references_[download_key(file)];
            }
        }
    }

    std::string remove(PodcastEpisode& episode) {
        if (!episode.downloaded_path.empty() && !cache_path_.isEmpty()) {
            const auto failure = remove_file(episode);
            if (!failure.empty()) return failure;
        }
        clear_download(episode);
        return {};
    }

private:
    std::string remove_file(const PodcastEpisode& episode) {
        const auto info = downloaded_file(episode);
        if (info.isSymLink() || !info.isFile()) return {};
        const auto file = info.canonicalFilePath();
        if (file.isEmpty() || download_key(QFileInfo(file).absolutePath()) != cache_path_) return {};
        auto reference = references_.find(download_key(file));
        if (reference == references_.end() || --reference.value() != 0) return {};
        QFile download(file);
        if (!download.remove() && QFileInfo::exists(file))
            return (QStringLiteral("Der Download „%1“ konnte nicht gelöscht werden.")
                .arg(info.fileName())).toStdString();
        return {};
    }
    QString cache_path_;
    QHash<QString, int> references_;
};

} // namespace

PodcastCatalog::PodcastCatalog() = default;

PodcastCatalog::~PodcastCatalog() {
    close();
}

bool PodcastCatalog::open(const std::filesystem::path& device_root, std::string& error,
                          const std::filesystem::path& download_directory) {
    if (progress().active()) {
        error = "Ein Vorgang läuft noch.";
        return false;
    }
    std::lock_guard lock(mutex_);
    root_ = device_root;
    download_directory_ = download_directory;
    local_ = false;
    feeds_.clear();
    load_error_.clear();
    try {
        feeds_ = load_subscriptions(device_root);
        opened_ = true;
    } catch (const std::exception& failure) {
        // A malformed file stays untouched: refusing is safer than replacing it.
        load_error_ = failure.what();
        opened_ = false;
        error = load_error_;
        return false;
    }
    return true;
}

bool PodcastCatalog::open_local(const std::filesystem::path& library_directory,
                                std::string& error) {
    if (progress().active()) {
        error = "Ein Vorgang läuft noch.";
        return false;
    }
    std::lock_guard lock(mutex_);
    root_ = local_podcast_directory(library_directory);
    download_directory_ = root_ / "downloads";
    local_ = true;
    feeds_.clear();
    load_error_.clear();
    try {
        feeds_ = load_local_subscriptions(library_directory);
        opened_ = true;
    } catch (const std::exception& failure) {
        load_error_ = failure.what();
        opened_ = false;
        error = load_error_;
        return false;
    }
    return true;
}

void PodcastCatalog::close() {
    if (stop_) stop_->request_stop();
    if (worker_.joinable()) worker_.join();
    std::lock_guard lock(mutex_);
    root_.clear();
    download_directory_.clear();
    opened_ = false;
    local_ = false;
    feeds_.clear();
    load_error_.clear();
    progress_ = {};
    waiting_.clear();
    accepting_downloads_ = false;
    finished_ = {};
    has_finished_ = false;
    done_ = false;
    // A closed catalogue must not keep the store suspended for its next opening.
    store_suspended_ = false;
    running_.store(false, std::memory_order_release);
}

bool PodcastCatalog::opened() const {
    std::lock_guard lock(mutex_);
    return opened_;
}

std::filesystem::path PodcastCatalog::root() const {
    std::lock_guard lock(mutex_);
    return root_;
}

std::filesystem::path PodcastCatalog::podcast_directory() const {
    std::lock_guard lock(mutex_);
    if (!opened_) return {};
    // The PC catalogue keeps <library>/podcasts itself (local_store.py:35, its root),
    // a device keeps iPod_Control/iOpenPodPodcasts (subscription_store.py:57).
    return local_ ? root_ : root_ / "iPod_Control" / "iOpenPodPodcasts";
}

std::string PodcastCatalog::load_error() const {
    std::lock_guard lock(mutex_);
    return load_error_;
}

std::vector<PodcastFeed> PodcastCatalog::feeds() const { return snapshot_feeds(); }

std::size_t PodcastCatalog::feed_count() const {
    std::lock_guard lock(mutex_);
    return feeds_.size();
}

std::vector<PodcastFeed> PodcastCatalog::snapshot_feeds() const {
    std::lock_guard lock(mutex_);
    return feeds_;
}

std::optional<PodcastFeed> PodcastCatalog::feed(int index) const {
    std::lock_guard lock(mutex_);
    if (index < 0 || index >= static_cast<int>(feeds_.size())) return std::nullopt;
    return feeds_[static_cast<std::size_t>(index)];
}

std::optional<PodcastEpisode> PodcastCatalog::episode(PodcastEpisodeIndex row) const {
    std::lock_guard lock(mutex_);
    if (row.feed < 0 || row.feed >= static_cast<int>(feeds_.size())) return {};
    const auto& episodes = feeds_[row.feed].episodes;
    if (row.episode < 0 || row.episode >= static_cast<int>(episodes.size())) return {};
    return episodes[row.episode];
}

PodcastProgress PodcastCatalog::progress() const {
    std::lock_guard lock(mutex_);
    auto result = progress_;
    // Callers use active() as their "is a task running" guard (window.cpp), so a
    // worker that is still inside store() must keep reporting active. Without
    // this, the final write looks like idle and a second task starts on top of it.
    if (running_.load(std::memory_order_acquire) && !result.active() &&
        result.task != PodcastTask::done && result.task != PodcastTask::failed &&
        result.task != PodcastTask::cancelled)
        result.task = PodcastTask::saving;
    return result;
}

std::optional<PodcastProgress> PodcastCatalog::take_finished() {
    std::lock_guard lock(mutex_);
    if (busy() || !done_ || !has_finished_) return std::nullopt;
    const auto result = finished_;
    progress_ = {};
    finished_ = {};
    has_finished_ = false;
    done_ = false;
    return result;
}

bool PodcastCatalog::busy() const {
    // running_ is cleared with release ordering at the very end of the worker;
    // the acquire load pairs with it, so a false answer means the thread is gone.
    // take_finished() must not be used for this: it also clears the result state.
    return running_.load(std::memory_order_acquire);
}

void PodcastCatalog::publish(PodcastTask task) {
    std::lock_guard lock(mutex_);
    progress_.task = task;
}

void PodcastCatalog::finish(PodcastTask task, std::string message, std::string error) {
    {
        std::lock_guard lock(mutex_);
        if (task == PodcastTask::downloading) {
            accepting_downloads_ = false;
            waiting_.clear();
        }
        progress_.task = task;
        progress_.message = message;
        progress_.error = error;
        finished_ = progress_;
        finished_.task = error.empty() ? PodcastTask::done : PodcastTask::failed;
        has_finished_ = true;
    }
    done_ = true;
}

void PodcastCatalog::store(const std::vector<PodcastFeed>& feeds) {
    std::filesystem::path root;
    bool local = false;
    {
        std::lock_guard lock(mutex_);
        root = root_;
        local = local_;
    }
    // A PC catalogue keeps the reference's host document; a device catalogue its own
    // file. root_ is <library>/podcasts for the host case, so the parent is the
    // library directory the reference stores under (local_store.py:34).
    if (local) save_local_subscriptions(root.parent_path(), feeds);
    else save_subscriptions(root, feeds);
}

void PodcastCatalog::commit_feeds(std::vector<PodcastFeed> updated) {
    // Expose an edit only once it has been saved. A later successful edit
    // must not silently apply an earlier one that reported a write error.
    store(updated);
    std::lock_guard lock(mutex_);
    feeds_.swap(updated);
}

void PodcastCatalog::suspend_store(bool suspended) {
    // The worker tasks read this flag, so a suspended store never races with them:
    // the write itself is skipped, not deferred inside the worker.
    store_suspended_ = suspended;
}

void PodcastCatalog::flush_store() {
    if (store_suspended_) return;
    store(snapshot_feeds());
}

void PodcastCatalog::launch(PodcastTask task, int feed_index, int episode_index, Work work) {
    // Callers run on the GUI thread. Joining a *running* task freezes the window
    // for as long as that task needs (a store() or an artwork download can take
    // minutes), so a busy catalogue refuses the new task and the caller retries.
    if (busy()) throw UserError("podcast/busy", "Es läuft noch eine Aufgabe.");
    // A finished worker is joined instantly; this only reaps the handle so the
    // assignment below cannot replace a joinable thread (§101).
    if (worker_.joinable()) worker_.join();
    stop_ = std::make_shared<std::stop_source>();
    done_ = false;
    running_.store(true, std::memory_order_release);
    {
        std::lock_guard lock(mutex_);
        finished_ = {};
        has_finished_ = false;
        progress_ = PodcastProgress{};
        progress_.task = task;
        progress_.feed = feed_index;
        progress_.episode = episode_index;
    }
    worker_ = std::thread([this, task, work = std::move(work), stop = stop_] {
        try {
            work(stop->get_token());
        } catch (const UserError& failure) {
            finish(task, {}, failure.what());
        } catch (const std::exception& failure) {
            finish(task, {}, failure.what());
        } catch (...) {
            finish(task, {}, "Unbekannter Fehler.");
        }
        // The thread is finished from here on, even if the work returned without
        // calling finish(); launch() relies on this flag instead of a join.
        done_.store(true, std::memory_order_release);
        running_.store(false, std::memory_order_release);
    });
}

void PodcastCatalog::subscribe(const std::string& url) {
    subscribe(url, {});
}

void PodcastCatalog::subscribe(const std::string& url, const std::string& artwork_url) {
    launch(PodcastTask::fetching, -1, -1, [this, url, artwork_url](std::stop_token stop) {
        // Subscribing and refreshing share one path: an entry with the same URL
        // is merged, so local state survives a re-subscribe.
        auto updated = snapshot_feeds();
        const auto existing = std::find_if(updated.begin(), updated.end(),
            [&](const PodcastFeed& entry) { return entry.feed_url == url; });
        auto fetched = existing != updated.end() ? fetch_feed(url, *existing) : fetch_feed(url);
        fetched.subscribed = true;
        // The show's picture is cached next to the subscriptions, exactly like the
        // reference after a fetch (podcastBrowser.py:2618 store.cache_feed_artwork). A
        // failed download leaves the show without a picture instead of failing the task.
        // A search hit's artwork URL is the fallback for feeds without their own image.
        cache_feed_artwork(fetched, podcast_directory(),
                           artwork_url.empty() ? std::vector<std::string>{}
                                               : std::vector<std::string>{artwork_url});
        if (stop.stop_requested()) throw std::runtime_error("Abgebrochen");
        upsert_feed(updated, fetched);
        publish(PodcastTask::saving);
        commit_feeds(std::move(updated));
        finish(PodcastTask::fetching, fetched.title, {});
    });
}

void PodcastCatalog::refresh(int index) {
    const auto existing = feed(index);
    if (!existing || !existing->has_subscription()) return;
    launch(PodcastTask::fetching, index, -1, [this, index, url = existing->feed_url,
                                              wanted = *existing](std::stop_token stop) {
        auto fetched = fetch_feed(url, wanted);
        // The refresh also renews the show's picture (podcastBrowser.py:2618).
        cache_feed_artwork(fetched, podcast_directory());
        if (stop.stop_requested()) throw std::runtime_error("Abgebrochen");
        publish(PodcastTask::saving);
        // A batched refresh explicitly requests a single flush at the end.
        if (store_suspended_) {
            std::lock_guard lock(mutex_);
            if (index < 0 || index >= static_cast<int>(feeds_.size()) ||
                feeds_[static_cast<std::size_t>(index)].feed_url != url)
                throw UserError("podcast/feed-missing", "Das Abo existiert nicht mehr.");
            feeds_[static_cast<std::size_t>(index)] = fetched;
        } else {
            auto updated = snapshot_feeds();
            if (updated.at(index).feed_url != url)
                throw UserError("podcast/feed-missing", "Das Abo existiert nicht mehr.");
            updated[index] = fetched;
            commit_feeds(std::move(updated));
        }
        finish(PodcastTask::fetching, fetched.title, {});
    });
}

void PodcastCatalog::refresh_all() {
    // The template fetches the feeds one after another inside one worker, collects the
    // failures and then calls store.update_feeds once (podcastBrowser.py:2612-2623).
    // The port ran one task per feed, and each task rewrote the complete subscription
    // document and rebuilt the whole episode tree - with 61 feeds of tens of megabytes
    // that is what made the window crawl.
    if (feed_count() == 0) return;
    launch(PodcastTask::fetching, -1, -1, [this](std::stop_token stop) {
        auto feeds = snapshot_feeds();
        const auto total = std::count_if(feeds.begin(), feeds.end(),
                                         [](const PodcastFeed& feed) { return feed.has_subscription(); });
        {
            std::lock_guard lock(mutex_);
            progress_.total = total;
        }
        int refreshed = 0;
        for (auto& wanted : feeds) {
            if (!wanted.has_subscription()) continue;
            if (stop.stop_requested()) throw std::runtime_error("Abgebrochen");
            try {
                auto fetched = fetch_feed(wanted.feed_url, wanted);
                // Same as a single refresh (:2618): the picture is cached per feed, and
                // a failed download only means this show keeps the picture it had.
                cache_feed_artwork(fetched, podcast_directory());
                wanted = std::move(fetched);
                ++refreshed;
            } catch (const std::exception&) {
                // "Failed to refresh %s" (podcastBrowser.py:2621): one dead feed does not
                // abort the others, and the count reports how many worked.
            }
            std::lock_guard lock(mutex_);
            ++progress_.received;
        }
        if (stop.stop_requested()) throw std::runtime_error("Abgebrochen");
        publish(PodcastTask::saving);
        if (refreshed) commit_feeds(std::move(feeds));
        // "<refreshed>/<total>": the window turns it into the template's
        // "Refreshed {v0}; {v1} feed{v2} could not update" (podcastBrowser.py:2644-2666).
        finish(PodcastTask::fetching,
               std::to_string(refreshed) + "/" + std::to_string(total), {});
    });
}


void PodcastCatalog::remove(int index, PodcastRemoval removal) {
    const auto existing = feed(index);
    if (!existing) return;
    launch(PodcastTask::saving, index, -1,
           [this, index, url = existing->feed_url, removal](std::stop_token stop) {
        auto updated = snapshot_feeds();
        if (index < 0 || index >= static_cast<int>(updated.size()) || updated[index].feed_url != url)
            throw UserError("podcast/feed-missing", "Das Abo existiert nicht mehr.");
        std::string failure;
        if (removal != PodcastRemoval::subscription) {
            if (!local_) throw std::invalid_argument("Local downloads require the PC podcast catalogue.");
            if (removal == PodcastRemoval::delete_downloads) {
                DownloadReferences downloads(download_directory_, updated, stop);
                for (auto& episode : updated[index].episodes) {
                    if (stop.stop_requested()) { failure = "Abgebrochen"; break; }
                    failure = downloads.remove(episode);
                    if (!failure.empty()) break;
                }
            }
        }
        auto& feed = updated[index];
        if (removal == PodcastRemoval::keep_downloads) {
            std::erase_if(feed.episodes, [](const PodcastEpisode& episode) {
                return !podcast_episode_has_download(episode);
            });
            feed.subscribed = false;
        }
        if (failure.empty() && (removal != PodcastRemoval::keep_downloads || feed.episodes.empty()))
            remove_feed(updated, url);
        commit_feeds(std::move(updated));
        finish(PodcastTask::saving, url, std::move(failure));
    });
}

void PodcastCatalog::download(int feed_index, int episode_index,
                              const std::filesystem::path& directory) {
    download_many({{feed_index, episode_index}}, directory);
}

bool PodcastCatalog::append_downloads(const std::vector<PodcastEpisodeIndex>& rows) {
    std::lock_guard lock(mutex_);
    if (!accepting_downloads_ || !busy() || stop_->stop_requested()) return false;
    waiting_.insert(waiting_.end(), rows.begin(), rows.end());
    downloads_changed_.notify_one();
    return true;
}

void PodcastCatalog::download_many(std::vector<PodcastEpisodeIndex> rows,
                                   const std::filesystem::path& directory) {
    if (rows.empty()) return;
    if (busy()) throw UserError("podcast/busy", "Es läuft noch eine Aufgabe.");
    {
        std::lock_guard lock(mutex_);
        waiting_.assign(rows.begin(), rows.end());
        accepting_downloads_ = true;
    }
    const auto first = rows.front();
    launch(PodcastTask::downloading, first.feed, first.episode,
           [this, directory](std::stop_token stop) {
        std::vector<PodcastEpisodeIndex> failures;
        std::string last_error, filename;
        int saved = 0;
        std::set<std::string> seen;
        // The coordinator owns all catalogue writes. Workers only publish their
        // own episode and counters under the lock. The pool joins before the
        // result is consumed, including when a checkpoint fails.
        {
            QThreadPool pool;
            pool.setMaxThreadCount(max_parallel_downloads);
            std::unique_lock lock(mutex_);
            for (;;) {
                while (!stop.stop_requested() && !waiting_.empty() &&
                       progress_.transfers.size() < max_parallel_downloads) {
                    const auto row = waiting_.front();
                    waiting_.pop_front();
                    const auto& feed = feeds_.at(row.feed);
                    const int id = progress_.current++;
                    if (!feed.subscribed) continue;
                    // A shared partial file must never have two writers, even
                    // for callers outside the window. Keep submission ids stable.
                    if (!seen.insert(podcast_download_identity(feed.episodes.at(row.episode))).second) continue;
                    progress_.transfers.emplace(id, EpisodeTransfer{});
                    pool.start([this, id, row, stop, &directory, &filename, &failures, &last_error,
                                title = feed.title, episode = feed.episodes.at(row.episode)]() mutable {
                        std::string error, name;
                        const bool on_ipod = episode.status == podcast_status_on_ipod || episode.ipod_db_track_id != 0;
                        try {
                            const auto result = download_local_episode(episode, directory,
                                [this, id](std::int64_t received, std::int64_t total) {
                                    std::lock_guard guard(mutex_);
                                    progress_.transfers.at(id) = {received, total};
                                }, stop, {}, title);
                            name = qt_path(result.path.filename()).toStdString();
                        } catch (const std::exception& failure) {
                            error = failure.what();
                        } catch (...) {
                            error = "Download fehlgeschlagen.";
                        }
                        std::lock_guard guard(mutex_);
                        if (error.empty()) {
                            if (on_ipod) episode.status = podcast_status_on_ipod;
                            feeds_[row.feed].episodes[row.episode] = std::move(episode);
                            filename = std::move(name);
                            ++progress_.completed;
                        } else if (!stop.stop_requested()) {
                            failures.push_back(row);
                            last_error = std::move(error);
                        }
                        progress_.transfers.erase(id);
                        downloads_changed_.notify_one();
                    });
                }
                const bool idle = progress_.transfers.empty();
                if (progress_.completed > saved && (idle || progress_.completed - saved >= 10)) {
                    saved = progress_.completed;
                    if (idle) progress_.task = PodcastTask::saving;
                    lock.unlock();
                    store(snapshot_feeds());
                    lock.lock();
                    progress_.task = PodcastTask::downloading;
                    continue; // more rows may have arrived during the save
                }
                if (idle) break;
                downloads_changed_.wait(lock);
            }
            accepting_downloads_ = false;
            progress_.failures = std::move(failures);
            progress_.cancelled = stop.stop_requested();
        }
        if (stop.stop_requested()) last_error = "Abgebrochen";
        finish(PodcastTask::downloading, filename, last_error);
    });
}

void PodcastCatalog::set_listened(int feed_index, int episode_index, bool listened) {
    change_episodes({{feed_index, episode_index}}, listened ? EpisodeChange::played : EpisodeChange::unplayed);
}

void PodcastCatalog::remove_download(int feed_index, int episode_index) {
    change_episodes({{feed_index, episode_index}}, EpisodeChange::remove_download);
}

void PodcastCatalog::change_episodes(std::vector<PodcastEpisodeIndex> rows, EpisodeChange change) {
    if (rows.empty()) return;
    const auto first = rows.front();
    launch(PodcastTask::saving, first.feed, first.episode,
           [this, rows = std::move(rows), change](std::stop_token stop) {
        auto updated = snapshot_feeds();
        std::string failure;
        int completed = 0;
        std::optional<DownloadReferences> downloads;
        if (change == EpisodeChange::remove_download)
            downloads.emplace(download_directory_, updated, stop);
        for (const auto& row : rows) {
            if (stop.stop_requested()) break;
            if (row.feed < 0 || row.feed >= static_cast<int>(updated.size())) {
                failure = "Das Abo existiert nicht mehr.";
                break;
            }
            auto& episodes = updated[row.feed].episodes;
            if (row.episode < 0 || row.episode >= static_cast<int>(episodes.size())) {
                failure = "Die Folge existiert nicht mehr.";
                break;
            }
            auto& episode = episodes[row.episode];
            if (downloads) {
                failure = downloads->remove(episode);
                if (!failure.empty()) break;
            } else {
                episode.listened_override = change == EpisodeChange::played;
            }
            ++completed;
        }
        // Persist completed removals even when a later file is locked or the user cancels.
        if (completed) {
            if (change == EpisodeChange::remove_download) {
                for (auto& feed : updated) {
                    if (!feed.subscribed)
                        std::erase_if(feed.episodes, [](const PodcastEpisode& episode) {
                            return episode.downloaded_path.empty();
                        });
                }
                std::erase_if(updated, [](const PodcastFeed& feed) {
                    return !feed.device_only && !feed.subscribed && feed.episodes.empty();
                });
            }
            store(updated);
            std::lock_guard lock(mutex_);
            feeds_.swap(updated);
            progress_.completed = completed;
        }
        if (stop.stop_requested()) failure = "Abgebrochen";
        finish(PodcastTask::saving, {}, failure);
    });
}

void PodcastCatalog::set_favorite(int feed_index, bool favorite) {
    launch(PodcastTask::saving, feed_index, -1,
           [this, feed_index, favorite](std::stop_token) {
               auto updated = snapshot_feeds();
               if (feed_index < 0 || feed_index >= static_cast<int>(updated.size()))
                   throw UserError("podcast/feed-missing", "Das Abo existiert nicht mehr.");
               updated[feed_index].favorite = favorite;
               commit_feeds(std::move(updated));
               finish(PodcastTask::saving, {}, {});
           });
}

void PodcastCatalog::set_disliked(int feed_index, int episode_index, bool disliked) {
    launch(PodcastTask::saving, feed_index, episode_index,
           [this, feed_index, episode_index, disliked](std::stop_token) {
               auto updated = snapshot_feeds();
               if (feed_index < 0 || feed_index >= static_cast<int>(updated.size()))
                   throw UserError("podcast/feed-missing", "Das Abo existiert nicht mehr.");
               auto& episodes = updated[feed_index].episodes;
               if (episode_index < 0 || episode_index >= static_cast<int>(episodes.size()))
                   throw UserError("podcast/episode-missing", "Die Folge existiert nicht mehr.");
               episodes[episode_index].disliked = disliked;
               commit_feeds(std::move(updated));
               finish(PodcastTask::saving, {}, {});
           });
}

bool PodcastCatalog::update_settings(int index, std::uint32_t episode_slots, const std::string& fill_mode,
                                     bool clear_when_listened, const std::string& clear_older_than,
                                     const std::string& clear_method) {
    std::vector<PodcastFeed> feeds;
    {
        std::lock_guard lock(mutex_);
        // A running task owns the catalogue until its result reaches the UI.
        // Writing an earlier snapshot here could lose completed downloads.
        if (!opened_ || busy() || progress_.active() ||
            index < 0 || static_cast<std::size_t>(index) >= feeds_.size()) return false;
        feeds = feeds_;
    }
    auto& feed = feeds[static_cast<std::size_t>(index)];
    // Only values the retained model defines reach the store; the dialog offers
    // nothing else, so a hand-edited file cannot smuggle in a new mode.
    if (fill_mode == "newest" || fill_mode == "next") feed.fill_mode = fill_mode;
    if (clear_method == "remove" || clear_method == "replace") feed.clear_method = clear_method;
    static const std::set<std::string> ages{"immediate", "1_day",   "3_days",   "1_week", "2_weeks",
                                            "1_month",   "2_months", "3_months", "never"};
    if (ages.contains(clear_older_than)) feed.clear_older_than = clear_older_than;
    feed.episode_slots = episode_slots;
    feed.clear_when_listened = clear_when_listened;
    commit_feeds(std::move(feeds));
    return true;
}

bool PodcastCatalog::reconcile(const std::vector<DevicePodcastTrack>& tracks) {
    std::vector<PodcastFeed> feeds, previous_derived;
    bool local;
    {
        std::lock_guard lock(mutex_);
        if (!opened_ || busy()) return false;
        local = local_;
        for (const auto& feed : feeds_) {
            if (feed.device_only) previous_derived.push_back(feed);
            else feeds.push_back(feed);
        }
    }
    // The shows the device carries without a subscription are a projection of its
    // database: drop the previous ones first, so an episode removed on the device does
    // not leave an empty show behind.
    // One index for the whole catalogue: it was rebuilt inside the per-feed call, which
    // made a reconciliation O(feeds × tracks) with a full set of case-folded strings for
    // every subscription.
    const auto index = build_podcast_track_index(tracks);
    bool subscriptions_changed = false;
    for (auto& feed : feeds)
        if (reconcile_feed(feed, index)) subscriptions_changed = true;
    // The podcast page has to name every show the device holds, not only the
    // subscriptions this PC knows (podcastTree.py groups the device's tracks by show).
    // The PC catalogue stays the list of what the user subscribed: its tracks are the
    // host's own files, not a device it should project.
    auto derived = local ? std::vector<PodcastFeed>{} : device_only_podcast_feeds(tracks, feeds);
    if (subscriptions_changed) store(feeds);
    else if (std::equal(previous_derived.begin(), previous_derived.end(), derived.begin(), derived.end(),
                        [](const PodcastFeed& a, const PodcastFeed& b) {
                            return a.title == b.title && a.episodes == b.episodes;
                        })) return false;
    for (auto& show : derived) feeds.push_back(std::move(show));
    {
        std::lock_guard lock(mutex_);
        // Moving back keeps one copy of the catalogue instead of two.
        feeds_ = std::move(feeds);
    }
    return true;
}

void PodcastCatalog::cancel() {
    if (stop_) stop_->request_stop();
}

} // namespace deintunes::desktop::qt
