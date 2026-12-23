// SPDX-License-Identifier: MIT
// Podcast discovery. Reference: podcasts/itunes_search.py (search_podcasts) and
// gui/widgets/podcastSearchDialog.py.
#pragma once
#include <QImage>
#include <QString>
#include <functional>
#include <vector>

class QNetworkAccessManager;
class QUrl;

namespace deintunes::desktop::qt {

// One hit of the iTunes search service (models.py:257-282 SearchResult).
struct PodcastSearchHit {
    QString title, author, feed_url, artwork_url, thumbnail_url;
};

// Asks the public iTunes search API for podcasts matching `term`
// (itunes_search.py:19, :24-80: media/entity "podcast", limit at most 200, entries
// without a feed URL are skipped). Throws std::runtime_error on transport errors or
// unreadable JSON, so the dialog can say what happened.
std::vector<PodcastSearchHit> search_podcasts(const QString& term, int limit = 25);

// Requests a small preview without touching the subscription's artwork cache.
// The callback receives an empty image on failure. Destroying the manager
// cancels pending requests and their callbacks.
void request_podcast_search_cover(QNetworkAccessManager& manager, const QUrl& url,
                                  int edge, std::function<void(QImage)> finished);

} // namespace deintunes::desktop::qt
