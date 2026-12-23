// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/ipod/media_transfer.hpp"
#include <QHash>
#include <QString>
#include <variant>

namespace deintunes::desktop::qt {

// Only retain references to the reviewed database. Build the lookup once per
// batch, even when thousands of files are being sent to the same device.
class TransferDuplicates {
    using Row = ipod::MediaRecord;
    const ipod::DatabaseContent& db_;
    QMultiHash<QString, const Row*> songs_, episodes_, urls_, guids_;

    static QString key(const QString& text) {
        return text.simplified().normalized(QString::NormalizationForm_C).toCaseFolded();
    }
    static QString text(const Row& row, unsigned type) {
        for (const auto& object : row.metadata)
            if (object.type == type && object.text) return QString::fromStdString(*object.text);
        return {};
    }
    std::uint64_t number(const Row& row, std::string_view field) const {
        const auto value = db_.field(row.chunk, field);
        return value && std::holds_alternative<std::uint64_t>(*value) ? std::get<std::uint64_t>(*value) : 0;
    }
    static QString show(const Row& row) {
        const auto name = text(row, 19);
        return name.isEmpty() ? text(row, 3) : name;
    }
public:
    struct Match {
        std::uint32_t id = 0;
        QString label;
    };
    explicit TransferDuplicates(const ipod::DatabaseContent& db, std::stop_token stop) : db_(db) {
        for (const auto& row : db.tracks) {
            if (stop.stop_requested()) throw std::runtime_error("Abgebrochen");
            const auto type = number(row, "media_type");
            if (type == 1) songs_.insert(key(text(row, 1)), &row);
            if (type != 4) continue;
            episodes_.insert(key(text(row, 1)), &row);
            if (const auto url = text(row, 15); !url.isEmpty()) urls_.insert(url, &row);
            if (const auto guid = text(row, 20); !guid.isEmpty()) guids_.insert(guid, &row);
        }
    }

    Match find(const ipod::NewMediaTrack& track) const {
        const bool podcast = track.kind == ipod::MediaKind::podcast;
        if (!podcast && track.kind != ipod::MediaKind::music) return {};
        const auto title = key(QString::fromStdString(track.title));
        const auto artist = key(QString::fromStdString(track.artist));
        const auto album = key(QString::fromStdString(track.album));
        const auto series = track.show_name.empty() ? album : key(QString::fromStdString(track.show_name));
        const auto guid = QString::fromStdString(track.episode_id);
        const auto url = QString::fromStdString(track.podcast_enclosure_url);
        const auto feed = QString::fromStdString(track.podcast_rss_url);
        auto candidates = (podcast ? episodes_ : songs_).values(title);
        if (podcast && !url.isEmpty()) candidates.append(urls_.values(url));
        if (podcast && !guid.isEmpty()) candidates.append(guids_.values(guid));
        const Row* best = nullptr;
        int best_score = 0;
        for (const auto* row : candidates) {
            const auto length = number(*row, "length");
            const bool similar = length && std::abs(static_cast<qint64>(length) - track.duration_ms) <= 1500;
            const bool same_size = number(*row, "size") == track.size_bytes;
            int score = 0;
            if (podcast) {
                const auto old_guid = text(*row, 20);
                const auto old_feed = text(*row, 16);
                const bool same_show = (!series.isEmpty() && series == key(show(*row))) ||
                                       (!feed.isEmpty() && feed == old_feed);
                if (!url.isEmpty() && url == text(*row, 15)) score = 30;
                else if (same_show && !guid.isEmpty() && guid == old_guid) score = 20;
                else if (title == key(text(*row, 1)) &&
                         (guid.isEmpty() || old_guid.isEmpty() || old_guid == guid) &&
                         (same_show || (series.isEmpty() && similar && same_size))) score = 10;
            } else {
                const auto old_artist = key(text(*row, 4));
                const auto old_album = key(text(*row, 3));
                if (!album.isEmpty() && !old_album.isEmpty() && album != old_album) continue;
                if (!artist.isEmpty() && !old_artist.isEmpty()) {
                    if (artist != old_artist) continue;
                    score = 20;
                } else if (similar && same_size) score = 10;
            }
            if (!score) continue;
            score += (similar ? 2 : 0) + (same_size ? 1 : 0);
            if (score > best_score) { best = row; best_score = score; }
        }
        if (!best) return {};
        auto label = text(*best, 1).simplified();
        const auto context = (podcast ? show(*best) : text(*best, 4)).simplified();
        if (!context.isEmpty()) label += QStringLiteral(" · ") + context;
        if (!podcast && !text(*best, 3).isEmpty()) label += QStringLiteral(" · ") + text(*best, 3);
        return {static_cast<std::uint32_t>(number(*best, "track_id")), label};
    }
};
} // namespace deintunes::desktop::qt
