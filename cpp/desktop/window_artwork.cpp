// SPDX-License-Identifier: MIT
// Cover thumbnails of the device list: one parsed ArtworkDB per device file, a bounded
// icon cache and a worker that decodes the visible rows off the GUI thread.
//
// Split out of window.cpp (DESKTOP-PLAN.md §84): the block only needs members, Qt and
// the ipod artwork reader, so it does not have to live in the 8.800-line window unit.
#include "window.hpp"
#include "deintunes/ipod/artwork_preview.hpp"
#include "window_support.hpp"
#include <QIcon>
#include <QImage>
#include <QPixmap>
#include <filesystem>
#include <set>
#include <thread>
#include <utility>
#include <vector>

namespace deintunes::desktop::qt {

using detail::path;

QIcon Window::artworkIcon(const LibraryTrack& track) {
    // MBListView.py:634-649: the list paints a small thumbnail per row. The port decodes
    // the preview once per (device, image) and keeps a failed lookup empty - a PC row
    // without artwork simply has no icon.
    const auto root = deviceRoot();
    if (!root || !track.artwork_id) return {};
    const std::pair<std::string, std::uint32_t> key{root->string(), *track.artwork_id};
    if (const auto cached = artwork_cache_.find(key); cached != artwork_cache_.end())
        return cached->second;
    QIcon icon;
    try {
        // The catalog is parsed once per device file; the preview then only reads the
        // one .ithmb shard of this image.
        if (const auto catalog = artworkCatalog()) {
            if (const auto preview = ipod::read_artwork_preview(*root, *catalog, *track.artwork_id)) {
                const auto stride = static_cast<std::size_t>(preview->width) * 3;
                if (preview->width && preview->height &&
                    preview->rgb.size() == stride * preview->height) {
                    const QImage image(preview->rgb.data(), static_cast<int>(preview->width),
                                       static_cast<int>(preview->height), static_cast<int>(stride),
                                       QImage::Format_RGB888);
                    icon = QIcon(QPixmap::fromImage(image));
                }
            }
        }
    } catch (const std::exception&) {
        // A broken ArtworkDB only leaves the cell empty.
    }
    rememberArtwork(key, icon);
    return icon;
}

std::shared_ptr<const ipod::ArtworkCatalog> Window::artworkCatalog() {
    const auto root = deviceRoot();
    if (!root) return {};
    // The key is the file identity: a device that was re-synced rewrote ArtworkDB, so
    // the parsed catalog and its thumbnails are dropped instead of showing old covers.
    const auto database = *root / "iPod_Control" / "Artwork" / "ArtworkDB";
    std::error_code ignored;
    const auto modified = std::filesystem::last_write_time(database, ignored);
    const auto written = ignored ? 0 : static_cast<qint64>(modified.time_since_epoch().count());
    const auto size = std::filesystem::file_size(database, ignored);
    const auto bytes = ignored ? qint64{0} : static_cast<qint64>(size);
    const auto key = path(*root) + QLatin1Char('\n') + QString::number(written) +
                     QLatin1Char('\n') + QString::number(bytes);
    if (artwork_catalog_ && artwork_catalog_key_ == key) return artwork_catalog_;
    artwork_catalog_key_ = key;
    artwork_catalog_.reset();
    artwork_cache_.clear();
    auto catalog = ipod::read_artwork_catalog(*root);
    if (!catalog) return {};
    artwork_catalog_ = std::make_shared<const ipod::ArtworkCatalog>(std::move(*catalog));
    return artwork_catalog_;
}

void Window::rememberArtwork(const std::pair<std::string, std::uint32_t>& key, const QIcon& icon) {
    // A device with thousands of covers must not keep every bitmap in memory; the
    // prefetch refills whatever the list shows.
    constexpr std::size_t limit = 600;
    if (artwork_cache_.size() >= limit) artwork_cache_.clear();
    artwork_cache_.insert_or_assign(key, icon);
}

void Window::requestArtworkPrefetch() {
    if (!deviceRoot() || !snapshot_ || snapshot_->host_index) return;
    if (artwork_thread_.joinable()) return; // one run at a time
    const auto root = deviceRoot();
    const auto root_key = root->string();
    std::vector<std::uint32_t> ids;
    std::set<std::uint32_t> seen;
    for (int row = 0; row < tracks_->rowCount() && ids.size() < 256; ++row) {
        const auto* track = tracks_->track(row);
        if (!track || !track->artwork_id) continue;
        if (artwork_cache_.count({root_key, *track->artwork_id})) continue;
        if (!seen.insert(*track->artwork_id).second) continue;
        ids.push_back(*track->artwork_id);
    }
    if (ids.empty()) return;
    artwork_done_ = std::make_shared<std::atomic<bool>>(false);
    artwork_prefetch_ = std::make_shared<ArtworkPrefetch>();
    auto done = artwork_done_;
    auto result = artwork_prefetch_;
    auto* mutex = &artwork_mutex_;
    const auto device_path = *root;
    // The worker reads and decodes only: QPixmap and QIcon stay on the GUI thread.
    artwork_thread_ = std::thread([done, result, mutex, device_path, ids = std::move(ids)] {
        ArtworkPrefetch local;
        try {
            if (const auto catalog = ipod::read_artwork_catalog(device_path)) {
                for (const auto id : ids) {
                    const auto preview = ipod::read_artwork_preview(device_path, *catalog, id);
                    if (!preview || preview->width == 0 || preview->height == 0) continue;
                    const auto stride = static_cast<std::size_t>(preview->width) * 3;
                    if (preview->rgb.size() != stride * preview->height) continue;
                    const QImage image(preview->rgb.data(), static_cast<int>(preview->width),
                                       static_cast<int>(preview->height), static_cast<int>(stride),
                                       QImage::Format_RGB888);
                    // copy() detaches the pixels from the worker's buffer.
                    local.images.emplace(id, image.copy());
                }
            }
            local.ok = true;
        } catch (const std::exception&) {
            local.ok = false;
        }
        {
            std::lock_guard lock(*mutex);
            *result = std::move(local);
        }
        *done = true;
    });
    artwork_poll_.start();
}

void Window::pollArtworkPrefetch() {
    if (!artwork_done_ || !artwork_done_->load()) return;
    artwork_poll_.stop();
    if (artwork_thread_.joinable()) artwork_thread_.join();
    ArtworkPrefetch fetched;
    {
        std::lock_guard lock(artwork_mutex_);
        fetched = *artwork_prefetch_;
    }
    artwork_done_.reset();
    artwork_prefetch_.reset();
    if (!fetched.ok || fetched.images.empty()) return;
    const auto root = deviceRoot();
    const auto root_key = root ? root->string() : std::string{};
    for (const auto& [id, image] : fetched.images)
        rememberArtwork({root_key, id}, QIcon(QPixmap::fromImage(image)));
    // The rows on screen repaint with the thumbnails the worker decoded.
    if (tracks_->rowCount() > 0 && tracks_->columnCount() > 0)
        emit tracks_->dataChanged(
            tracks_->index(0, 0),
            tracks_->index(tracks_->rowCount() - 1, tracks_->columnCount() - 1),
            {Qt::DecorationRole});
}

} // namespace deintunes::desktop::qt
