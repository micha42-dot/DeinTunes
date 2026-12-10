// SPDX-License-Identifier: MIT
#pragma once
#include "podcast_feed.hpp"
#include <QJsonObject>
#include <QStringList>
#include <filesystem>
#include <stop_token>

namespace deintunes::desktop::qt {
struct ItunesTrack {
    quint32 id = 0;
    QString path, episode_key;
    QJsonObject metadata;
    qint64 added = 0;
};
struct ItunesPlaylist {
    QString identity, title;
    std::vector<quint32> members;
};
struct ItunesLibrary {
    std::vector<ItunesTrack> tracks;
    std::vector<ItunesPlaylist> playlists;
    std::vector<PodcastFeed> feeds;
};
ItunesLibrary read_itunes_library(const std::filesystem::path& file);
std::string itunes_episode_key(const PodcastFeed& feed, const PodcastEpisode& episode);
struct ItunesImportResult {
    std::string configuration;
    size_t files = 0, music = 0, playlists = 0, feeds = 0, episodes = 0;
};
struct MissingItunesFile {
    QString path;
    qint64 size = 0;
    QStringList candidates;
};
std::vector<MissingItunesFile> find_itunes_files(const std::filesystem::path& directory,
                                                 const QString& music_folder, std::stop_token stop = {});
void relink_itunes_files(const std::filesystem::path& directory,
                         const std::vector<std::pair<MissingItunesFile, QString>>& choices);
ItunesImportResult import_itunes_library(const std::filesystem::path& file,
                                         const std::filesystem::path& library_directory,
                                         bool podcasts_only = false);
}
