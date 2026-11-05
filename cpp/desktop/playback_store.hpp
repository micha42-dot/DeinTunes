// SPDX-License-Identifier: MIT
// Durable local listening state, separated from the PC index. Reference:
// retained iOpenPod application/playback_store.py (schema, key, upsert and
// counters) and application/local_playback.py (the journal heuristics).
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace deintunes::desktop::qt {

// <library dir>/playback.sqlite3: PODSYNC_NATIVE_DATA_DIR/data/library or
// ~/iOpenPod/library, like the PC index.
std::filesystem::path playback_database_path();

struct PlaybackState {
    std::int64_t position = 0, duration = 0;
    double listened = 0.0;
};

// SQLite store with the retained schema (WAL, table "playback"). One row per
// normalized absolute path; plays and last_played only grow.
class PlaybackStore {
public:
    explicit PlaybackStore(std::filesystem::path path = playback_database_path());
    ~PlaybackStore();
    PlaybackStore(const PlaybackStore&) = delete;
    PlaybackStore& operator=(const PlaybackStore&) = delete;

    // os.path.normcase(str(Path(path).absolute())): the single row key.
    static std::string key(const std::filesystem::path& path);

    PlaybackState playback_state(const std::filesystem::path& path) const;
    // Stores the checkpoint. `completed` adds one play and stamps last_played
    // with the wall clock; plays accumulate and the later timestamp wins.
    void save_playback(const std::filesystem::path& path, std::int64_t position,
                       std::int64_t duration, double listened, bool completed = false);
    // key -> (local plays, last played Unix seconds)
    std::map<std::string, std::pair<std::int64_t, std::int64_t>> facts() const;

    const std::filesystem::path& path() const noexcept { return path_; }

private:
    struct Impl;
    std::filesystem::path path_;
    std::unique_ptr<Impl> impl_;
};

// Host-owned listening journal. `clock` returns monotonic seconds (injectable
// for tests); the store is owned by the caller.
class PlaybackJournal {
public:
    using Clock = std::function<double()>;

    explicit PlaybackJournal(PlaybackStore& store, Clock clock = {});
    // Starts a file; `resume` continues the stored position and listened time.
    // Returns the position playback should start at.
    std::int64_t start(const std::filesystem::path& path, bool resume = false);
    void seek(std::int64_t position);
    // Feeds one progress update. Listened time only grows for forward progress
    // that the wall clock can explain; saves at most every 10 seconds.
    void update(std::int64_t position, std::int64_t duration, bool playing);
    // Ends the file. True when it counts as finished (half the duration or 30
    // seconds, whichever is shorter); stores one play in that case.
    bool finish();
    void flush();
    void stop();

private:
    double now() const;
    PlaybackStore& store_;
    Clock clock_;
    std::filesystem::path path_;
    std::int64_t position_ = 0, duration_ = 0;
    double listened_ = 0.0;
    double last_tick_ = 0.0, saved_at_ = 0.0;
    bool finished_ = false;
};

} // namespace deintunes::desktop::qt
