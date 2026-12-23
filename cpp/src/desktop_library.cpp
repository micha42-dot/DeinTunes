// SPDX-License-Identifier: MIT
#include "deintunes/desktop/library.hpp"
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/unicode_text.hpp"
#include <algorithm>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <limits>
#include <set>
#include <thread>
#include <map>

namespace deintunes::desktop {
namespace {
using namespace ipod;
constexpr std::size_t max_search_bytes = 128 * 1024 * 1024;
void check(std::stop_token stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Library request cancelled");
}
std::optional<std::uint64_t> number(const DatabaseContent& database, const RecordIndex& record, std::string_view name) {
    const auto field = database.field(record, name);
    if (!field) return {};
    if (const auto value = std::get_if<std::uint64_t>(&*field)) return *value;
    throw std::logic_error("Unexpected library field type");
}
std::optional<std::string> text(const MediaRecord& record, std::uint32_t type) {
    const MetadataObject* found = nullptr;
    for (const auto& object : record.metadata) {
        if (object.type != type) continue;
        if (found) return {};
        found = &object;
    }
    return found ? found->text : std::nullopt;
}
MediaCategory category(std::optional<std::uint64_t> type) {
    if (!type) return MediaCategory::unknown;
    switch (*type) {
    case 1: return MediaCategory::music;
    case 4: case 6: return MediaCategory::podcasts;
    case 8: return MediaCategory::audiobooks;
    case 0x40: case 0x60: return MediaCategory::tv_shows;
    case 2: return MediaCategory::movies;
    case 0x20: return MediaCategory::videos;
    default: return MediaCategory::unknown;
    }
}
std::shared_ptr<const LibrarySnapshot> project(std::vector<std::uint8_t> bytes, bool compressed, LibraryLimits limits, std::stop_token stop,
                                             const std::filesystem::path& path = {}) {
    check(stop);
    auto database = std::make_shared<const DatabaseContent>(read_database(std::move(bytes), stop));
    check(stop);
    if (database->tracks.size() > limits.tracks) throw DatabaseError(DatabaseErrorCode::too_large, 0, "Desktop track budget exceeded");
    auto snapshot = std::make_shared<LibrarySnapshot>();
    snapshot->database = database; snapshot->source_was_compressed = compressed; snapshot->source_path = path;
    snapshot->tracks.reserve(database->tracks.size()); snapshot->search_keys.reserve(database->tracks.size());
    std::set<std::uint64_t> ids;
    std::size_t search_bytes = 0;
    for (const auto& record : database->tracks) {
        check(stop);
        const auto id = number(*database, record.chunk, "track_id");
        if (!id || *id > 0xffffffffULL || !ids.insert(*id).second) throw DatabaseError(DatabaseErrorCode::invalid_header, record.chunk.offset, "Missing or duplicate library track ID");
        LibraryTrack row{static_cast<std::uint32_t>(*id), number(*database, record.chunk, "db_track_id"), number(*database, record.chunk, "length"),
            number(*database, record.chunk, "date_added"), number(*database, record.chunk, "date_released"), number(*database, record.chunk, "media_type"),
            text(record, 1), text(record, 4), text(record, 3), text(record, 5), MediaCategory::unknown};
        row.category = category(row.media_type);
        // Zero means "no artwork"; an ID outside 32 bits is not a valid MHII link.
        if (const auto artwork = number(*database, record.chunk, "artwork_id_ref");
            artwork && *artwork > 0 && *artwork <= 0xffffffffULL)
            row.artwork_id = static_cast<std::uint32_t>(*artwork);
        LibrarySearchKeys keys;
        const std::optional<std::string>* fields[]{&row.title, &row.artist, &row.album, &row.genre};
        for (std::size_t i = 0; i < 4; ++i) {
            if (!*fields[i]) continue;
            const auto& value = **fields[i];
            // Bound both copied source text and worst-case folded expansion
            // before allocating normalized search keys.
            if (value.size() > 65536 || value.size() > (max_search_bytes - search_bytes) / 13)
                throw DatabaseError(DatabaseErrorCode::too_large, record.chunk.offset, "Desktop text budget exceeded");
            search_bytes += value.size() * 13;
            keys.text[i] = fold_unicode_text(value);
        }
        snapshot->tracks.push_back(std::move(row)); snapshot->search_keys.push_back(std::move(keys));
    }
    ids.clear();
    for (const auto& source : database->playlists) {
        check(stop);
        if (source.dataset_type != 2) continue;
        const auto id = number(*database, source.record.chunk, "playlist_id");
        if (!id || !ids.insert(*id).second) throw DatabaseError(DatabaseErrorCode::invalid_header, source.record.chunk.offset, "Missing or duplicate primary playlist ID");
        LibraryPlaylist row{*id, text(source.record, 1), {}, false, number(*database, source.record.chunk, "master_flag").value_or(0) != 0};
        bool prefs = false, rules = false;
        for (const auto& object : source.record.metadata) { prefs |= object.type == 50u; rules |= object.type == 51u; }
        row.smart = prefs && rules;
        if (prefs != rules) throw DatabaseError(DatabaseErrorCode::invalid_header, source.record.chunk.offset, "Incomplete smart playlist metadata");
        for (const auto& entry : source.entries) {
            check(stop);
            const auto track = number(*database, entry.record.chunk, "track_id");
            if (!track || *track > 0xffffffffULL) throw DatabaseError(DatabaseErrorCode::invalid_header, entry.record.chunk.offset, "Missing playlist track ID");
            row.track_ids.push_back(static_cast<std::uint32_t>(*track));
        }
        snapshot->playlists.push_back(std::move(row));
    }
    check(stop); return snapshot;
}
std::vector<std::uint8_t> load_file(const std::filesystem::path& path, LibraryLimits limits, std::stop_token stop) {
    check(stop);
    std::error_code error;
    if (!std::filesystem::is_regular_file(path, error) || error) throw DatabaseError(DatabaseErrorCode::io, 0, "Library source is not a readable regular file");
    const auto before_time = std::filesystem::last_write_time(path, error);
    if (error) throw DatabaseError(DatabaseErrorCode::io, 0, "Cannot inspect library source timestamp");
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw DatabaseError(DatabaseErrorCode::io, 0, "Cannot open library source");
    const auto size = input.tellg();
    if (size < 0) throw DatabaseError(DatabaseErrorCode::io, 0, "Cannot determine library source length");
    if (static_cast<std::uintmax_t>(size) > std::min<std::uintmax_t>(limits.database_bytes, 512ULL * 1024 * 1024))
        throw DatabaseError(DatabaseErrorCode::too_large, 0, "Library source exceeds byte budget");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size)); input.seekg(0);
    for (std::size_t at = 0; at < bytes.size();) {
        check(stop);
        const auto count = std::min<std::size_t>(65536, bytes.size() - at);
        if (!input.read(reinterpret_cast<char*>(bytes.data() + at), static_cast<std::streamsize>(count)))
            throw DatabaseError(DatabaseErrorCode::io, at, "Library source changed or could not be read completely");
        at += count;
    }
    if (input.peek() != std::char_traits<char>::eof()) throw DatabaseError(DatabaseErrorCode::io, 0, "Library source grew during reading");
    const auto after_time = std::filesystem::last_write_time(path, error);
    if (error || before_time != after_time) throw DatabaseError(DatabaseErrorCode::io, 0, "Library source changed during reading");
    check(stop); return bytes;
}
} // namespace

