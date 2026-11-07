// SPDX-License-Identifier: MIT
// Podcast discovery. Reference: podcasts/itunes_search.py (search_podcasts) and
// gui/widgets/podcastSearchDialog.py.
#pragma once
#include <QString>
#include <vector>

namespace deintunes::desktop::qt {

// One hit of the iTunes search service (models.py:257-282 SearchResult).
struct PodcastSearchHit {
    QString title, author, feed_url, artwork_url;
};

// Asks the public iTunes search API for podcasts matching `term`
// (itunes_search.py:19, :24-80: media/entity "podcast", limit at most 200, entries
// without a feed URL are skipped). Throws std::runtime_error on transport errors or
// unreadable JSON, so the dialog can say what happened.
std::vector<PodcastSearchHit> search_podcasts(const QString& term, int limit = 25);

} // namespace deintunes::desktop::qt
