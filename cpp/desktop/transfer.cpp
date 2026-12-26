// SPDX-License-Identifier: MIT
#include "transfer.hpp"
#include "transfer_duplicates.hpp"
#include "deintunes/ipod/media_replacement.hpp"
#include "user_error.hpp"
#include "path_text.hpp"
#include <QFileInfo>
#include "cover_art.hpp"
#include "library_sync_exec.hpp"
#include "podcast_sync.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/media_removal.hpp"
#include <QByteArrayView>
#include <QDir>
#include <QHash>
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
QString item_label(const NewMediaTrack& track, const std::filesystem::path& file) {
    auto title = QString::fromStdString(track.title).simplified();
    if (title.isEmpty()) title = qt_path(file.stem());
    const auto& show = track.show_name.empty() ? track.album : track.show_name;
    const auto context = QString::fromStdString(
        track.kind == MediaKind::podcast && !show.empty() ? show : track.artist).simplified();
    if (!context.isEmpty() && context != title) title += QStringLiteral(" · ") + context;
    return title;
}

std::string stage_text(TransferStage stage) {
    switch (stage) {
    case TransferStage::inspecting: return "Gerät wird geprüft…";
    case TransferStage::duplicate: return "Bereits auf dem iPod";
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
    QStringList display_names = {};
    std::vector<std::uint32_t> update_track_ids = {};
    QString label(std::size_t index) const {
        if (index < static_cast<std::size_t>(display_names.size()) && !display_names[index].isEmpty())
            return display_names[index];
        if (index < sources.size()) return item_label(sources[index].metadata, sources[index].file);
        return QFileInfo(reviewed_files.at(index)).completeBaseName();
    }
};

TransferController::TransferController(bool interactive) : interactive_(interactive) {}
void TransferController::resolve_duplicate(bool replace) {
    std::lock_guard lock(mutex_);
    if (progress_.stage != TransferStage::duplicate) return;
    replace_ = replace;
    progress_.stage = TransferStage::probing;
    duplicate_ready_.notify_one();
}
TransferController::~TransferController() {
    stop_->request_stop();
    if (worker_.joinable()) worker_.join();
}
void TransferController::start(std::filesystem::path device_root, std::vector<std::filesystem::path> files,
    MediaKind kind, std::shared_ptr<const ipod::DatabaseContent> reviewed, QStringList display_names) {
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
    start_job(std::move(device_root), Job{std::move(sources), {}, {}, std::move(reviewed), std::move(display_names)});
}
void TransferController::start(std::filesystem::path device_root, std::vector<TransferSource> sources) {
    start_job(std::move(device_root), Job{std::move(sources), {}, {}, {}});
}
void TransferController::start_reviewed(std::filesystem::path device_root, const LibrarySyncActions& actions,
    std::shared_ptr<const ipod::DatabaseContent> reviewed) {
    if (!reviewed) throw std::invalid_argument("A sync requires a reviewed database");
    if (!actions.update_track_ids.empty() &&
        actions.update_track_ids.size() != static_cast<std::size_t>(actions.add_files.size()))
        throw std::invalid_argument("Sync updates and files differ in count");
    start_job(std::move(device_root), Job{{}, actions.add_files, actions.remove_track_ids,
                                         std::move(reviewed), {}, actions.update_track_ids});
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
    if (progress_.files) {
        progress_.item_number = 1;
        progress_.item_label = job.label(0);
    }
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
        std::vector<std::uint32_t> targets; // zero adds a new record, otherwise replace its audio
        std::map<std::uint32_t, NewMediaTrack> replacements;
        if (!job.sources.empty()) {
            ipod::TransferLimits limits;
            limits.defer_space_check_until_staging = true;
            if (device.model) limits.video = ipod::device_video_profile(*device.model);
            plan = ipod::plan_transfer(*database, device_root, job.sources, limits, stop,
                [&](std::size_t index) {
                    std::lock_guard lock(mutex_);
                    progress_.item_number = index + 1;
                    progress_.item_label = job.label(index);
                });
            // The plan now has real embedded tags. Prefer a PC library's display
            // name if provided, without changing any metadata written to the iPod.
            job.display_names.resize(plan.entries.size());
            for (std::size_t i = 0; i < plan.entries.size(); ++i)
                if (job.display_names[i].isEmpty())
                    job.display_names[i] = item_label(plan.entries[i].track, plan.entries[i].source);
            // Resolve every conflict before staging or acquiring the device
            // lock. Keep entries, labels and approved ids in identical order.
            const TransferDuplicates existing(*database, stop);
            std::set<std::uint32_t> decided;
            std::set<std::filesystem::path> selected;
            std::size_t skipped = 0;
            plan.required_bytes = 0;
            for (std::size_t i = 0; i < plan.entries.size(); ++i) {
                if (stop.stop_requested()) throw std::runtime_error("Abgebrochen");
                auto& entry = plan.entries[i];
                const auto update = job.update_track_ids.empty() ? 0U : job.update_track_ids[i];
                if (!selected.insert(entry.source).second) {
                    if (update) std::erase(job.removals, update);
                    ++skipped;
                    continue;
                }
                const auto match = existing.find(entry.track);
                if (match.id) {
                    // The preview may have matched by filename while the tags
                    // identify another duplicate. Skipping or overwriting that
                    // duplicate must not also delete the preview's update target.
                    if (update && update != match.id) std::erase(job.removals, update);
                    std::erase(job.removals, match.id);
                    if (!interactive_ || !decided.insert(match.id).second) { ++skipped; continue; }
                    std::unique_lock lock(mutex_);
                    replace_.reset();
                    progress_.stage = TransferStage::duplicate;
                    progress_.message = stage_text(progress_.stage);
                    progress_.item_number = i + 1;
                    progress_.item_label = job.display_names[i];
                    progress_.existing_label = match.label;
                    if (!duplicate_ready_.wait(lock, stop, [&] { return replace_.has_value(); }))
                        throw std::runtime_error("Abgebrochen");
                    progress_.existing_label.clear();
                    if (!*replace_) { ++skipped; continue; }
                    entry.cover_art.clear(); // keep the existing artwork link
                }
                plan.required_bytes += entry.facts.size_bytes;
                const auto next = targets.size();
                if (next != i) {
                    plan.entries[next] = std::move(entry);
                    job.display_names[next] = std::move(job.display_names[i]);
                }
                targets.push_back(match.id);
            }
            plan.entries.resize(targets.size());
            job.display_names.resize(targets.size());
            {
                std::lock_guard lock(mutex_);
                progress_.skipped = skipped;
                progress_.bytes = plan.required_bytes;
                progress_.files = plan.entries.size();
                if (plan.entries.empty()) {
                    progress_.item_label.clear();
                    progress_.item_number = 0;
                    if (job.removals.empty()) {
                        progress_.stage = TransferStage::done;
                        progress_.message = "Übertragung übersprungen";
                        return;
                    }
                }
            }
        }
        if (!plan.entries.empty()) {
            // The user may have spent some time reviewing duplicates. Check
            // current free space against only the files still to be copied.
            plan.available_bytes = std::filesystem::space(device_root).available;
            staging = std::make_unique<QTemporaryDir>(QDir::temp().filePath(QStringLiteral("deintunes-staging-XXXXXX")));
            if (!staging->isValid()) throw std::runtime_error("Cannot create the transfer staging directory");
            const auto directory = std::filesystem::path(staging->path().toStdU16String());
            publish(TransferStage::staging);
            staged = ipod::stage_transfer(plan, directory, stop, [&](std::size_t index) {
                std::lock_guard lock(mutex_);
                progress_.item_number = index + 1;
                progress_.item_label = job.display_names[index];
            });
        }
        publish(TransferStage::authoring);
        std::optional<ipod::CoverArtBatch> artwork;
        std::span<const std::uint32_t> formats;
        std::string cover_note;
        if (std::ranges::any_of(plan.entries, [](const auto& entry) { return !entry.cover_art.empty(); })) {
            if (!device.model) {
                cover_note = " (Gerätemodell unbekannt, kein Cover)";
            } else if (database->index.version <= 0x19) {
                cover_note = " (Datenbank unterstützt keine Cover-Verknüpfungen)";
            } else {
                formats = ipod::device_cover_art_formats(device.model->family, device.model->generation);
                try {
                    if (!formats.empty()) artwork.emplace(device, 64ULL * 1024 * 1024, stop);
                    else cover_note = " (Für dieses Gerät sind keine Cover-Formate bekannt.)";
                } catch (const std::exception& error) {
                    if (stop.stop_requested()) throw;
                    cover_note = std::string(" (Cover übersprungen: ") + error.what() + ")";
                }
            }
        }
        std::vector<NewMediaTrack> tracks;
        tracks.reserve(plan.entries.size());
        // These views refer to the unchanged picture buffers in plan.entries.
        // Repeated album art is scaled and encoded only once per batch.
        QHash<QByteArrayView, std::size_t> pictures;
        std::vector<std::size_t> cover_tracks;
        for (std::size_t i = 0; i < plan.entries.size(); ++i) {
            if (stop.stop_requested()) throw std::runtime_error("Abgebrochen");
            auto& entry = plan.entries[i];
            if (targets[i]) {
                replacements.emplace(targets[i], std::move(entry.track));
                continue;
            }
            auto track = std::move(entry.track);
            if (artwork && !entry.cover_art.empty()) {
                const QByteArrayView bytes(entry.cover_art.data(), static_cast<qsizetype>(entry.cover_art.size()));
                const auto prior = pictures.constFind(bytes);
                const auto size = static_cast<std::uint32_t>(entry.cover_art.size());
                if (prior != pictures.cend()) {
                    track.artwork_id = artwork->repeat(prior.value());
                } else {
                    const auto picture = make_cover_targets(entry.cover_art, formats);
                    if (picture.error.empty()) {
                        track.artwork_id = artwork->add(picture.targets, size);
                        pictures.insert(bytes, cover_tracks.size());
                    } else {
                        // A broken picture must not suppress the next title's cover.
                        cover_note = " (" + picture.error + ")";
                    }
                }
                if (track.artwork_id) {
                    track.artwork_size = size;
                    cover_tracks.push_back(tracks.size());
                }
            }
            tracks.push_back(std::move(track));
        }
        pictures.clear();
        for (auto& entry : plan.entries) std::vector<std::uint8_t>().swap(entry.cover_art);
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
        if (!replacements.empty()) {
            auto replaced = ipod::prepare_media_replacements(
                final_database ? *final_database : *database, replacements, options);
            final_database = std::move(replaced.database);
            request.remove_locations = std::move(replaced.previous_locations);
        }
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
        if (!cover_tracks.empty()) {
            // Index the additions, not the original selection, which can also
            // contain skipped and overwritten tracks. Commit both DBs together.
            std::vector<std::uint64_t> owners;
            owners.reserve(cover_tracks.size());
            for (const auto index : cover_tracks) owners.push_back(draft.tracks.at(index).track_persistent_id);
            auto cover = std::move(*artwork).finish(owners);
            // Staging verified the audio budget and reserve. Add only the new
            // shard bytes and the new ArtworkDB, counting shared frames once.
            auto remaining = plan.available_bytes - plan.reserve_bytes - plan.required_bytes;
            for (const auto& file : cover.files) {
                if (file.bytes.size() > remaining)
                    throw std::runtime_error("Not enough free space on the device for artwork");
                remaining -= file.bytes.size();
            }
            request.artwork = std::move(cover.files);
            request.expected_artwork = std::move(cover.expected_source);
            cover_note = " (mit Cover)" + cover_note;
        }
        {
            std::lock_guard lock(mutex_);
            progress_.stage = TransferStage::committing;
            progress_.message = stage_text(progress_.stage);
            if (!job.display_names.isEmpty()) {
                progress_.item_number = 1;
                progress_.item_label = job.display_names.front();
            }
        }
        const auto result = ipod::commit_transfer(device, request, stop,
            [this, &job](std::size_t files, std::uintmax_t bytes) {
                std::lock_guard lock(mutex_);
                // During copy, files counts fully committed payloads. Keep the
                // last title visible while the database itself is published.
                if (files != progress_.files_done && files < progress_.files) {
                    progress_.item_number = files + 1;
                    progress_.item_label = job.display_names[files];
                }
                progress_.files_done = files;
                progress_.bytes_done = bytes;
            });
        staging.reset();
        std::lock_guard lock(mutex_);
        progress_.replaced = replacements.size();
        progress_.files_removed = std::min(result.files_removed, job.removals.size());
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
