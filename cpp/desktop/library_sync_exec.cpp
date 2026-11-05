// SPDX-License-Identifier: MIT
#include "library_sync_exec.hpp"
#include "deintunes/ipod/media_removal.hpp"
#include "deintunes/ipod/media_transfer.hpp"
#include <QFileInfo>
#include <cctype>
#include <system_error>

namespace deintunes::desktop::qt {
namespace {

std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}

// The file name without its extension, UTF-8 encoded: the reference's title
// fallback for a file that carries no tags (sync_executor.py).
std::string stem_text(const std::filesystem::path& file) {
    const auto stem = file.stem().u8string();
    return std::string(reinterpret_cast<const char*>(stem.data()), stem.size());
}

// "mp3", "m4a" or "m4b" for the file types the device knows; everything else
// keeps plan_transfer's measurement.
std::string filetype_of(const std::filesystem::path& file) {
    auto extension = file.extension().u8string();
    std::string type(reinterpret_cast<const char*>(extension.data()), extension.size());
    for (auto& character : type)
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    if (type == ".mp3") return "mp3";
    if (type == ".m4a") return "m4a";
    if (type == ".m4b") return "m4b";
    return {};
}

} // namespace

LibrarySyncActions plan_library_sync_actions(const SyncReview& review) {
    LibrarySyncActions actions;
    for (const auto& item : review.items) {
        if (!item.selected) continue;
        switch (item.action) {
        case SyncAction::remove:
            // sync_executor.py removes the row first so the copy that follows
            // has room for a replaced file.
            if (item.trackId != 0) actions.remove_track_ids.push_back(item.trackId);
            actions.bytes_remove += item.bytes;
            break;
        case SyncAction::update_file:
            if (item.trackId != 0) actions.remove_track_ids.push_back(item.trackId);
            actions.bytes_remove += item.bytes;
            if (!item.sourcePath.isEmpty()) {
                actions.add_files << item.sourcePath;
                actions.bytes_add += static_cast<quint64>(QFileInfo(item.sourcePath).size());
            }
            break;
        case SyncAction::add:
            if (item.sourcePath.isEmpty() || !QFileInfo::exists(item.sourcePath)) break;
            actions.add_files << item.sourcePath;
            actions.bytes_add += static_cast<quint64>(QFileInfo(item.sourcePath).size());
            break;
        default:
            // UPDATE_METADATA, UPDATE_ARTWORK and the count actions have no
            // device write yet; they stay out of the plan.
            break;
        }
    }
    return actions;
}

LibrarySyncRemovalResult apply_library_sync_removals(
    const ipod::DeviceInfo& device, const ipod::DatabaseContent& database,
    const std::vector<std::uint32_t>& track_ids, std::int64_t now,
    const ipod::DeviceTimeContext& device_time, std::stop_token stop) {
    LibrarySyncRemovalResult result;
    if (track_ids.empty()) {
        result.ok = true;
        return result;
    }
    try {
        ipod::MediaRemovalOptions options(now);
        options.device_time = device_time;
        options.stop = stop;
        // A draft is either consistent or throws; nothing is written here.
        const auto draft = ipod::prepare_media_removal(database, track_ids, options);
        if (draft.removed.empty()) {
            // Every requested row disappeared from the snapshot: nothing to do.
            result.ok = true;
            return result;
        }
        ipod::RemovalCommitRequest request;
        const auto bytes = draft.database->bytes();
        request.database.assign(bytes.begin(), bytes.end());
        for (const auto& removed : draft.removed)
            request.device_locations.push_back(removed.device_location);
        const auto commit = ipod::commit_removal(device, request, stop);
        result.ok = true;
        result.removed = commit.files_removed;
        result.backup = commit.backup;
    } catch (const std::exception& failure) {
        result.ok = false;
        result.error = QString::fromUtf8(failure.what());
    }
    return result;
}

std::vector<ipod::TransferSource> library_sync_transfer_sources(const LibrarySyncActions& actions) {
    std::vector<ipod::TransferSource> sources;
    sources.reserve(static_cast<std::size_t>(actions.add_files.size()));
    for (const auto& file : actions.add_files) {
        if (file.isEmpty()) continue;
        const auto path = fs_path(file);
        std::error_code error;
        // A vanished file is dropped here instead of failing the whole batch later.
        if (!std::filesystem::is_regular_file(path, error) || error) continue;
        ipod::MediaFileTags tags;
        try {
            tags = ipod::read_media_tags(path);
        } catch (const std::exception&) {
            // A broken tag block must not lose the file: the name carries the title.
            tags = ipod::MediaFileTags{};
        }
        ipod::TransferSource source;
        source.file = path;
        // The tags decide whether the file belongs to the podcast, audiobook or
        // music bucket; a file without tags is music.
        source.kind = tags.is_podcast ? ipod::MediaKind::podcast
                      : (tags.is_audiobook ? ipod::MediaKind::audiobook : ipod::MediaKind::music);
        auto& metadata = source.metadata;
        metadata.kind = source.kind;
        metadata.title = tags.title;
        // The reference's unknown-metadata fallback: the file name is the title.
        if (metadata.title.empty()) metadata.title = stem_text(path);
        metadata.artist = tags.artist;
        metadata.album = tags.album;
        metadata.album_artist = tags.album_artist;
        metadata.genre = tags.genre;
        metadata.composer = tags.composer;
        metadata.comment = tags.comment;
        metadata.grouping = tags.grouping;
        metadata.category = tags.category;
        metadata.description = tags.description;
        metadata.subtitle = tags.subtitle;
        metadata.show_name = tags.show_name;
        metadata.episode_id = tags.episode_id;
        metadata.network_name = tags.network_name;
        metadata.keywords = tags.keywords;
        metadata.sort_show = tags.sort_show;
        metadata.show_locale = tags.show_locale;
        metadata.podcast_enclosure_url = tags.podcast_enclosure_url;
        metadata.podcast_rss_url = tags.podcast_rss_url;
        metadata.year = tags.year;
        metadata.track_number = tags.track_number;
        metadata.total_tracks = tags.total_tracks;
        // The device counts from one, so a missing disc value stays at 1.
        metadata.disc_number = tags.disc_number == 0 ? 1U : tags.disc_number;
        metadata.total_discs = tags.total_discs == 0 ? 1U : tags.total_discs;
        metadata.chapters = tags.chapters;
        if (const auto filetype = filetype_of(path); !filetype.empty())
            metadata.filetype = filetype;
        sources.push_back(std::move(source));
    }
    return sources;
}

} // namespace deintunes::desktop::qt