std::shared_ptr<const LibrarySnapshot> read_library(std::vector<std::uint8_t> bytes, LibraryLimits limits, std::stop_token stop) {
    check(stop);
    auto decoded = decode_itunes_database(bytes, limits.database_bytes, stop);
    // Release the original envelope before constructing the metadata model.
    std::vector<std::uint8_t>{}.swap(bytes);
    return project(std::move(decoded.bytes), decoded.source_was_compressed, limits, stop);
}
std::vector<std::size_t> select_library(const LibrarySnapshot& snapshot, const LibraryFilter& query, std::stop_token stop) {
    check(stop);
    if (snapshot.search_keys.size() != snapshot.tracks.size()) throw std::invalid_argument("Incomplete desktop search index");
    if (query.category && (*query.category < MediaCategory::music || *query.category > MediaCategory::unknown)) throw std::invalid_argument("Invalid desktop media category");
    if (query.sort < TrackSort::source_order || query.sort > TrackSort::date_released) throw std::invalid_argument("Invalid desktop sort key");
    const auto needle = fold_unicode_text(query.search);
    std::vector<std::size_t> rows; rows.reserve(snapshot.tracks.size());
    std::vector<std::size_t> candidates;
    if (query.playlist_id) {
        const auto playlist = std::find_if(snapshot.playlists.begin(), snapshot.playlists.end(), [&](const auto& item) { return item.id == *query.playlist_id; });
        if (playlist == snapshot.playlists.end()) throw std::invalid_argument("Unknown desktop playlist");
        std::map<std::uint32_t, std::size_t> positions;
        for (std::size_t i = 0; i < snapshot.tracks.size(); ++i) { check(stop); positions.emplace(snapshot.tracks[i].id, i); }
        for (const auto id : playlist->track_ids) {
            check(stop); const auto found = positions.find(id);
            if (found == positions.end()) throw std::invalid_argument("Playlist references a missing track");
            candidates.push_back(found->second);
        }
    } else {
        candidates.reserve(snapshot.tracks.size());
        for (std::size_t i = 0; i < snapshot.tracks.size(); ++i) candidates.push_back(i);
    }
    for (const auto i : candidates) {
        check(stop); const auto& row = snapshot.tracks[i];
        if (query.category && row.category != *query.category) continue;
        bool match = needle.empty();
        for (const auto& value : snapshot.search_keys[i].text) if (value && value->find(needle) != std::u32string::npos) match = true;
        if (match) rows.push_back(i);
    }
    if (query.sort != TrackSort::source_order) {
        std::stable_sort(rows.begin(), rows.end(), [&](auto a, auto b) {
            check(stop);
            const auto less = [&](const auto& left, const auto& right) {
                if (left.has_value() != right.has_value()) return left.has_value(); // unavailable cells always last
                if (!left) return false;
                return query.ascending ? *left < *right : *right < *left;
            };
            switch (query.sort) {
            case TrackSort::title: return less(snapshot.search_keys[a].text[0], snapshot.search_keys[b].text[0]);
            case TrackSort::artist: return less(snapshot.search_keys[a].text[1], snapshot.search_keys[b].text[1]);
            case TrackSort::album: return less(snapshot.search_keys[a].text[2], snapshot.search_keys[b].text[2]);
            case TrackSort::duration: return less(snapshot.tracks[a].duration_ms, snapshot.tracks[b].duration_ms);
            case TrackSort::date_added: return less(snapshot.tracks[a].date_added_mac, snapshot.tracks[b].date_added_mac);
            case TrackSort::date_released: return less(snapshot.tracks[a].date_released_mac, snapshot.tracks[b].date_released_mac);
            case TrackSort::source_order: break;
            }
            return false;
        });
    }
    check(stop); return rows;
}
LibraryPage query_library(const LibrarySnapshot& snapshot, const LibraryQuery& query, std::stop_token stop) {
    check(stop);
    if (query.limit > 1000) throw std::invalid_argument("Desktop page size exceeds 1000 rows");
    const auto rows = select_library(snapshot, query, stop);
    LibraryPage result{rows.size(), {}};
    const auto first = std::min(query.offset, rows.size()), count = std::min(query.limit, rows.size() - first);
    result.rows.assign(rows.begin() + static_cast<std::ptrdiff_t>(first), rows.begin() + static_cast<std::ptrdiff_t>(first + count));
    check(stop); return result;
}

