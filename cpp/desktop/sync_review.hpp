// SPDX-License-Identifier: MIT
// Read-only review of a library sync: which PC files are missing on the device,
// which device rows have no file on the PC and where metadata or the audio file
// differ. Reference: application/sync_review_model.py (actions, media buckets,
// counts), gui/syncSummary.py (the summary rows) and gui/syncConfirmation.py
// (the destructive actions), fed by the metadata matcher of
// sync/existing_track_matcher.py. Nothing here writes to a device.
#pragma once
#include "sync_policy.hpp"
#include <QSet>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <optional>
#include <vector>

namespace deintunes::desktop::qt {

// sync/contracts.py:SyncAction. The port's review never plans a rating or a play
// count write yet; the values exist so the summary matches the reference.
enum class SyncAction { add, remove, update_file, update_metadata, update_artwork,
                        sync_playcount, sync_rating, no_action };

// The reference's enum name, e.g. "ADD_TO_IPOD" (sync_review_model.py:51-58).
QString sync_action_name(SyncAction action);

// sync_review_model.py:27-35 — the fixed media order of the review list.
QStringList review_media_types();
// sync_review_model.py:79-114 — a device media_type becomes one bucket.
QString classify_media_type(std::uint32_t media_type);
// "music", "podcast", … translated for the review list.
QString media_type_label(const QString& media, bool english);

struct SyncReviewItem {
    SyncAction action = SyncAction::add;
    QString media = QStringLiteral("music");
    // display_label of the reference: "Artist — Title", or the file name when the
    // metadata has no title yet.
    QString label;
    // Reason of the decision: changed fields for metadata, sizes for a file
    // replacement, the file name for an addition.
    QString detail;
    quint64 bytes = 0;      // PC file size for additions, device size otherwise
    bool selected = true;   // the review lets the user drop single rows
    std::uint32_t trackId = 0; // device row of removals and updates
    QString sourcePath;        // PC file of additions and updates
};

// The review rows plus the counts syncSummary prints.
struct SyncReview {
    std::vector<SyncReviewItem> items;
    // sync_policy.py:189-204 — the review is bound to one device and one
    // database generation; anything else needs a new preview.
    QString devicePath, deviceKey, error;
    std::optional<std::uint32_t> databaseGeneration;
    std::size_t matched = 0, pcTracks = 0, deviceTracks = 0;
    std::size_t count(SyncAction action) const;
    std::size_t countMedia(const QString& media) const;
    quint64 bytes(SyncAction action) const;
    bool empty() const noexcept { return items.empty(); }
    // True when the plan deletes or replaces anything (syncConfirmation.py:10-26).
    bool hasDestructive() const;
};

// One PC file reduced to what the matcher compares.
struct PcTrackFacts {
    QString path, title, artist, album, genre;
    int year = 0, trackNumber = 0, discNumber = 0;
    qint64 durationMs = 0;
    quint64 bytes = 0;
    std::uint32_t mediaType = 1; // MEDIA_TYPE_AUDIO
};

// One device row of the iTunesDB.
struct DeviceTrackFacts {
    std::uint32_t trackId = 0;
    std::uint32_t mediaType = 1; // MEDIA_TYPE_AUDIO
    QString title, artist, album, genre, location;
    int year = 0, trackNumber = 0, discNumber = 0;
    qint64 durationMs = 0;
    quint64 bytes = 0;
};

// existing_track_matcher.py:22 — the reference's own fallback threshold.
inline constexpr int kDefaultMatchScore = 70;

// existing_track_matcher.py:27-83 — album 40, title 30, artist 25, track number
// 15, disc 8, year 4, length 12/7/3, bitrate and sample rate are not available
// per file here. A device row whose Location names the same file wins outright.
int score_pc_to_ipod_track(const PcTrackFacts& pc, const DeviceTrackFacts& device);

// The diff of one library review. `pc` is the folder inventory, `device` every
// row the open database holds. Additions come from unmatched PC files, removals
// from unmatched music rows (mirror only) and updates from matched pairs whose
// metadata or file size differ.
SyncReview build_library_review(std::vector<PcTrackFacts> pc, std::vector<DeviceTrackFacts> device,
                                SyncMode mode, int minimumScore = kDefaultMatchScore);

// sync_policy.py:157-175 (scope_music_plan) — "manual" plans nothing, "session"
// keeps only the additions among the files that appeared during this run.
SyncReview scope_review(SyncReview review, SyncMode mode, const QSet<QString>& newKeys);

// sync_policy.py:189-195 / :198-204.
void bind_review(SyncReview& review, const QString& devicePath, const QString& deviceKey,
                 std::optional<std::uint32_t> generation);
bool validate_review_target(const SyncReview& review, const QString& devicePath,
                            const QString& deviceKey, std::optional<std::uint32_t> generation,
                            QString& error);

// gui/syncSummary.py:6-48 — the counted rows, or "Alles ist synchronisiert."
QString review_summary(const SyncReview& review, bool english);
// gui/syncConfirmation.py:10-26 — only the labels that actually destroy data.
QStringList review_destructive_actions(const SyncReview& review, bool english);
// One line per item for the review list.
QStringList review_lines(const SyncReview& review, bool english);
// sync_review_model.py:117-127 — the items grouped in the reference's order.
QStringList review_media_groups(const SyncReview& review);

} // namespace deintunes::desktop::qt
