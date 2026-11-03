// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/ipod/podcast_grouping.hpp"
namespace deintunes::ipod::detail {
struct PodcastEntryContext {
    std::uint32_t next;
    std::vector<std::uint32_t> reserved;
};
PodcastEntryContext podcast_entry_context(const DatabaseContent& database, std::stop_token stop);
void advance_podcast_entry_context(PodcastEntryContext& context, const PodcastPlaylistMaterialization& result);
}
