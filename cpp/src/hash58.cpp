// SPDX-License-Identifier: MIT
#include "deintunes/ipod/hash58.hpp"
#include "binary.hpp"
#include "generated_hash58.hpp"
#include <algorithm>
#include <bit>
#include <limits>
#include <numeric>

namespace deintunes::ipod {
namespace {
using namespace detail;
// SHA-1 is required by the historical device format, not used as a general
// purpose security primitive. Process blocks without copying the database.
class Sha1 {
public:
    void update(Bytes bytes) {
        if (bytes.size() > std::numeric_limits<std::uint64_t>::max() / 8 - length_)
            throw std::length_error("SHA-1 input exceeds its bit length domain");
        length_ += bytes.size();
        if (used_) {
            const auto count = std::min(bytes.size(), block_.size() - used_);
            std::copy_n(bytes.begin(), count, block_.begin() + static_cast<std::ptrdiff_t>(used_));
            used_ += count; bytes = bytes.subspan(count);
            if (used_ == 64) { transform(block_); used_ = 0; }
        }
        while (bytes.size() >= 64) { transform(bytes.first(64)); bytes = bytes.subspan(64); }
        if (!bytes.empty()) {
            std::copy(bytes.begin(), bytes.end(), block_.begin()); used_ = bytes.size();
        }
    }
    Hash58Digest finish() {
        const auto bits = length_ * 8;
        block_[used_++] = 0x80;
        if (used_ > 56) {
            std::fill(block_.begin() + static_cast<std::ptrdiff_t>(used_), block_.end(), 0);
            transform(block_); used_ = 0;
        }
        std::fill(block_.begin() + static_cast<std::ptrdiff_t>(used_), block_.begin() + 56, 0);
        for (unsigned i = 0; i < 8; ++i) block_[56 + i] = static_cast<std::uint8_t>(bits >> (8 * (7 - i)));
        transform(block_);
        Hash58Digest result;
        for (std::size_t i = 0; i < result.size(); ++i)
            result[i] = static_cast<std::uint8_t>(state_[i / 4] >> (8 * (3 - i % 4)));
        return result;
    }
private:
    void transform(Bytes block) {
        std::array<std::uint32_t, 80> words{};
        for (std::size_t i = 0; i < 16; ++i)
            for (unsigned n = 0; n < 4; ++n) words[i] = (words[i] << 8) | block[i * 4 + n];
        for (std::size_t i = 16; i < 80; ++i)
            words[i] = std::rotl(words[i - 3] ^ words[i - 8] ^ words[i - 14] ^ words[i - 16], 1);
        auto a = state_[0], b = state_[1], c = state_[2], d = state_[3], e = state_[4];
        for (std::size_t i = 0; i < 80; ++i) {
            const auto f = i < 20 ? ((b & c) | (~b & d)) : i < 40 ? (b ^ c ^ d) : i < 60 ? ((b & c) | (b & d) | (c & d)) : (b ^ c ^ d);
            const std::uint32_t k = i < 20 ? 0x5a827999 : i < 40 ? 0x6ed9eba1 : i < 60 ? 0x8f1bbcdc : 0xca62c1d6;
            const auto next = std::rotl(a, 5) + f + e + k + words[i];
            e = d; d = c; c = std::rotl(b, 30); b = a; a = next;
        }
        state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d; state_[4] += e;
    }
    std::array<std::uint32_t, 5> state_{0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0xc3d2e1f0};
    std::array<std::uint8_t, 64> block_{};
    std::size_t used_ = 0;
    std::uint64_t length_ = 0;
};
std::array<std::uint8_t, 64> key_for(Bytes firewire) {
    if (firewire.size() < 8) throw std::invalid_argument("FireWire ID must contain at least 8 bytes");
    std::array<std::uint8_t, 16> derived;
    for (std::size_t i = 0; i < 4; ++i) {
        const unsigned a = firewire[i * 2], b = firewire[i * 2 + 1];
        const auto lcm = a == 0 || b == 0 ? 1U : std::lcm(a, b);
        const auto hi = (lcm >> 8) & 255, lo = lcm & 255;
        derived[i * 4] = hash58_table1[hi]; derived[i * 4 + 1] = hash58_table2[hi];
        derived[i * 4 + 2] = hash58_table1[lo]; derived[i * 4 + 3] = hash58_table2[lo];
    }
    Sha1 sha; sha.update(hash58_fixed); sha.update(derived);
    const auto digest = sha.finish();
    std::array<std::uint8_t, 64> result{};
    std::copy(digest.begin(), digest.end(), result.begin());
    return result;
}
class Hash58 {
public:
    explicit Hash58(Bytes firewire) : key_(key_for(firewire)) {
        auto pad = key_;
        for (auto& byte : pad) byte ^= 0x36;
        inner_.update(pad);
    }
    void update(Bytes bytes) { inner_.update(bytes); }
    Hash58Digest finish() {
        const auto inner = inner_.finish();
        for (auto& byte : key_) byte ^= 0x5c;
        Sha1 outer; outer.update(key_); outer.update(inner);
        return outer.finish();
    }
private:
    std::array<std::uint8_t, 64> key_;
    Sha1 inner_;
};
void require_header(Bytes database) {
    require_range(database, 0, hash58_offset_hash58 + 20, database.size());
    if (magic_at(database, 0) != "mhbd")
        throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "HASH58 requires an mhbd header");
}
}
Hash58Digest compute_hash58(std::span<const std::uint8_t> firewire_id, std::span<const std::uint8_t> bytes) {
    Hash58 hash(firewire_id); hash.update(bytes); return hash.finish();
}
Hash58Digest hash58_signature(std::span<const std::uint8_t> database, std::span<const std::uint8_t> firewire_id) {
    require_header(database);
    Hash58 hash(firewire_id);
    constexpr std::array<std::uint8_t, 20> zero{};
    constexpr std::array<std::uint8_t, 2> scheme{1, 0};
    hash.update(database.first(hash58_offset_db_id));
    hash.update(Bytes{zero}.first(8));
    hash.update(database.subspan(hash58_offset_db_id + 8, hash58_offset_hashing_scheme - hash58_offset_db_id - 8));
    hash.update(scheme); hash.update(zero);
    hash.update(database.subspan(hash58_offset_unk_0x32 + 20, hash58_offset_hash58 - hash58_offset_unk_0x32 - 20));
    hash.update(zero); hash.update(database.subspan(hash58_offset_hash58 + 20));
    return hash.finish();
}
void sign_hash58(std::vector<std::uint8_t>& database, std::span<const std::uint8_t> firewire_id) {
    const auto signature = hash58_signature(database, firewire_id);
    database[hash58_offset_hashing_scheme] = 1; database[hash58_offset_hashing_scheme + 1] = 0;
    std::copy(signature.begin(), signature.end(), database.begin() + hash58_offset_hash58);
}
bool verify_hash58(std::span<const std::uint8_t> database, std::span<const std::uint8_t> firewire_id) {
    const auto signature = hash58_signature(database, firewire_id);
    unsigned difference = (database[hash58_offset_hashing_scheme] ^ 1) | database[hash58_offset_hashing_scheme + 1];
    for (std::size_t i = 0; i < signature.size(); ++i) difference |= signature[i] ^ database[hash58_offset_hash58 + i];
    return difference == 0;
}
} // namespace deintunes::ipod