struct LibraryReader::Impl {
    struct Request {
        std::uint64_t ticket;
        std::filesystem::path path;
        LibraryLimits limits;
        std::shared_ptr<const LibrarySnapshot> query_snapshot;
        LibraryQuery query;
        bool full_selection = false;
        LibraryLoader loader = {};
    };
    std::mutex mutex;
    std::condition_variable_any condition;
    std::optional<Request> pending;
    std::optional<LibraryLoadNotice> notice;
    std::uint64_t latest = 0;
    std::filesystem::path latest_path;
    bool cancelled = false;
    std::stop_source active;
    std::jthread worker;
    Impl() : worker([this](std::stop_token stop) { run(stop); }) {}
    ~Impl() {
        worker.request_stop();
        { std::lock_guard lock(mutex); active.request_stop(); pending.reset(); }
        condition.notify_all(); // worker is joined before other fields are destroyed
    }
    void publish(const Request& request, LibraryLoadStage stage, std::shared_ptr<const LibrarySnapshot> snapshot = {},
                 std::optional<DatabaseErrorCode> code = {}, std::string message = {}, std::optional<LibraryPage> page = {},
                 std::shared_ptr<const std::vector<std::size_t>> selection = {}, std::vector<LibrarySourceChoice> choices = {}) {
        std::lock_guard lock(mutex);
        if (request.ticket != latest || cancelled) return;
        notice = LibraryLoadNotice{request.ticket, stage, request.path, std::move(snapshot), code, std::move(message), std::move(page), std::move(selection), std::move(choices)};
        condition.notify_all();
    }
    void run(std::stop_token stop) {
        while (!stop.stop_requested()) {
            std::optional<Request> request; std::stop_token job;
            {
                std::unique_lock lock(mutex);
                condition.wait(lock, stop, [&] { return pending.has_value(); });
                if (stop.stop_requested()) break;
                request = std::move(pending); pending.reset(); active = std::stop_source{}; job = active.get_token();
            }
            try {
                if (request->query_snapshot) {
                    publish(*request, LibraryLoadStage::querying);
                    if (request->full_selection) {
                        auto selection = std::make_shared<const std::vector<std::size_t>>(select_library(*request->query_snapshot, request->query, job));
                        publish(*request, LibraryLoadStage::ready, request->query_snapshot, {}, {}, {}, std::move(selection));
                        continue;
                    }
                    auto page = query_library(*request->query_snapshot, request->query, job);
                    publish(*request, LibraryLoadStage::ready, request->query_snapshot, {}, {}, std::move(page));
                    continue;
                }
                publish(*request, LibraryLoadStage::reading);
                if (request->loader) {
                    auto snapshot = request->loader(request->path, request->limits, job);
                    if (!snapshot) throw std::invalid_argument("Library adapter returned no snapshot");
                    check(job); publish(*request, LibraryLoadStage::ready, std::move(snapshot)); continue;
                }
                auto bytes = load_file(request->path, request->limits, job);
                publish(*request, LibraryLoadStage::decoding);
                auto decoded = decode_itunes_database(bytes, request->limits.database_bytes, job);
                std::vector<std::uint8_t>{}.swap(bytes);
                publish(*request, LibraryLoadStage::projecting);
                auto snapshot = project(std::move(decoded.bytes), decoded.source_was_compressed, request->limits, job, request->path);
                publish(*request, LibraryLoadStage::ready, std::move(snapshot));
            } catch (const LibrarySourceChoiceRequired& choice) {
                publish(*request, LibraryLoadStage::failed, {}, {}, choice.what(), {}, {}, choice.choices);
            } catch (const DatabaseError& error) {
                publish(*request, error.code() == DatabaseErrorCode::cancelled ? LibraryLoadStage::cancelled : LibraryLoadStage::failed, {}, error.code(), error.what());
            } catch (const std::exception& error) {
                publish(*request, LibraryLoadStage::failed, {}, {}, error.what());
            }
        }
    }
};
LibraryReader::LibraryReader() : impl_(std::make_unique<Impl>()) {}
LibraryReader::~LibraryReader() = default;
std::uint64_t LibraryReader::open(std::filesystem::path path, LibraryLimits limits) {
    return open_projected(std::move(path), {}, limits);
}
std::uint64_t LibraryReader::open_projected(std::filesystem::path path, LibraryLoader loader, LibraryLimits limits) {
    std::lock_guard lock(impl_->mutex);
    if (impl_->latest == std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("Library request ticket overflow");
    const auto ticket = ++impl_->latest; impl_->active.request_stop(); impl_->cancelled = false;
    impl_->latest_path = path;
    impl_->pending = Impl::Request{ticket, std::move(path), limits, {}, {}, false, std::move(loader)};
    impl_->notice = LibraryLoadNotice{ticket, LibraryLoadStage::queued, impl_->pending->path, {}, {}, {}, {}, {}};
    impl_->condition.notify_all(); return ticket;
}
std::uint64_t LibraryReader::query(std::shared_ptr<const LibrarySnapshot> snapshot, LibraryQuery query) {
    if (!snapshot) throw std::invalid_argument("Desktop query needs a loaded snapshot");
    std::lock_guard lock(impl_->mutex);
    if (impl_->latest == std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("Library request ticket overflow");
    const auto ticket = ++impl_->latest; impl_->active.request_stop(); impl_->cancelled = false;
    impl_->latest_path = snapshot->source_path;
    impl_->pending = Impl::Request{ticket, snapshot->source_path, {}, std::move(snapshot), std::move(query), false};
    impl_->notice = LibraryLoadNotice{ticket, LibraryLoadStage::queued, impl_->pending->path, {}, {}, {}, {}, {}};
    impl_->condition.notify_all(); return ticket;
}
std::uint64_t LibraryReader::select(std::shared_ptr<const LibrarySnapshot> snapshot, LibraryFilter filter) {
    if (!snapshot) throw std::invalid_argument("Desktop selection needs a loaded snapshot");
    std::lock_guard lock(impl_->mutex);
    if (impl_->latest == std::numeric_limits<std::uint64_t>::max()) throw std::overflow_error("Library request ticket overflow");
    const auto ticket = ++impl_->latest; impl_->active.request_stop(); impl_->cancelled = false;
    impl_->latest_path = snapshot->source_path;
    LibraryQuery query; static_cast<LibraryFilter&>(query) = std::move(filter);
    impl_->pending = Impl::Request{ticket, snapshot->source_path, {}, std::move(snapshot), std::move(query), true};
    impl_->notice = LibraryLoadNotice{ticket, LibraryLoadStage::queued, impl_->pending->path, {}, {}, {}, {}, {}};
    impl_->condition.notify_all(); return ticket;
}
void LibraryReader::cancel() {
    std::lock_guard lock(impl_->mutex); impl_->active.request_stop(); impl_->pending.reset(); impl_->cancelled = true;
    if (impl_->latest) {
        impl_->notice = LibraryLoadNotice{impl_->latest, LibraryLoadStage::cancelled, impl_->latest_path, {}, DatabaseErrorCode::cancelled, {}, {}, {}};
    }
    impl_->condition.notify_all();
}
std::optional<LibraryLoadNotice> LibraryReader::take_notice() {
    std::lock_guard lock(impl_->mutex); auto notice = std::move(impl_->notice); impl_->notice.reset(); return notice;
}
std::optional<LibraryLoadNotice> LibraryReader::wait_notice(std::chrono::milliseconds timeout) {
    std::unique_lock lock(impl_->mutex);
    impl_->condition.wait_for(lock, timeout, [&] { return impl_->notice.has_value(); });
    auto notice = std::move(impl_->notice); impl_->notice.reset(); return notice;
}
} // namespace deintunes::desktop
