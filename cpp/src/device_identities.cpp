// SPDX-License-Identifier: MIT
#include "deintunes/ipod/device_identities.hpp"
#include "crypto_provider.hpp"
#ifndef _WIN32
#include <openssl/rand.h>
#endif
#include <limits>

namespace deintunes::ipod {
namespace {
void check(std::stop_token stop) { if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Identity allocation cancelled"); }
std::uint64_t secure_id() {
    std::uint64_t value = 0;
#ifdef _WIN32
    detail::crypto_check(BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&value), sizeof(value), BCRYPT_USE_SYSTEM_PREFERRED_RNG));
#else
    detail::crypto_check(RAND_bytes(reinterpret_cast<unsigned char*>(&value), sizeof(value)));
#endif
    return value;
}
}
DeviceIdentityAllocator::DeviceIdentityAllocator(const DatabaseContent& db, PersistentIdSource random, std::stop_token stop)
    : random_(random ? std::move(random) : PersistentIdSource(secure_id)), stop_(stop) {
    if (!inspect_database_references(db, {}, stop).references_consistent()) throw std::invalid_argument("Identity allocation needs consistent source references");
    const auto reserve = [&](std::uint64_t value) { if (value) persistent_.insert(value); };
    const auto value = [&](const RecordIndex& record, std::string_view name) {
        const auto field = db.field(record, name); return field ? std::get<std::uint64_t>(*field) : 0;
    };
    const auto record_id = [&](std::uint64_t id) { next_record_ = std::max(next_record_, id + 1); };
    reserve(db.index.database_id);
    if (db.index.header_length >= 44) reserve(detail::read_le<std::uint64_t>(db.bytes(), 36));
    for (const auto& row : db.tracks) {
        check(stop); record_id(value(row.chunk, "track_id")); record_id(value(row.chunk, "composer_id"));
        reserve(value(row.chunk, "db_track_id")); reserve(value(row.chunk, "db_track_id_2"));
    }
    for (const auto& row : db.albums) { check(stop); record_id(value(row.chunk, "album_id")); reserve(value(row.chunk, "sql_id")); }
    for (const auto& row : db.artists) { check(stop); record_id(value(row.chunk, "artist_id")); reserve(value(row.chunk, "sql_id")); }
    for (const auto& row : db.playlists) {
        check(stop); reserve(value(row.record.chunk, "playlist_id")); reserve(value(row.record.chunk, "playlist_id_2"));
        for (const auto& entry : row.entries) {
            check(stop); reserve(value(entry.record.chunk, "track_persistent_id")); reserve(value(entry.record.chunk, "mhip_persistent_id")); reserve(value(entry.record.chunk, "unk0x24_group_persistent_id"));
        }
    }
}
std::uint32_t DeviceIdentityAllocator::next_record_id() {
    check(stop_);
    if (next_record_ > std::numeric_limits<std::uint32_t>::max()) throw std::out_of_range("Device record ID space exhausted");
    return static_cast<std::uint32_t>(next_record_++);
}
std::uint64_t DeviceIdentityAllocator::next_persistent_id() {
    for (unsigned attempt = 0; attempt < 128; ++attempt) {
        check(stop_); const auto id = random_(); check(stop_);
        if (id && persistent_.insert(id).second) return id;
    }
    throw std::runtime_error("Persistent ID source repeatedly returned zero or collisions");
}
}
