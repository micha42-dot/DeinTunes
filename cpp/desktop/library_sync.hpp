// SPDX-License-Identifier: MIT
// The data side of the library sync preview: the PC files of the configured
// folders with the tags the matcher compares, the device rows of the open
// database, and the assembled review. Reference: application/sync_policy.py
// (folders, mode, device key), sync/existing_track_matcher.py (which fields the
// match uses) and infrastructure/media_folders.py (the stored folders). Nothing
// here writes to a device.
#pragma once
#include "sync_policy.hpp"
#include "sync_review.hpp"
#include "deintunes/ipod/metadata.hpp"
#include <QStringList>
#include <functional>
#include <optional>
#include <stop_token>
#include <vector>

namespace deintunes::desktop::qt {

// The tag fields of one PC file that the matcher reads. A reader returns
// std::nullopt for a file whose tags cannot be read.
struct PcTagFacts {
    QString title, artist, album, genre;
    int year = 0, trackNumber = 0, discNumber = 0;
    qint64 durationMs = 0;
    std::uint32_t mediaType = 1; // iTunesDB audio by default
};
using PcTagReader = std::function<std::optional<PcTagFacts>(const QString& file)>;

// The production reader: read_media_tags() of the core. Size comes from the real
// file, the duration stays 0 so a preview never probes every file (the matcher
// then simply does not score the length).
std::optional<PcTagFacts> read_media_tags_facts(const QString& file);

// One PcTrackFacts per readable file, in input order. Files whose tags cannot be
// read are listed in `unreadable` instead of disappearing silently.
std::vector<PcTrackFacts> read_pc_track_facts(const QStringList& files, QStringList& unreadable,
                                              const PcTagReader& reader = {},
                                              std::stop_token stop = {});

// Every track row of the database with the fields the review compares. The
// location is kept as stored (":iPod_Control:Music:F00:name.mp3").
std::vector<DeviceTrackFacts> read_device_library_tracks(const ipod::DatabaseContent& database);

// The device key of a mounted iPod: FireWire GUID, serial number or the mount
// point as the volume fallback (sync_policy.py:30-39).
QString device_policy_key(const std::filesystem::path& device_root, QString& error);

// Host-side policy file beside settings.json.
QString sync_policy_database_path(const QString& settings_directory);

struct LibrarySyncRequest {
    DeviceSyncPolicy policy;
    QString devicePath, deviceKey;
    std::optional<std::uint32_t> generation;
    int minimumScore = kDefaultMatchScore;
    PcTagReader reader; // empty means read_media_tags_facts
};

struct LibrarySyncOutcome {
    SyncReview review;
    QString error;        // empty when the preview was built
    QStringList unreadable; // files whose tags could not be read
    std::size_t files = 0, deviceRows = 0;
    bool ok() const noexcept { return error.isEmpty(); }
};

// Scans the policy folders, reads the tags, compares against the device rows and
// binds the review to the device. `session` supplies the additions of a "session"
// policy; the caller records the baseline (SessionInventory::observe) before.
LibrarySyncOutcome build_library_sync(const LibrarySyncRequest& request,
                                      const ipod::DatabaseContent& database,
                                      const SessionInventory& session,
                                      std::stop_token stop = {});

} // namespace deintunes::desktop::qt
