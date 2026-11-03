// SPDX-License-Identifier: MIT
#pragma once
#include "database.hpp"
#include <array>
#include <stop_token>

namespace deintunes::ipod {
using Hash72Digest = std::array<std::uint8_t, 20>;
using Hash72Signature = std::array<std::uint8_t, 46>;
struct Hash72Info {
    Hash72Info(std::array<std::uint8_t, 20> device_uuid, std::array<std::uint8_t, 12> random,
               std::array<std::uint8_t, 16> initialization_vector)
        : uuid(device_uuid), random_part(random), iv(initialization_vector) {}
    std::array<std::uint8_t, 20> uuid;
    std::array<std::uint8_t, 12> random_part;
    std::array<std::uint8_t, 16> iv;
    std::vector<std::uint8_t> trailing_bytes;
};
// Strict HASHv0 parsing, unknown trailing bytes preserved. No device/file I/O.
Hash72Info read_hash72_info(std::span<const std::uint8_t> source);
std::vector<std::uint8_t> write_hash72_info(const Hash72Info& info);
// Historical SHA1 normalization excludes db_id, HASH58 and HASH72, but retains
// unk_0x32. Digest uses the raw scheme; signature normalizes it to scheme 2.
Hash72Digest hash72_database_digest(std::span<const std::uint8_t> database, std::stop_token stop = {});
Hash72Signature hash72_signature(std::span<const std::uint8_t> database, const Hash72Info& info, std::stop_token stop = {});
void sign_hash72(std::vector<std::uint8_t>& database, const Hash72Info& info, std::stop_token stop = {});
bool verify_hash72(std::span<const std::uint8_t> database, const Hash72Info& info, std::stop_token stop = {});
// Recover material from a supplied reference and validate BOTH ciphertext blocks.
// The UUID is supplied by the caller from its actual device identity. Extraction
// is format consistency only, not proof of device identity/authenticity.
std::optional<Hash72Info> extract_hash72_info(std::span<const std::uint8_t> database,
                                           std::array<std::uint8_t, 20> device_uuid, std::stop_token stop = {});
} // namespace deintunes::ipod
