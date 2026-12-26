// SPDX-License-Identifier: MIT
#include "sync_review.hpp"
#include "storage_report.hpp"
#include <QFileInfo>
#include <QRegularExpression>
#include <algorithm>

namespace deintunes::desktop::qt {
namespace {

QString text(const char* german, const char* english, bool english_text) {
    return QString::fromUtf8(english_text ? english : german);
}

// existing_track_matcher.py:250-251 — drop every non-word character, fold case.
QString normalized_text(const QString& value) {
    static const QRegularExpression pattern(QStringLiteral("[^\\w]+"),
                                            QRegularExpression::UseUnicodePropertiesOption);
    QString cleaned = value;
    cleaned.remove(pattern);
    return cleaned.toCaseFolded();
}

QString file_name(const QString& path) {
    return path.isEmpty() ? QString{} : QFileInfo(path).fileName();
}

// The database stores locations as ":iPod_Control:Music:F00:name.mp3" (or as a
// plain path); QFileInfo cannot split those on Windows, so the last segment is
// taken by hand — what existing_track_matcher.py gets from its path resolver.
QString location_file_name(const QString& location) {
    auto text = location.trimmed();
    const auto colon = text.lastIndexOf(QLatin1Char(':'));
    if (colon >= 0 && colon + 1 < text.size()) text = text.mid(colon + 1);
    const auto slash = text.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0) text = text.mid(slash + 1);
    const auto backslash = text.lastIndexOf(QLatin1Char('\\'));
    if (backslash >= 0) text = text.mid(backslash + 1);
    return text.trimmed();
}

// display_label of the reference: "Artist — Title", the title alone, or the file.
QString display_label(const QString& artist, const QString& title, const QString& path) {
    const auto clean_title = title.trimmed();
    const auto clean_artist = artist.trimmed();
    if (!clean_title.isEmpty() && !clean_artist.isEmpty())
        return clean_artist + QStringLiteral(" — ") + clean_title;
    if (!clean_title.isEmpty()) return clean_title;
    const auto name = file_name(path);
    return name.isEmpty() ? QStringLiteral("(?)") : name;
}

QString size_text(quint64 bytes) { return format_storage_size(bytes); }

struct ActionText {
    SyncAction action;
    const char* german_summary;
    const char* english_summary;
    const char* german_line;
    const char* english_line;
    bool with_size;
};

// The rows and lists of gui/syncSummary.py:6-22 and gui/syncConfirmation.py:42-47
// in the reference's order.
const ActionText k_action_text[] = {
    {SyncAction::add, "Titel hinzufügen", "Add titles", "Hinzufügen", "Add", true},
    {SyncAction::remove, "Titel löschen", "Delete titles", "Löschen", "Delete", true},
    {SyncAction::update_file, "Audiodateien ersetzen", "Replace audio files", "Datei ersetzen",
     "Replace file", true},
    {SyncAction::update_metadata, "Metadaten ändern", "Change metadata", "Metadaten ändern",
     "Change metadata", false},
    {SyncAction::update_artwork, "Cover ändern", "Change artwork", "Cover ändern",
     "Change artwork", false},
    {SyncAction::sync_playcount, "Hörstände aktualisieren", "Update play counts",
     "Hörstand aktualisieren", "Update play count", false},
    {SyncAction::sync_rating, "Bewertungen aktualisieren", "Update ratings",
     "Bewertung aktualisieren", "Update rating", false},
};

const ActionText* action_text(SyncAction action) {
    for (const auto& entry : k_action_text)
        if (entry.action == action) return &entry;
    return nullptr;
}

} // namespace

QString sync_action_name(SyncAction action) {
    switch (action) {
    case SyncAction::add: return QStringLiteral("ADD_TO_IPOD");
    case SyncAction::remove: return QStringLiteral("REMOVE_FROM_IPOD");
    case SyncAction::update_file: return QStringLiteral("UPDATE_FILE");
    case SyncAction::update_metadata: return QStringLiteral("UPDATE_METADATA");
    case SyncAction::update_artwork: return QStringLiteral("UPDATE_ARTWORK");
    case SyncAction::sync_playcount: return QStringLiteral("SYNC_PLAYCOUNT");
    case SyncAction::sync_rating: return QStringLiteral("SYNC_RATING");
    case SyncAction::no_action: break;
    }
    return QStringLiteral("NO_ACTION");
}

