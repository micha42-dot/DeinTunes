// SPDX-License-Identifier: MIT
#include "deintunes/ipod/aes.hpp"
#include "crypto_provider.hpp"
#include <stdexcept>

namespace deintunes::ipod {
namespace {

void require_blocks(std::size_t size) {
    if (size == 0 || size % 16)
        throw std::invalid_argument("AES-128-ECB needs whole 16-byte blocks");
    if (size > 0xFFFFFFFFu) throw std::invalid_argument("AES-128-ECB input exceeds one Bcrypt call");
}

} // namespace

#ifdef _WIN32
std::vector<std::uint8_t> aes128_ecb(std::span<const std::uint8_t> bytes,
                                     const std::array<std::uint8_t, 16>& key, bool encrypt) {
    require_blocks(bytes.size());
    detail::CryptoAlgorithm algorithm(BCRYPT_AES_ALGORITHM);
    wchar_t mode[] = BCRYPT_CHAIN_MODE_ECB;
    detail::crypto_check(BCryptSetProperty(algorithm.handle, BCRYPT_CHAINING_MODE,
                                           reinterpret_cast<PUCHAR>(mode), sizeof(mode), 0));
    std::vector<std::uint8_t> object(algorithm.object_length());
    struct Key {
        BCRYPT_KEY_HANDLE handle = nullptr;
        ~Key() { if (handle) BCryptDestroyKey(handle); }
    } generated;
    detail::crypto_check(BCryptGenerateSymmetricKey(algorithm.handle, &generated.handle,
                                                   object.data(), static_cast<ULONG>(object.size()),
                                                   const_cast<PUCHAR>(key.data()),
                                                   static_cast<ULONG>(key.size()), 0));
    std::vector<std::uint8_t> result(bytes.size());
    ULONG count = 0;
    const auto operation = encrypt ? BCryptEncrypt : BCryptDecrypt;
    // ECB carries no chaining state, so the call takes neither IV nor a block length.
    detail::crypto_check(operation(generated.handle, const_cast<PUCHAR>(bytes.data()),
                                   static_cast<ULONG>(bytes.size()), nullptr, nullptr, 0,
                                   result.data(), static_cast<ULONG>(result.size()), &count, 0));
    if (count != bytes.size()) throw std::runtime_error("Unexpected AES output size");
    return result;
}
#else
std::vector<std::uint8_t> aes128_ecb(std::span<const std::uint8_t> bytes,
                                     const std::array<std::uint8_t, 16>& key, bool encrypt) {
    require_blocks(bytes.size());
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> context(EVP_CIPHER_CTX_new(),
                                                                            EVP_CIPHER_CTX_free);
    if (!context) throw std::bad_alloc();
    detail::crypto_check(EVP_CipherInit_ex2(context.get(), EVP_aes_128_ecb(), key.data(), nullptr,
                                            encrypt ? 1 : 0, nullptr));
    detail::crypto_check(EVP_CIPHER_CTX_set_padding(context.get(), 0));
    std::vector<std::uint8_t> result(bytes.size() + 16);
    int written = 0, tail = 0;
    detail::crypto_check(EVP_CipherUpdate(context.get(), result.data(), &written, bytes.data(),
                                          static_cast<int>(bytes.size())));
    detail::crypto_check(EVP_CipherFinal_ex(context.get(), result.data() + written, &tail));
    if (written < 0 || tail < 0 || static_cast<std::size_t>(written + tail) != bytes.size())
        throw std::runtime_error("Unexpected AES output size");
    result.resize(bytes.size());
    return result;
}
#endif

} // namespace deintunes::ipod
