// SPDX-License-Identifier: MIT
// Table models for the podcast catalogue of the open device.
#pragma once
#include "podcast_feed.hpp"
#include <QAbstractTableModel>
#include <QString>
#include <vector>

namespace deintunes::desktop::qt {

// Localized episode status; unknown values are shown verbatim.
QString podcast_status_label(const std::string& status, bool english);
// "yyyy-MM-dd" for a feed timestamp, empty when it carries none.
QString podcast_date_label(std::int64_t unix_seconds);
// "12:34" or "1:02:03" for a duration, empty when it carries none.
QString podcast_duration_label(std::uint32_t seconds);

class PodcastFeedModel final : public QAbstractTableModel {
public:
    explicit PodcastFeedModel(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    void replace(std::vector<PodcastFeed> feeds);
    void language(bool english);
    const PodcastFeed* feed(int row) const;
private:
    bool english_ = false;
    std::vector<PodcastFeed> feeds_;
};

class PodcastEpisodeModel final : public QAbstractTableModel {
public:
    explicit PodcastEpisodeModel(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    void replace(std::vector<PodcastEpisode> episodes);
    void language(bool english);
    const PodcastEpisode* episode(int row) const;
private:
    bool english_ = false;
    std::vector<PodcastEpisode> episodes_;
};

} // namespace deintunes::desktop::qt
