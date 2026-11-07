// SPDX-License-Identifier: MIT
// AES-128 in ECB mode without padding.
//
// The only caller is the binary iTunes library reader: an .itl file keeps its
// body AES-ECB encrypted with a fixed key (subscription_import.py:126). The
// device signature code cannot be reused for it - crypto_provider.hpp's
// device_aes_cbc() accepts at most two 16-byte blocks and uses CBC.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace deintunes::ipod {

// One operation over whole 16-byte blocks: `bytes` must be non-empty and a
// multiple of 16, the result keeps that length. Block mode without padding, so
// a truncated tail has to be handled by the caller (the ITL reader decrypts
// only the leading, complete blocks of the body).
std::vector<std::uint8_t> aes128_ecb(std::span<const std::uint8_t> bytes,
                                     const std::array<std::uint8_t, 16>& key, bool encrypt);

} // namespace deintunes::ipod
