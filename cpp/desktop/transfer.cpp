// SPDX-License-Identifier: MIT
#include "transfer.hpp"
#include "user_error.hpp"
#include "cover_art.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include <algorithm>
#include <fstream>
#include <system_error>

namespace deintunes::desktop::qt {
namespace {
using ipod::DeviceInfo;
using ipod::MediaKind;
using ipod::NewMediaTrack;
using ipod::TransferSource;

std::string utf8(const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}
std::vector<std::uint8_t> load_database(const DeviceInfo& device) {
    std::ifstream input(device.database_path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot read the device database");
    const auto end = input.tellg();
    if (end <= 0) throw std::runtime_error("The device database is empty");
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

TransferController::TransferController() = default;
TransferController::~TransferController() {
    stop_->request_stop();
    if (worker_.joinable()) worker_.join();
}
void TransferController::start(std::filesystem::path device_root, std::vector<std::filesystem::path> files,
    MediaKind kind) {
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
    start(std::move(device_root), std::move(sources));
}
void TransferController::start(std::filesystem::path device_root, std::vector<TransferSource> sources) {
    std::lock_guard lock(mutex_);
    if (progress_.active()) throw std::logic_error("A transfer is already running");
    if (worker_.joinable()) worker_.join();
    stop_ = std::make_shared<std::stop_source>();
    progress_ = {};
    progress_.stage = TransferStage::inspecting;
    progress_.files = sources.size();
    progress_.message = stage_text(TransferStage::inspecting);
    worker_ = std::thread([this, root = std::move(device_root), sources = std::move(sources)]() mutable {
        run(std::move(root), std::move(sources));
    });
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
void TransferController::run(std::filesystem::path device_root, std::vector<TransferSource> sources) {
    std::filesystem::path staging;
    try {
        const auto stop = stop_->get_token();
        publish(TransferStage::inspecting);
        const auto device = ipod::inspect_device(device_root);
        if (!device.has_database) throw UserError("transfer/no-database", "Auf dem Gerät wurde keine iTunesDB gefunden.");
        const auto database = ipod::read_database(load_database(device), stop);
        publish(TransferStage::probing);
        auto plan = ipod::plan_transfer(database, device_root, sources, {}, stop);
        {
            std::lock_guard lock(mutex_);
            progress_.bytes = plan.required_bytes;
            progress_.files = plan.entries.size();
        }
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        staging = std::filesystem::temp_directory_path() / ("deintunes-staging-" + std::to_string(stamp));
        publish(TransferStage::staging);
        auto staged = ipod::stage_transfer(plan, staging, stop);
        {
            std::lock_guard lock(mutex_);
            progress_.bytes_done = staged.bytes;
            progress_.files_done = staged.files.size();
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
            if (artwork_id) {
                track.artwork_id = artwork_id;
                track.artwork_size = artwork_size;
            }
            tracks.push_back(std::move(track));
        }
        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        ipod::MediaAdditionOptions options(now);
        options.stop = stop;
        auto draft = ipod::prepare_media_batch_addition(database, tracks, options);
        publish(TransferStage::committing);
        ipod::TransferCommitRequest request;
        request.staged_files = staged.files;
        for (const auto& entry : plan.entries) request.device_locations.push_back(entry.device_location);
        request.database.assign(draft.database->bytes().begin(), draft.database->bytes().end());
        if (artwork_id) {
            // The database already links this ID, so a failure here must abort
            // the commit instead of leaving a dangling artwork reference.
            if (draft.tracks.empty()) throw UserError("transfer/artwork-unassigned", "Artwork ohne zugeordneten Titel");
            auto cover = ipod::prepare_cover_art(device, draft.tracks.front().track_persistent_id,
                                                 cover_targets, 64ULL * 1024 * 1024, stop);
            if (cover.image_id != artwork_id)
                throw UserError("transfer/artwork-changed",
                             "Die Artwork-Nummer änderte sich während der Übertragung");
            for (auto& file : cover.files) request.artwork.push_back(std::move(file));
            cover_note = " (mit Cover)";
        }
        const auto result = ipod::commit_transfer(device, request, stop);
        std::error_code ignored;
        std::filesystem::remove_all(staging, ignored);
        staging.clear();
        publish(TransferStage::done, "Übertragung abgeschlossen: " + std::to_string(result.files_written) +
                                     " Datei(en), vorherige Datenbank als " + utf8(result.backup.filename()) +
                                     " gesichert" + cover_note);
    } catch (const std::exception& error) {
        std::error_code ignored;
        if (!staging.empty()) std::filesystem::remove_all(staging, ignored);
        const auto cancelled = stop_->stop_requested();
        std::lock_guard lock(mutex_);
        progress_.stage = cancelled ? TransferStage::cancelled : TransferStage::failed;
        progress_.message = cancelled ? stage_text(TransferStage::cancelled) : error.what();
        progress_.error = cancelled ? std::string{} : error.what();
    }
}
} // namespace deintunes::desktop::qt
