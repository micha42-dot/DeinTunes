// SPDX-License-Identifier: MIT
#pragma once
#include "smart_selection.hpp"
#include "deintunes/ipod/database_rewrite.hpp"

namespace deintunes::desktop::qt {
// Read/author only. Activation is separately confirmed through commit_database_edit.
QJsonObject device_playlist_payload(const ipod::DatabaseContent&, std::uint64_t id);
struct DevicePlaylistDraft {
    ipod::DatabaseRecordRewrite database;
    std::vector<std::uint32_t> added, removed;
};
DevicePlaylistDraft edit_device_playlist(const ipod::DatabaseContent&, std::uint64_t id,
    const QJsonObject& payload, std::span<const std::uint64_t> regular_members,
    const ipod::DeviceTimeContext&, std::int64_t now_unix);
DevicePlaylistDraft copy_smart_playlist_to_device(const ipod::DatabaseContent&, std::uint64_t id,
    const QJsonObject& payload, const ipod::DeviceTimeContext&, std::int64_t now_unix);
}
