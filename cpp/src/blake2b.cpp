// SPDX-License-Identifier: MIT
#include "deintunes/ipod/blake2b.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>

namespace deintunes::ipod {
namespace {

constexpr std::uint64_t iv[8]{
    0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL,
    0xa54ff53a5f1d36f1ULL, 0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL,
    0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL};

// BLAKE2b message schedule: 12 rounds, sigma repeated twice.
constexpr std::uint8_t sigma[12][16]{
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3},
    {11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4},
    {7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8},
    {9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13},
    {2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9},
    {12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11},
    {13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10},
    {6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5},
    {10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0},
    {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15},
    {14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3}};

std::uint64_t load64(const std::uint8_t* bytes) {
    std::uint64_t value = 0;
    for (int index = 7; index >= 0; --index) value = (value << 8) | bytes[index];
    return value;
}

std::uint64_t rotate_right(std::uint64_t value, int count) {
    return (value >> count) | (value << (64 - count));
}

struct State {
    std::array<std::uint64_t, 8> h{};
    std::uint64_t t0 = 0, t1 = 0;
    std::array<std::uint8_t, 128> buffer{};
    std::size_t buffered = 0;
};

void compress(State& state, const std::uint8_t* block, bool last) {
    std::array<std::uint64_t, 16> m{};
    for (int index = 0; index < 16; ++index) m[index] = load64(block + index * 8);
    std::array<std::uint64_t, 16> v{};
    for (int index = 0; index < 8; ++index) v[index] = state.h[index];
    for (int index = 0; index < 8; ++index) v[index + 8] = iv[index];
    v[12] ^= state.t0;
    v[13] ^= state.t1;
    if (last) v[14] = ~v[14];
    const auto mix = [&v](int a, int b, int c, int d, std::uint64_t x, std::uint64_t y) {
        v[a] = v[a] + v[b] + x;
        v[d] = rotate_right(v[d] ^ v[a], 32);
        v[c] = v[c] + v[d];
        v[b] = rotate_right(v[b] ^ v[c], 24);
        v[a] = v[a] + v[b] + y;
        v[d] = rotate_right(v[d] ^ v[a], 16);
        v[c] = v[c] + v[d];
        v[b] = rotate_right(v[b] ^ v[c], 63);
    };
    for (int round = 0; round < 12; ++round) {
        const auto& s = sigma[round];
        mix(0, 4, 8, 12, m[s[0]], m[s[1]]);
        mix(1, 5, 9, 13, m[s[2]], m[s[3]]);
        mix(2, 6, 10, 14, m[s[4]], m[s[5]]);
        mix(3, 7, 11, 15, m[s[6]], m[s[7]]);
        mix(0, 5, 10, 15, m[s[8]], m[s[9]]);
        mix(1, 6, 11, 12, m[s[10]], m[s[11]]);
        mix(2, 7, 8, 13, m[s[12]], m[s[13]]);
        mix(3, 4, 9, 14, m[s[14]], m[s[15]]);
    }
    for (int index = 0; index < 8; ++index) state.h[index] ^= v[index] ^ v[index + 8];
}

void increment(State& state, std::uint64_t count) {
    state.t0 += count;
    if (state.t0 < count) ++state.t1;
}

void update(State& state, std::span<const std::uint8_t> input) {
    while (!input.empty()) {
        if (state.buffered == state.buffer.size()) {
            increment(state, state.buffer.size());
            compress(state, state.buffer.data(), false);
            state.buffered = 0;
        }
        const auto take = std::min(input.size(), state.buffer.size() - state.buffered);
        std::memcpy(state.buffer.data() + state.buffered, input.data(), take);
        state.buffered += take;
        input = input.subspan(take);
    }
}

std::vector<std::uint8_t> finish(State& state, std::size_t digest_length) {
    increment(state, state.buffered);
    std::fill(state.buffer.begin() + static_cast<std::ptrdiff_t>(state.buffered),
              state.buffer.end(), 0);
    compress(state, state.buffer.data(), true);
    std::vector<std::uint8_t> digest(digest_length);
    for (std::size_t index = 0; index < digest_length; ++index)
        digest[index] = static_cast<std::uint8_t>(state.h[index / 8] >> ((index % 8) * 8));
    return digest;
}

} // namespace

std::vector<std::uint8_t> blake2b(std::span<const std::uint8_t> input, std::size_t digest_length) {
    if (digest_length < 1 || digest_length > 64)
        throw std::invalid_argument("BLAKE2b digest length must be 1 to 64 bytes");
    State state;
    state.h = {iv[0], iv[1], iv[2], iv[3], iv[4], iv[5], iv[6], iv[7]};
    // Parameter block, first 8 bytes little-endian: digest length, key length 0,
    // fanout 1, depth 1, leaf length 0. Only these bytes change the digest, so a
    // 5-byte digest differs from a truncated 64-byte one.
    state.h[0] ^= 0x01010000ULL ^ static_cast<std::uint64_t>(digest_length);
    update(state, input);
    return finish(state, digest_length);
}

std::uint64_t blake2b_40(std::span<const std::uint8_t> input) {
    const auto digest = blake2b(input, 5);
    std::uint64_t value = 0;
    for (const auto byte : digest) value = (value << 8) | byte;
    return value;
}

} // namespace deintunes::ipod
