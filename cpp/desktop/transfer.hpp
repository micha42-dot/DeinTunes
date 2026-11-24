// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/ipod/device_write.hpp"
#include "deintunes/ipod/media_transfer.hpp"
#include <chrono>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace deintunes::desktop::qt {
struct LibrarySyncActions;
enum class TransferStage { idle, inspecting, probing, staging, authoring, committing, done, failed, cancelled };

struct TransferProgress {
    TransferStage stage = TransferStage::idle;
    std::size_t files = 0, files_done = 0;
    std::size_t files_removed = 0, cleanup_failures = 0;
    std::uintmax_t bytes = 0, bytes_done = 0;
    std::string message, error;
    bool active() const noexcept {
        return stage != TransferStage::idle && stage != TransferStage::done &&
               stage != TransferStage::failed && stage != TransferStage::cancelled;
    }
};

// One transfer: inspect the device, probe the real files, plan and stage
// them, author the database, then commit. Runs on its own thread; the GUI polls
// progress() and never blocks. Only one transfer runs at a time.
class TransferController {
public:
    TransferController();
    ~TransferController();
    TransferController(const TransferController&) = delete;
    TransferController& operator=(const TransferController&) = delete;
    // Rejects a second start while a transfer is active.
    void start(std::filesystem::path device_root, std::vector<std::filesystem::path> files,
               ipod::MediaKind kind, std::shared_ptr<const ipod::DatabaseContent> reviewed = {});
    // Same transfer with metadata that is known in advance (podcast episodes):
    // the file's tags still fill everything the caller left empty.
    void start(std::filesystem::path device_root, std::vector<ipod::TransferSource> sources);
    void start_reviewed(std::filesystem::path device_root, const LibrarySyncActions& actions,
                        std::shared_ptr<const ipod::DatabaseContent> reviewed);
    void start_reviewed(std::filesystem::path device_root, std::vector<ipod::TransferSource> sources,
                        std::vector<std::uint32_t> removals,
                        std::shared_ptr<const ipod::DatabaseContent> reviewed);
    void cancel();
    TransferProgress progress() const;
    // Takes the finished result once; clears the terminal state.
    std::optional<TransferProgress> take_finished();
private:
    struct Job;
    void start_job(std::filesystem::path device_root, Job job);
    void run(std::filesystem::path device_root, Job job);
    void publish(TransferStage stage, std::string message = {});
    mutable std::mutex mutex_;
    TransferProgress progress_;
    std::thread worker_;
    std::shared_ptr<std::stop_source> stop_ = std::make_shared<std::stop_source>();
};
} // namespace deintunes::desktop::qt
