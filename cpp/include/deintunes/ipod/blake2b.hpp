// SPDX-License-Identifier: MIT
// BLAKE2b with a caller-chosen digest length. Reference: RFC 7693 and Python's
// hashlib.blake2b(data, digest_size=N) that the retained sync uses for managed
// playlist identities (sync/sync_playlist_files.py:58-63).
//
// The digest length is part of the hash parameter block, so a 5-byte BLAKE2b
// digest is NOT a truncation of the 64-byte digest; Qt's fixed Blake2b_160/256/
// 384/512 variants and OpenSSL's EVP_blake2b512 cannot produce it. This unit is
// the self-contained implementation the port needs instead.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace deintunes::ipod {

// Full BLAKE2b digest of `input` in the requested length. Unkeyed, fanout 1,
// depth 1, no salt and no personalisation, exactly like the reference call.
// `digest_length` must be 1..64; anything else throws std::invalid_argument.
std::vector<std::uint8_t> blake2b(std::span<const std::uint8_t> input, std::size_t digest_length);

// The reference's managed-identity digest: BLAKE2b over the UTF-8 bytes of a
// stable path key, digest size 5, read big-endian as the low 40 bits of the id
// (sync_playlist_files.py:61-63).
std::uint64_t blake2b_40(std::span<const std::uint8_t> input);

} // namespace deintunes::ipod
