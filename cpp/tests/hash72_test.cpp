// SPDX-License-Identifier: MIT
#include "deintunes/ipod/hash72.hpp"
#include <algorithm>
#include <iostream>
#include <type_traits>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* text) { if (!value) throw std::runtime_error(text); }
template<class Error, class F> void rejects(F operation, const char* text) {
    try { operation(); } catch (const Error&) { return; }
    throw std::runtime_error(text);
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes database() {
    Bytes result(315); for (std::size_t i = 0; i < result.size(); ++i) result[i] = static_cast<std::uint8_t>(i * 17 + 3);
    std::copy_n("mhbd", 4, result.begin()); put(result, 4, 244); put(result, 8, static_cast<std::uint32_t>(result.size())); return result;
}
std::string hex(std::span<const std::uint8_t> bytes) {
    constexpr char chars[] = "0123456789abcdef"; std::string result;
    for (const auto byte : bytes) { result += chars[byte >> 4]; result += chars[byte & 15]; } return result;
}
void checks() {
    std::array<std::uint8_t,20> uuid; std::array<std::uint8_t,12> random; std::array<std::uint8_t,16> iv;
    for (unsigned i = 0; i < uuid.size(); ++i) uuid[i] = static_cast<std::uint8_t>(i + 20);
    for (unsigned i = 0; i < random.size(); ++i) random[i] = static_cast<std::uint8_t>(i + 10);
    for (unsigned i = 0; i < iv.size(); ++i) iv[i] = static_cast<std::uint8_t>(i);
    Hash72Info info{uuid, random, iv}; info.trailing_bytes = {0x17,0x35};
    const auto encoded = write_hash72_info(info);
    require(write_hash72_info(read_hash72_info(encoded)) == encoded, "HashInfo trailer lost");
    for (std::size_t i = 0; i < 54; ++i)
        rejects<DatabaseError>([&] { read_hash72_info(std::span{encoded}.first(i)); }, "Truncated HashInfo accepted");
    auto invalid = encoded; invalid[0] ^= 1;
    rejects<DatabaseError>([&] { read_hash72_info(invalid); }, "Invalid HashInfo header accepted");
    auto source = database(); const auto original = source;
    const auto signature = hash72_signature(source, info);
    require(hex(signature) == "01000a0b0c0d0e0f101112131415210cebd23f53ccf2daafa2cfdf7cdb5e7e2831771b6563f8506f88634646ff99", "HASH72 differs from independent Python/AES vector");
    require(source == original, "Signature computation changed source");
    sign_hash72(source, info); require(verify_hash72(source, info), "Signed HASH72 not verified");
    for (std::size_t i = 0; i < source.size(); ++i) if (i != 48 && i != 49 && !(i >= 114 && i < 160))
        require(source[i] == original[i], "Signing changed an unrelated byte");
    const auto extracted = extract_hash72_info(source, uuid);
    require(extracted && extracted->iv == iv && extracted->random_part == random && extracted->uuid == uuid, "Hash material recovery failed");
    auto broken = source; broken[159] ^= 1;
    require(!verify_hash72(broken, info) && !extract_hash72_info(broken, uuid), "Second ciphertext block not checked");
    broken = source; broken.back() ^= 1;
    require(!verify_hash72(broken, info) && !extract_hash72_info(broken, uuid), "Changed database accepted during extraction");
    auto other = info; other.iv[0] ^= 1; require(!verify_hash72(source, other), "Wrong IV accepted");
    other = info; other.uuid[0] ^= 1; require(verify_hash72(source, other), "UUID incorrectly included in historical signature");
    broken = source; broken[24] ^= 1; broken[88] ^= 1;
    require(verify_hash72(broken, info), "Excluded fields were hashed");
    broken[50] ^= 1; require(!verify_hash72(broken, info), "HASH58-only excluded bytes incorrectly zeroed");
    for (std::size_t size = 0; size < 160; ++size) {
        Bytes short_db(original.begin(), original.begin() + static_cast<std::ptrdiff_t>(size)); const auto before = short_db;
        rejects<DatabaseError>([&] { sign_hash72(short_db, info); }, "Short header accepted"); require(short_db == before, "Failed signing changed bytes");
    }
    broken = source; put(broken, 4, 159); const auto before = broken;
    rejects<DatabaseError>([&] { sign_hash72(broken, info); }, "Signature outside header accepted"); require(broken == before, "Invalid header was mutated");
    std::stop_source stop; stop.request_stop(); const auto signed_before = source;
    try { sign_hash72(source, info, stop.get_token()); throw std::runtime_error("Cancellation did not abort"); }
    catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong cancellation code"); }
    require(source == signed_before, "Cancelled signing changed bytes");
    static_assert(!std::is_default_constructible_v<Hash72Info>, "Hash material must be supplied explicitly");
}
}
int main() {
    try { checks(); std::cout << "Validated HASH72, full-block recovery checks, HashInfo preservation and failure isolation\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
