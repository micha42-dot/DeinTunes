// SPDX-License-Identifier: MIT
// Format reference: retained itunesdb_writer/hash72.py, native/LICENSE-iOpenPod.
#include "deintunes/ipod/hash72.hpp"
#include "crypto_provider.hpp"
#include "generated_hash72.hpp"

namespace deintunes::ipod {
namespace {
using namespace detail;
constexpr auto db_id = hash72_offset_db_id, scheme = hash72_offset_scheme, hash58 = hash72_offset_hash58, hash72 = hash72_offset_signature;
void require_header(Bytes database) {
    require_range(database, 0, hash72 + 46, database.size());
    if (magic_at(database, 0) != "mhbd") throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "HASH72 requires an mhbd header");
    const auto header = read_le<std::uint32_t>(database, 4);
    if (header < hash72 + 46 || header > database.size()) throw DatabaseError(DatabaseErrorCode::invalid_header, 4, "HASH72 signature is outside the database header");
}
Hash72Digest digest(Bytes database, bool normalize_scheme, const std::stop_token& stop) {
    crypto_cancelled(stop); require_header(database); DeviceSha1 hash;
    constexpr std::array<std::uint8_t, 46> zero{};
    constexpr std::array<std::uint8_t, 2> checksum_scheme{static_cast<std::uint8_t>(hash72_scheme),0};
    hash.update(database.first(db_id), stop); hash.update(Bytes{zero}.first(8), stop);
    hash.update(database.subspan(db_id + 8, scheme - db_id - 8), stop);
    hash.update(normalize_scheme ? Bytes{checksum_scheme} : database.subspan(scheme, 2), stop);
    hash.update(database.subspan(scheme + 2, hash58 - scheme - 2), stop); hash.update(Bytes{zero}.first(20), stop);
    hash.update(database.subspan(hash58 + 20, hash72 - hash58 - 20), stop); hash.update(zero, stop);
    hash.update(database.subspan(hash72 + 46), stop); crypto_cancelled(stop); return hash.finish();
}
Hash72Signature generate(const Hash72Digest& digest, const Hash72Info& info) {
    std::array<std::uint8_t, 32> plain;
    std::copy(digest.begin(), digest.end(), plain.begin()); std::copy(info.random_part.begin(), info.random_part.end(), plain.begin() + 20);
    const auto encrypted = device_aes_cbc(plain, hash72_key, info.iv, true);
    Hash72Signature signature{}; signature[0] = 1;
    std::copy(info.random_part.begin(), info.random_part.end(), signature.begin() + 2);
    std::copy(encrypted.begin(), encrypted.end(), signature.begin() + 14); return signature;
}
bool same(Bytes a, Bytes b) {
    if (a.size() != b.size()) return false;
    unsigned difference = 0; for (std::size_t i = 0; i < a.size(); ++i) difference |= a[i] ^ b[i]; return difference == 0;
}
}
Hash72Info read_hash72_info(std::span<const std::uint8_t> source) {
    if (source.size() > 65536) throw DatabaseError(DatabaseErrorCode::too_large, 0, "HashInfo exceeds 64 KiB");
    require_range(source, 0, 54, source.size());
    if (!std::equal(hash72_info_magic.begin(), hash72_info_magic.end(), source.begin())) throw DatabaseError(DatabaseErrorCode::invalid_header, 0, "Invalid HASHv0 header");
    std::array<std::uint8_t, 20> uuid; std::array<std::uint8_t, 12> random; std::array<std::uint8_t, 16> iv;
    std::copy_n(source.begin() + 6, 20, uuid.begin()); std::copy_n(source.begin() + 26, 12, random.begin()); std::copy_n(source.begin() + 38, 16, iv.begin());
    Hash72Info info{uuid, random, iv}; info.trailing_bytes.assign(source.begin() + 54, source.end()); return info;
}
std::vector<std::uint8_t> write_hash72_info(const Hash72Info& info) {
    if (info.trailing_bytes.size() > 65536 - 54) throw DatabaseError(DatabaseErrorCode::too_large, 0, "HashInfo exceeds 64 KiB");
    std::vector<std::uint8_t> result(54 + info.trailing_bytes.size());
    std::copy(hash72_info_magic.begin(), hash72_info_magic.end(), result.begin());
    std::copy(info.uuid.begin(), info.uuid.end(), result.begin() + 6);
    std::copy(info.random_part.begin(), info.random_part.end(), result.begin() + 26);
    std::copy(info.iv.begin(), info.iv.end(), result.begin() + 38);
    std::copy(info.trailing_bytes.begin(), info.trailing_bytes.end(), result.begin() + 54); return result;
}
Hash72Digest hash72_database_digest(std::span<const std::uint8_t> database, std::stop_token stop) { return digest(database, false, stop); }
Hash72Signature hash72_signature(std::span<const std::uint8_t> database, const Hash72Info& info, std::stop_token stop) {
    const auto result = generate(digest(database, true, stop), info); crypto_cancelled(stop); return result;
}
void sign_hash72(std::vector<std::uint8_t>& database, const Hash72Info& info, std::stop_token stop) {
    const auto signature = hash72_signature(database, info, stop); crypto_cancelled(stop);
    database[scheme] = static_cast<std::uint8_t>(hash72_scheme); database[scheme + 1] = 0; std::copy(signature.begin(), signature.end(), database.begin() + hash72);
}
bool verify_hash72(std::span<const std::uint8_t> database, const Hash72Info& info, std::stop_token stop) {
    const auto signature = hash72_signature(database, info, stop);
    return database[scheme] == hash72_scheme && !database[scheme + 1] && same(signature, database.subspan(hash72, 46));
}
std::optional<Hash72Info> extract_hash72_info(std::span<const std::uint8_t> database, std::array<std::uint8_t, 20> uuid, std::stop_token stop) {
    crypto_cancelled(stop); require_header(database); const auto signature = database.subspan(hash72, 46);
    if (signature[0] != 1 || signature[1] != 0) return std::nullopt;
    const auto sha = digest(database, false, stop); std::array<std::uint8_t, 12> random; std::array<std::uint8_t, 16> iv;
    std::copy_n(signature.begin() + 2, 12, random.begin());
    std::array<std::uint8_t, 16> fake_iv; std::copy_n(sha.begin(), 16, fake_iv.begin());
    const auto recovered = device_aes_cbc(signature.subspan(14, 16), hash72_key, fake_iv, false);
    std::copy(recovered.begin(), recovered.end(), iv.begin()); Hash72Info info{uuid, random, iv};
    crypto_cancelled(stop);
    const auto expected = generate(sha, info); crypto_cancelled(stop);
    if (!same(expected, signature)) return std::nullopt;
    return info;
}
} // namespace deintunes::ipod