QStringList review_media_types() {
    // sync_review_model.py:27-35.
    return {QStringLiteral("music"), QStringLiteral("podcast"), QStringLiteral("audiobook"),
            QStringLiteral("video"), QStringLiteral("music_video"), QStringLiteral("tv_show"),
            QStringLiteral("other")};
}

QString classify_media_type(std::uint32_t media_type) {
    // sync_review_model.py:99-114 with the MEDIA_TYPE_* bits of the reference.
    constexpr std::uint32_t kAudio = 1, kPodcast = 4, kAudiobook = 8, kMusicVideo = 32,
                           kTvShow = 64, kVideo = 256, kAudioVideo = 1024;
    if (media_type & kPodcast) return QStringLiteral("podcast");
    if (media_type & kAudiobook) return QStringLiteral("audiobook");
    if (media_type & kTvShow) return QStringLiteral("tv_show");
    if (media_type & kMusicVideo) return QStringLiteral("music_video");
    if (media_type & kVideo) return QStringLiteral("video");
    if (media_type == kAudioVideo || (media_type & kAudio)) return QStringLiteral("music");
    return QStringLiteral("music");
}

QString media_type_label(const QString& media, bool english) {
    if (media == QLatin1String("music")) return text("Titel", "Titles", english);
    if (media == QLatin1String("podcast")) return text("Podcasts", "Podcasts", english);
    if (media == QLatin1String("audiobook")) return text("Hörbücher", "Audiobooks", english);
    if (media == QLatin1String("video")) return text("Videos", "Videos", english);
    if (media == QLatin1String("music_video")) return text("Musikvideos", "Music videos", english);
    if (media == QLatin1String("tv_show")) return text("Serien", "TV shows", english);
    return text("Sonstiges", "Other", english);
}

std::size_t SyncReview::count(SyncAction action) const {
    std::size_t total = 0;
    for (const auto& item : items)
        if (item.action == action) ++total;
    return total;
}

std::size_t SyncReview::countMedia(const QString& media) const {
    std::size_t total = 0;
    for (const auto& item : items)
        if (item.media == media) ++total;
    return total;
}

quint64 SyncReview::bytes(SyncAction action) const {
    quint64 total = 0;
    for (const auto& item : items)
        if (item.action == action) total += item.bytes;
    return total;
}

bool SyncReview::hasDestructive() const {
    // syncConfirmation.py:10-17 — only rows that delete or replace real data.
    return count(SyncAction::remove) > 0 || count(SyncAction::update_file) > 0;
}

