// SPDX-License-Identifier: MIT
// Local playback journal: checkpoint upsert, key normalization, resume,
// listened-time heuristics and completion counters. The --probe mode feeds the
// Python parity harness.
#include "playback_store.hpp"
#include "local_player.hpp"
#include <QCoreApplication>
#include <filesystem>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using namespace deintunes::desktop::qt;
namespace fs = std::filesystem;

namespace {

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

struct Temporary {
    fs::path path;
    Temporary() {
        std::random_device device;
        path = fs::temp_directory_path() /
               ("deintunes-playback-" + std::to_string(device()) + std::to_string(device()));
        fs::create_directories(path);
    }
    ~Temporary() {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

void checks() {
    Temporary temp;
    const auto database = temp.path / "playback.sqlite3";
    const auto first = temp.path / "Erste.mp3";
    const auto second = temp.path / "Zweite.mp3";
    {
        PlaybackStore store(database);
        // ── a missing row reads as zero ──
        require(store.playback_state(first).position == 0 && store.playback_state(first).duration == 0,
                "A missing row must read as zero");
        store.save_playback(first, 1200, 60000, 42.5);
        const auto state = store.playback_state(first);
        require(state.position == 1200 && state.duration == 60000 && state.listened == 42.5,
                "The checkpoint was not stored");
        // ── the key normalizes case and separators ──
        auto variant = first;
        variant.replace_filename("ERSTE.MP3");
        require(PlaybackStore::key(variant) == PlaybackStore::key(first), "The key is case-sensitive");
        // ── completed plays accumulate and are timestamped ──
        store.save_playback(first, 0, 60000, 0, true);
        const auto facts = store.facts();
        require(facts.size() == 1 && facts.contains(PlaybackStore::key(first)), "The facts are missing the row");
        require(facts.at(PlaybackStore::key(first)).first == 1, "A completed play was not counted");
        require(facts.at(PlaybackStore::key(first)).second > 0, "The play was not timestamped");
    }
    {
        // ── the journal with an injected clock ──
        PlaybackStore store(database);
        double now = 1000.0;
        PlaybackJournal journal(store, [&now] { return now; });
        require(journal.start(second) == 0, "A fresh start must begin at zero");
        now += 1.0;
        journal.update(1000, 60000, true);
        now += 1.0;
        journal.update(2000, 60000, true);
        journal.flush();
        const auto after = store.playback_state(second);
        require(after.position == 2000 && after.duration == 60000, "The journal did not store the position");
        require(after.listened == 2000.0, "The journal counted the wrong listening time");
        // ── a seek is not listening time ──
        journal.seek(30000);
        now += 0.5;
        journal.update(30500, 60000, true);
        journal.flush();
        require(store.playback_state(second).listened == 2500.0, "A seek was counted as listening");
        // ── stop stores, a new session resumes ──
        journal.stop();
        PlaybackJournal resumed(store, [&now] { return now; });
        require(resumed.start(second, true) == 30500, "The resume position is wrong");
        require(store.playback_state(second).listened > 0, "The resume lost the listening time");
        // ── finish: half the duration counts as complete and adds a play ──
        now += 30.0;
        resumed.update(60500, 60000, true);
        require(resumed.finish(), "A finished episode was not counted as complete");
        const auto finished = store.playback_state(second);
        require(finished.position == 0 && finished.listened == 0.0, "Finish must clear the checkpoint");
        require(store.facts().at(PlaybackStore::key(second)).first == 1, "The finished play was not counted");
        resumed.stop();
        store.save_playback(second, 60000, 60000, 55000.0);
        require(resumed.start(second, true) == 0, "Opening an EOF checkpoint must restart the file");
        require(!resumed.finish() && store.facts().at(PlaybackStore::key(second)).first == 1,
                "The stale checkpoint counted as another completed play");
    }
    // ── the state survives reopening the database ──
    PlaybackStore reopened(database);
    require(reopened.playback_state(first).duration == 60000, "The database did not persist");
}

void player_checks() {
    Temporary temp;
    // Missing files must be refused without leaving an MCI device open.
    LocalPlayer player;
    require(!player.start(temp.path / "missing.mp3", 0), "A missing file was opened");
    require(!player.active() && !player.playing(), "A refused file left the device open");
    player.pause(true);
    player.stop();
    require(player.position_ms() == 0 && player.duration_ms() == 0, "An inactive player reported a position");
}

int probe(const std::vector<std::string>& arguments) {
    fs::path database, file;
    bool save = false, facts = false, completed = false;
    std::int64_t position = 0, duration = 0;
    double listened = 0.0;
    for (std::size_t at = 2; at < arguments.size(); ++at) {
        const auto& argument = arguments[at];
        if (argument == "--db" && at + 1 < arguments.size()) database = arguments[++at];
        else if (argument == "--state" && at + 1 < arguments.size()) file = arguments[++at];
        else if (argument == "--save" && at + 4 < arguments.size()) {
            save = true;
            file = arguments[++at];
            position = std::stoll(arguments[++at]);
            duration = std::stoll(arguments[++at]);
            listened = std::stod(arguments[++at]);
        } else if (argument == "--facts") {
            facts = true;
        } else if (argument == "--completed") {
            completed = true;
        }
    }
    if (database.empty()) throw std::invalid_argument("Missing database path");
    PlaybackStore store(database);
    if (facts) {
        for (const auto& [key, fact] : store.facts())
            std::cout << fact.first << '\t' << fact.second << '\t' << key << '\n';
        return 0;
    }
    if (file.empty()) throw std::invalid_argument("Missing media path");
    if (save) {
        store.save_playback(file, position, duration, listened, completed);
        return 0;
    }
    const auto state = store.playback_state(file);
    std::cout << state.position << ' ' << state.duration << ' ' << state.listened << '\n';
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    try {
        if (argc > 1 && std::string_view(argv[1]) == "--probe")
            return probe(std::vector<std::string>(argv, argv + argc));
        checks();
        player_checks();
        std::cout << "Validated the local playback journal: checkpoints, keys, resume, listened time, "
                     "completion counters; local player refusals\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
