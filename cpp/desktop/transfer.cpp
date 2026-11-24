// SPDX-License-Identifier: MIT
#include "transfer.hpp"
#include "user_error.hpp"
#include "cover_art.hpp"
#include "library_sync_exec.hpp"
#include "podcast_sync.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/media_removal.hpp"
#include <QDir>
#include <QTemporaryDir>
#include <algorithm>
#include <fstream>
#include <set>
#include <system_error>

namespace deintunes::desktop::qt {
namespace {
using ipod::DeviceInfo;
using ipod::MediaKind;
using ipod::NewMediaTrack;
using ipod::TransferSource;

std::vector<std::uint8_t> load_database(const DeviceInfo& device) {
    std::ifstream input(device.database_path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot read the device database");
    const auto end = input.tellg();
    if (end <= 0 || end > 512LL * 1024 * 1024)
        throw std::runtime_error("The device database has an invalid size");
    input.seekg(0);
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(end));
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        throw std::runtime_error("Cannot read the device database completely");
    if (!device.compressed) return bytes;
    return ipod::decode_itunes_database(bytes).bytes;
}
std::string stage_text(TransferStage stage) {
    switch (stage) {
    case TransferStage::inspecting: return "Gerät wird geprüft…";
    case TransferStage::probing: return "Dateien werden geprüft…";
    case TransferStage::staging: return "Dateien werden vorbereitet…";
    case TransferStage::authoring: return "Datenbank wird erzeugt…";
    case TransferStage::committing: return "Übertragung wird abgeschlossen…";
    case TransferStage::done: return "Übertragung abgeschlossen";
    case TransferStage::failed: return "Übertragung fehlgeschlagen";
    case TransferStage::cancelled: return "Abgebrochen";
    default: return {};
    }
}
} // namespace

struct TransferController::Job {
    std::vector<TransferSource> sources;
    QStringList reviewed_files;
    std::vector<std::uint32_t> removals;
    std::shared_ptr<const ipod::DatabaseContent> reviewed;
};

TransferController::TransferController() = default;
TransferController::~TransferController() {
    stop_->request_stop();
    if (worker_.joinable()) worker_.join();
}
void TransferController::start(std::filesystem::path device_root, std::vector<std::filesystem::path> files,
    MediaKind kind, std::shared_ptr<const ipod::DatabaseContent> reviewed) {
    std::vector<TransferSource> sources;
    sources.reserve(files.size());
    for (auto& file : files) {
        TransferSource source;
        source.file = std::move(file);
        source.kind = kind;
        source.metadata.kind = kind;
        // Title, artist, album and the podcast fields come from the real tags;
        // plan_transfer falls back to the filename only for the title.
        sources.push_back(std::move(source));
    }
    start_job(std::move(device_root), Job{std::move(sources), {}, {}, std::move(reviewed)});
}
void TransferController::start(std::filesystem::path device_root, std::vector<TransferSource> sources) {
    start_job(std::move(device_root), Job{std::move(sources), {}, {}, {}});
}
void TransferController::start_reviewed(std::filesystem::path device_root, const LibrarySyncActions& actions,
    std::shared_ptr<const ipod::DatabaseContent> reviewed) {
    if (!reviewed) throw std::invalid_argument("A sync requires a reviewed database");
    start_job(std::move(device_root), Job{{}, actions.add_files, actions.remove_track_ids, std::move(reviewed)});
}
void TransferController::start_reviewed(std::filesystem::path device_root, std::vector<TransferSource> sources,
    std::vector<std::uint32_t> removals, std::shared_ptr<const ipod::DatabaseContent> reviewed) {
    if (!reviewed) throw std::invalid_argument("A sync requires a reviewed database");
    start_job(std::move(device_root), Job{std::move(sources), {}, std::move(removals), std::move(reviewed)});
}
void TransferController::start_job(std::filesystem::path device_root, Job job) {
    std::lock_guard lock(mutex_);
    if (progress_.active()) throw std::logic_error("A transfer is already running");
    if (worker_.joinable()) worker_.join();
    stop_ = std::make_shared<std::stop_source>();
    progress_ = {};
    progress_.stage = TransferStage::inspecting;
    progress_.files = job.sources.size() + static_cast<std::size_t>(job.reviewed_files.size());
    progress_.message = stage_text(TransferStage::inspecting);
    try {
        worker_ = std::thread([this, root = std::move(device_root), job = std::move(job)]() mutable {
            run(std::move(root), std::move(job));
        });
    } catch (...) {
        progress_ = {};
        throw;
    }
}
void TransferController::cancel() { stop_->request_stop(); }
TransferProgress TransferController::progress() const {
    std::lock_guard lock(mutex_);
    return progress_;
}
std::optional<TransferProgress> TransferController::take_finished() {
    std::lock_guard lock(mutex_);
    if (progress_.stage != TransferStage::done && progress_.stage != TransferStage::failed &&
        progress_.stage != TransferStage::cancelled)
        return std::nullopt;
    auto result = progress_;
    progress_ = {};
    return result;
}
void TransferController::publish(TransferStage stage, std::string message) {
    std::lock_guard lock(mutex_);
    progress_.stage = stage;
    progress_.message = message.empty() ? stage_text(stage) : std::move(message);
}
void TransferController::run(std::filesystem::path device_root, Job job) {
    std::unique_ptr<QTemporaryDir> staging;
    try {
        const auto stop = stop_->get_token();
        publish(TransferStage::inspecting);
        const auto device = ipod::inspect_device(device_root);
        if (!device.has_database) throw UserError("transfer/no-database", "Auf dem Gerät wurde keine iTunesDB gefunden.");
        auto bytes = load_database(device);
        if (job.reviewed && !std::ranges::equal(bytes, job.reviewed->bytes()))
            throw UserError("transfer/stale-review", "Die iPod-Datenbank hat sich geändert. Den Sync bitte erneut prüfen.");
        const auto database = job.reviewed ? std::move(job.reviewed)
            : std::make_shared<const ipod::DatabaseContent>(ipod::read_database(std::move(bytes), stop));
        publish(TransferStage::probing);
        if (!job.reviewed_files.isEmpty()) {
            LibrarySyncActions actions;
            actions.add_files = std::move(job.reviewed_files);
            job.sources = library_sync_transfer_sources(actions);
            if (static_cast<qsizetype>(job.sources.size()) != actions.add_files.size())
                throw UserError("transfer/missing-source", "Eine zur Übertragung ausgewählte Datei ist nicht mehr lesbar.");
        }
        ipod::TransferPlan plan;
        ipod::StagedTransfer staged;
        if (!job.sources.empty()) {
            ipod::TransferLimits limits;
            if (device.model) limits.video = ipod::device_video_profile(*device.model);
            plan = ipod::plan_transfer(*database, device_root, job.sources, limits, stop);
            {
                std::lock_guard lock(mutex_);
                progress_.bytes = plan.required_bytes;
                progress_.files = plan.entries.size();
            }
            staging = std::make_unique<QTemporaryDir>(QDir::temp().filePath(QStringLiteral("deintunes-staging-XXXXXX")));
            if (!staging->isValid()) throw std::runtime_error("Cannot create the transfer staging directory");
            const auto directory = std::filesystem::path(staging->path().toStdU16String());
            publish(TransferStage::staging);
            staged = ipod::stage_transfer(plan, directory, stop);
        }
        // Cover art: only when the device model is known and a file carries a
        // picture. Decoding problems never block the media transfer; the tracks
        // then simply keep no artwork link.
        std::uint32_t artwork_id = 0, artwork_size = 0;
        std::vector<ipod::CoverArtTarget> cover_targets;
        std::string cover_note;
        const auto with_cover = std::find_if(plan.entries.begin(), plan.entries.end(),
            [](const ipod::TransferEntry& entry) { return !entry.cover_art.empty(); });
        if (with_cover != plan.entries.end()) {
            if (!device.model) {
                cover_note = " (Gerätemodell unbekannt, kein Cover)";
            } else {
                const auto formats = ipod::device_cover_art_formats(device.model->family, device.model->generation);
                const auto targets = make_cover_targets(with_cover->cover_art, formats);
                if (!targets.error.empty()) {
                    cover_note = " (" + targets.error + ")";
                } else {
                    try {
                        artwork_id = ipod::next_artwork_image_id(device, 64ULL * 1024 * 1024, stop);
                        artwork_size = static_cast<std::uint32_t>(with_cover->cover_art.size());
                        cover_targets = targets.targets;
                    } catch (const std::exception& error) {
                        cover_note = std::string(" (Cover übersprungen: ") + error.what() + ")";
                    }
                }
            }
        }
        publish(TransferStage::authoring);
        std::vector<NewMediaTrack> tracks;
        tracks.reserve(plan.entries.size());
        for (const auto& entry : plan.entries) {
            auto track = entry.track;
            if (artwork_id && &entry == &*with_cover) {
                track.artwork_id = artwork_id;
                track.artwork_size = artwork_size;
            }
            tracks.push_back(std::move(track));
        }
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        ipod::MediaAdditionOptions options(now);
        options.device_time = read_device_time(device_root, device.database_path);
        options.stop = stop;
        ipod::MediaBatchAdditionDraft draft;
        if (!tracks.empty()) draft = ipod::prepare_media_batch_addition(*database, tracks, options);
        ipod::TransferCommitRequest request;
        request.staged_files = std::move(staged.files);
        for (const auto& entry : plan.entries) request.device_locations.push_back(entry.device_location);
        auto final_database = draft.database;
        if (!job.removals.empty()) {
            ipod::MediaRemovalOptions removal_options(now);
            removal_options.device_time = options.device_time;
            removal_options.stop = stop;
            const auto removal = ipod::prepare_media_removal(
                final_database ? *final_database : *database, job.removals, removal_options);
            std::set<std::uint32_t> removed_ids;
            for (const auto& removed : removal.removed) {
                removed_ids.insert(removed.track_id);
                request.remove_locations.push_back(removed.device_location);
            }
            if (removed_ids != std::set<std::uint32_t>(job.removals.begin(), job.removals.end()))
                throw UserError("transfer/stale-review", "Die iPod-Datenbank hat sich geändert. Den Sync bitte erneut prüfen.");
            final_database = removal.database;
        }
        if (!final_database) throw std::invalid_argument("Nothing to transfer");
        request.expected_source = database->bytes();
        request.database.assign(final_database->bytes().begin(), final_database->bytes().end());
        if (artwork_id) {
            // The database already links this ID, so a failure here must abort
            // the commit instead of leaving a dangling artwork reference.
            if (draft.tracks.empty()) throw UserError("transfer/artwork-unassigned", "Artwork ohne zugeordneten Titel");
            const auto at = static_cast<std::size_t>(with_cover - plan.entries.begin());
            auto cover = ipod::prepare_cover_art(device, draft.tracks.at(at).track_persistent_id,
                                                 cover_targets, 64ULL * 1024 * 1024, stop);
            if (cover.image_id != artwork_id)
                throw UserError("transfer/artwork-changed",
                             "Die Artwork-Nummer änderte sich während der Übertragung");
            for (auto& file : cover.files) request.artwork.push_back(std::move(file));
            cover_note = " (mit Cover)";
        }
        publish(TransferStage::committing);
        const auto result = ipod::commit_transfer(device, request, stop,
            [this](std::size_t files, std::uintmax_t bytes) {
                std::lock_guard lock(mutex_);
                progress_.files_done = files;
                progress_.bytes_done = bytes;
            });
        staging.reset();
        std::lock_guard lock(mutex_);
        progress_.files_removed = result.files_removed;
        progress_.cleanup_failures = result.cleanup_errors.size();
        progress_.message = stage_text(TransferStage::done) + cover_note;
        progress_.stage = TransferStage::done;
    } catch (const std::exception& error) {
        staging.reset();
        const auto cancelled = stop_->stop_requested();
        std::lock_guard lock(mutex_);
        progress_.stage = cancelled ? TransferStage::cancelled : TransferStage::failed;
        progress_.message = cancelled ? stage_text(TransferStage::cancelled) : error.what();
        progress_.error = cancelled ? std::string{} : error.what();
    }
}
} // namespace deintunes::desktop::qt