int score_pc_to_ipod_track(const PcTrackFacts& pc, const DeviceTrackFacts& device) {
    // existing_track_matcher.py:27-83.
    int score = 0;
    const auto album = normalized_text(pc.album);
    if (!album.isEmpty() && album == normalized_text(device.album)) score += 40;
    const auto title = normalized_text(pc.title);
    if (!title.isEmpty() && title == normalized_text(device.title)) score += 30;
    const auto artist = normalized_text(pc.artist);
    if (!artist.isEmpty() && artist == normalized_text(device.artist)) score += 25;
    if (pc.trackNumber > 0 && device.trackNumber > 0 && pc.trackNumber == device.trackNumber)
        score += 15;
    if (pc.discNumber > 0 && device.discNumber > 0 && pc.discNumber == device.discNumber)
        score += 8;
    if (pc.year > 0 && device.year > 0 && pc.year == device.year) score += 4;
    if (pc.durationMs > 0 && device.durationMs > 0) {
        const auto delta = std::abs(pc.durationMs - device.durationMs);
        if (delta <= 1500) score += 12;
        else if (delta <= 5000) score += 7;
        else if (delta <= 12000) score += 3;
    }
    return score;
}
SyncReview build_library_review(std::vector<PcTrackFacts> pc, std::vector<DeviceTrackFacts> device,
                                SyncMode mode, int minimumScore) {
    SyncReview review;
    review.pcTracks = pc.size();
    review.deviceTracks = device.size();
    // sync_policy.py:169 — a manual policy plans nothing at all.
    if (mode == SyncMode::manual) return review;
    std::vector<char> used(device.size(), 0);
    std::vector<SyncReviewItem> adds, removals, file_updates, metadata_updates;
    for (const auto& track : pc) {
        int best = -1;
        int best_score = 0;
        const auto name = file_name(track.path).toCaseFolded();
        for (std::size_t index = 0; index < device.size(); ++index) {
            // A file update removes the matched device row. Even a perfect
            // filename match must never replace a different kind of media.
            if (used[index] || device[index].mediaType != track.mediaType) continue;
            auto score = score_pc_to_ipod_track(track, device[index]);
            // existing_track_matcher.py:214 — the same file name on the device wins.
            if (!name.isEmpty() &&
                name == location_file_name(device[index].location).toCaseFolded())
                score = std::max(score, 1000);
            if (score <= best_score) continue;
            best_score = score;
            best = static_cast<int>(index);
        }
        if (best < 0 || best_score < minimumScore) {
            SyncReviewItem item;
            item.action = SyncAction::add;
            item.media = classify_media_type(track.mediaType);
            item.label = display_label(track.artist, track.title, track.path);
            item.detail = file_name(track.path);
            item.bytes = track.bytes;
            item.sourcePath = track.path;
            adds.push_back(std::move(item));
            continue;
        }
        used[static_cast<std::size_t>(best)] = 1;
        ++review.matched;
        const auto& row = device[static_cast<std::size_t>(best)];
        // The reference compares fingerprints; the port compares the metadata it
        // can read plus the file size. The field labels are the reference's own
        // (_METADATA_FIELD_LABELS of sync_review_model.py:178-185).
        QStringList changes;
        const auto field = [&changes](const char* label, const QString& before,
                                      const QString& after) {
            if (before.trimmed() == after.trimmed()) return;
            changes << QStringLiteral("%1: \"%2\" → \"%3\"")
                           .arg(QString::fromLatin1(label), before, after);
        };
        field("Title", row.title, track.title);
        field("Artist", row.artist, track.artist);
        field("Album", row.album, track.album);
        field("Genre", row.genre, track.genre);
        if (!changes.isEmpty()) {
            SyncReviewItem item;
            item.action = SyncAction::update_metadata;
            item.media = classify_media_type(track.mediaType);
            item.label = display_label(track.artist, track.title, track.path);
            item.detail = changes.join(QStringLiteral("; "));
            item.bytes = row.bytes;
            item.trackId = row.trackId;
            item.sourcePath = track.path;
            metadata_updates.push_back(std::move(item));
        }
        if (track.bytes != row.bytes) {
            SyncReviewItem item;
            item.action = SyncAction::update_file;
            item.media = classify_media_type(track.mediaType);
            item.label = display_label(track.artist, track.title, track.path);
            item.detail = size_text(row.bytes) + QStringLiteral(" → ") + size_text(track.bytes);
            item.bytes = track.bytes;
            item.trackId = row.trackId;
            item.sourcePath = track.path;
            file_updates.push_back(std::move(item));
        }
    }
    // sync_policy.py:169-173 — only the mirror may take rows away, and only
    // music rows: podcasts and audiobooks follow their own rules.
    if (mode == SyncMode::mirror) {
        for (std::size_t index = 0; index < device.size(); ++index) {
            if (used[index] || device[index].mediaType != 1) continue;
            const auto& row = device[index];
            SyncReviewItem item;
            item.action = SyncAction::remove;
            item.media = classify_media_type(row.mediaType);
            item.label = display_label(row.artist, row.title, row.location);
            item.detail = location_file_name(row.location);
            item.bytes = row.bytes;
            item.trackId = row.trackId;
            removals.push_back(std::move(item));
        }
    }
    // The summary order of gui/syncSummary.py:8-17.
    review.items.reserve(adds.size() + removals.size() + file_updates.size() +
                         metadata_updates.size());
    for (auto* group : {&adds, &removals, &file_updates, &metadata_updates})
        for (auto& item : *group) review.items.push_back(std::move(item));
    return review;
}

SyncReview scope_review(SyncReview review, SyncMode mode, const QSet<QString>& newKeys) {
    // sync_policy.py:157-175.
    if (mode == SyncMode::manual) {
        review.items.clear();
        return review;
    }
    if (mode != SyncMode::session) return review;
    std::vector<SyncReviewItem> kept;
    for (auto& item : review.items) {
        if (item.action != SyncAction::add) continue;
        if (!newKeys.contains(folder_key(item.sourcePath))) continue;
        kept.push_back(std::move(item));
    }
    review.items = std::move(kept);
    return review;
}

