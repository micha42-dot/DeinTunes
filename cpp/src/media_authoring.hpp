// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/ipod/media_addition.hpp"

namespace deintunes::ipod::detail {
// Shared implementation of the new-media batch builder. The public entry
// points differ only in whether the dataset-5 browsing categories are
// finalized; the retained MP3 entry point keeps its historical byte-identical
// output and therefore never finalizes them.
MediaBatchAdditionDraft build_media_batch(const DatabaseContent& source, std::span<const NewMediaTrack> inputs,
    const MediaAdditionOptions& options, bool finalize_categories);
} // namespace deintunes::ipod::detail
