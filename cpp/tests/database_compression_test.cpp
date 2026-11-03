// SPDX-License-Identifier: MIT
#include "deintunes/ipod/database_compression.hpp"
#include "deintunes/ipod/hash72.hpp"
#include <algorithm>
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* text) { if (!value) throw std::runtime_error(text); }
template<class Error, class F> void rejects(F operation, const char* text) {
    try { operation(); } catch (const Error&) { return; } throw std::runtime_error(text);
}
void put(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) bytes.at(at + i) = static_cast<std::uint8_t>(value >> (8 * i));
}
Bytes database(std::size_t payload) {
    Bytes result(244 + (payload ? payload + 16 : 0)); std::copy_n("mhbd", 4, result.begin()); put(result, 4, 244);
    put(result, 8, static_cast<std::uint32_t>(result.size())); put(result, 12, 1); put(result, 16, 79); put(result, 20, payload ? 1 : 0); result[32] = 2;
    if (payload) { std::copy_n("mhsd", 4, result.begin() + 244); put(result, 248, 16); put(result, 252, static_cast<std::uint32_t>(payload + 16)); put(result, 256, 9); }
    result[240] = 0x71; return result;
}
void checks() {
    for (const std::size_t size : {0, 1, 31, 65536}) {
        auto source = database(size); const auto before = source;
        for (int level : {0, 1, 9}) {
            const auto encoded = encode_itunescdb(source, level);
            const auto decoded = decode_itunes_database(encoded);
            require(decoded.source_was_compressed && decoded.bytes == source, "CDB roundtrip changed data");
            require(encoded[12] == 2 && encoded[168] == 1 && encoded[240] == 0x71, "Compression header or opaque bytes wrong");
            auto tail = encoded; tail.push_back(0x12); put(tail, 8, static_cast<std::uint32_t>(tail.size()));
            rejects<DatabaseError>([&] { decode_itunes_database(tail); }, "Trailing compressed bytes accepted");
            auto truncated = encoded; truncated.pop_back(); put(truncated, 8, static_cast<std::uint32_t>(truncated.size()));
            rejects<DatabaseError>([&] { decode_itunes_database(truncated); }, "Truncated checksum accepted");
            auto corrupt = encoded; corrupt.back() ^= 1;
            rejects<DatabaseError>([&] { decode_itunes_database(corrupt); }, "Bad Adler checksum accepted");
        }
        const auto raw = decode_itunes_database(source);
        require(!raw.source_was_compressed && raw.bytes == source && source == before, "Raw database changed");
    }
    const auto large = database(1024 * 1024); const auto packed = encode_itunescdb(large, 9);
    try { decode_itunes_database(packed, 4096); throw std::runtime_error("Inflation budget ignored"); }
    catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::too_large, "Wrong inflation limit error"); }
    auto malformed = database(1); malformed[12] = 2;
    rejects<DatabaseError>([&] { decode_itunes_database(malformed); }, "Mismatched compression flags accepted");
    malformed = database(1); malformed[168] = 1;
    rejects<DatabaseError>([&] { decode_itunes_database(malformed); }, "Uncompressed flag with CDB marker accepted");
    rejects<std::invalid_argument>([&] { encode_itunescdb(large, 10); }, "Bad compression level accepted");
    rejects<DatabaseError>([&] { encode_itunescdb(large, 1, 1024); }, "Source size budget ignored");
    std::stop_source stop; stop.request_stop();
    try { encode_itunescdb(large, 1, 2 * 1024 * 1024, stop.get_token()); throw std::runtime_error("Compression cancellation ignored"); }
    catch (const DatabaseError& error) { require(error.code() == DatabaseErrorCode::cancelled, "Wrong cancellation status"); }
    Hash72Info info{{}, {}, {}};
    auto signed_cdb = encode_itunescdb(database(31)); sign_hash72(signed_cdb, info);
    require(verify_hash72(signed_cdb, info), "On-disk compressed HASH72 invalid");
    const auto decoded = decode_itunes_database(signed_cdb);
    require(!verify_hash72(decoded.bytes, info), "Normalized draft incorrectly retains valid signature");
}
}
int main() {
    try { checks(); std::cout << "Validated CDB roundtrips, strict stream validation, budgets, cancellation and signing order\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
