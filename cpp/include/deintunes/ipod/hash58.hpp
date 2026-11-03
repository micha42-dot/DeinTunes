// SPDX-License-Identifier: MIT
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace deintunes::ipod {
using Hash58Digest = std::array<std::uint8_t, 20>;
// Low-level HMAC over the supplied bytes, with no header normalization.
Hash58Digest compute_hash58(std::span<const std::uint8_t> firewire_id, std::span<const std::uint8_t> bytes);
// Compute the signature after normalizing the format's excluded fields.
Hash58Digest hash58_signature(std::span<const std::uint8_t> database, std::span<const std::uint8_t> firewire_id);
// Updates only the scheme and signature. Failure leaves the buffer unchanged.
void sign_hash58(std::vector<std::uint8_t>& database, std::span<const std::uint8_t> firewire_id);
// Signature verification does not validate the database hierarchy or device identity.
bool verify_hash58(std::span<const std::uint8_t> database, std::span<const std::uint8_t> firewire_id);
} // namespace deintunes::ipod