void bind_review(SyncReview& review, const QString& devicePath, const QString& deviceKey,
                 std::optional<std::uint32_t> generation) {
    // sync_policy.py:189-195.
    review.devicePath = devicePath;
    review.deviceKey = deviceKey;
    review.databaseGeneration = generation;
}

bool validate_review_target(const SyncReview& review, const QString& devicePath,
                            const QString& deviceKey, std::optional<std::uint32_t> generation,
                            QString& error) {
    error.clear();
    // sync_policy.py:198-204 — a preview belongs to one device and one database.
    const auto same_path = [](const QString& left, const QString& right) {
        if (left.isEmpty() || right.isEmpty()) return true;
        return folder_key(left) == folder_key(right);
    };
    if (!same_path(review.devicePath, devicePath)) {
        error = QStringLiteral(
            "Der Ziel-iPod wurde gewechselt. Bitte eine neue Sync-Vorschau erstellen.");
        return false;
    }
    if (!review.deviceKey.isEmpty() && review.deviceKey != deviceKey) {
        error = QStringLiteral(
            "Die Gerätekennung hat sich geändert. Bitte eine neue Sync-Vorschau erstellen.");
        return false;
    }
    if (review.databaseGeneration && generation && *review.databaseGeneration != *generation) {
        error = QStringLiteral(
            "Die iPod-Datenbank hat sich seit der Vorschau geändert. Bitte erneut vergleichen.");
        return false;
    }
    return true;
}

QString review_summary(const SyncReview& review, bool english) {
    // gui/syncSummary.py:6-48.
    QStringList rows;
    for (const auto& entry : k_action_text) {
        const auto total = review.count(entry.action);
        if (total == 0) continue;
        auto row = text(entry.german_summary, entry.english_summary, english) +
                   QStringLiteral(": ") + QString::number(static_cast<qulonglong>(total));
        if (entry.with_size)
            row += QStringLiteral(" (") + size_text(review.bytes(entry.action)) + QLatin1Char(')');
        rows << row;
    }
    if (rows.isEmpty())
        return text("Alles ist synchronisiert.", "Everything is synchronised.", english);
    const auto header =
        QString(text("Sync-Vorschau: %1 zugeordnet, %2 auf dem PC, %3 auf dem iPod",
                     "Sync preview: %1 matched, %2 on the PC, %3 on the iPod", english))
            .arg(static_cast<qulonglong>(review.matched))
            .arg(static_cast<qulonglong>(review.pcTracks))
            .arg(static_cast<qulonglong>(review.deviceTracks));
    return header + QLatin1Char('\n') + rows.join(QLatin1Char('\n'));
}

QStringList review_destructive_actions(const SyncReview& review, bool english) {
    // gui/syncConfirmation.py:10-17 — only what destroys existing content.
    QStringList rows;
    for (const auto action : {SyncAction::remove, SyncAction::update_file}) {
        const auto total = review.count(action);
        if (total == 0) continue;
        const auto* entry = action_text(action);
        if (!entry) continue;
        rows << text(entry->german_summary, entry->english_summary, english) +
                    QStringLiteral(": ") + QString::number(static_cast<qulonglong>(total));
    }
    return rows;
}

QStringList review_lines(const SyncReview& review, bool english) {
    // The rows of gui/syncConfirmation.py:42-47 in the review list.
    QStringList lines;
    for (const auto& item : review.items) {
        const auto* entry = action_text(item.action);
        if (!entry) continue;
        auto line = text(entry->german_line, entry->english_line, english) +
                    QStringLiteral(": ") + item.label;
        if (entry->with_size && item.bytes > 0) line += QStringLiteral(" (") +
                                                      size_text(item.bytes) + QLatin1Char(')');
        if (!item.detail.isEmpty()) line += QStringLiteral(" — ") + item.detail;
        lines << line;
    }
    return lines;
}

QStringList review_media_groups(const SyncReview& review) {
    // sync_review_model.py:117-127.
    QStringList groups;
    for (const auto& media : review_media_types()) {
        const auto total = review.countMedia(media);
        if (total == 0) continue;
        groups << media + QStringLiteral(" (") + QString::number(static_cast<qulonglong>(total)) +
                      QLatin1Char(')');
    }
    return groups;
}

} // namespace deintunes::desktop::qt


