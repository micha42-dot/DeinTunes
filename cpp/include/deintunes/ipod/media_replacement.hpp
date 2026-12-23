// SPDX-License-Identifier: MIT
#pragma once
#include "media_addition.hpp"
#include <map>

namespace deintunes::ipod {
struct MediaReplacementDraft {
    std::shared_ptr<const DatabaseContent> database;
    std::vector<std::string> previous_locations;
};

// Redirect approved tracks to newly staged audio. Keep their identifiers,
// library metadata, artwork, counters and playlist membership. Old payloads
// may be retired by commit_transfer only after the database swap succeeds.
MediaReplacementDraft prepare_media_replacements(const DatabaseContent& source,
    const std::map<std::uint32_t, NewMediaTrack>& replacements, const MediaAdditionOptions& options);
} // namespace deintunes::ipod
