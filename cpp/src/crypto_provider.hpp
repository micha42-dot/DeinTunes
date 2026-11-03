// SPDX-License-Identifier: MIT
#pragma once
#include "binary.hpp"
#include <algorithm>
#include <array>
#include <memory>
#include <stop_token>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#else
#include <openssl/evp.h>
#endif

namespace deintunes::ipod::detail {
inline void crypto_cancelled(const std::stop_token& stop) {
    if (stop.stop_requested()) throw DatabaseError(DatabaseErrorCode::cancelled, 0, "Device signature operation cancelled");
}
#ifdef _WIN32
inline void crypto_check(NTSTATUS status) { if (status < 0) throw std::runtime_error("Windows cryptography provider failed"); }
struct CryptoAlgorithm {
    BCRYPT_ALG_HANDLE handle = nullptr;
    explicit CryptoAlgorithm(LPCWSTR name) { crypto_check(BCryptOpenAlgorithmProvider(&handle, name, nullptr, 0)); }
    ~CryptoAlgorithm() { if (handle) BCryptCloseAlgorithmProvider(handle, 0); }
    CryptoAlgorithm(const CryptoAlgorithm&) = delete;
    CryptoAlgorithm& operator=(const CryptoAlgorithm&) = delete;
    ULONG object_length() const {
        ULONG value = 0, length = 0;
        crypto_check(BCryptGetProperty(handle, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&value), sizeof(value), &length, 0));
        if (length != sizeof(value) || value > 1024 * 1024) throw std::runtime_error("Invalid crypto object size");
        return value;
    }
};
class DeviceSha1 {
public:
    DeviceSha1() : algorithm_(BCRYPT_SHA1_ALGORITHM), object_(algorithm_.object_length()) {
        crypto_check(BCryptCreateHash(algorithm_.handle, &hash_, object_.data(), static_cast<ULONG>(object_.size()), nullptr, 0, 0));
    }
    ~DeviceSha1() { if (hash_) BCryptDestroyHash(hash_); }
    DeviceSha1(const DeviceSha1&) = delete;
    DeviceSha1& operator=(const DeviceSha1&) = delete;
    void update(Bytes input, const std::stop_token& stop) {
        while (!input.empty()) {
            crypto_cancelled(stop); const auto count = std::min(input.size(), std::size_t{65536});
            crypto_check(BCryptHashData(hash_, const_cast<PUCHAR>(input.data()), static_cast<ULONG>(count), 0)); input = input.subspan(count);
        }
    }
    std::array<std::uint8_t, 20> finish() {
        std::array<std::uint8_t, 20> result; crypto_check(BCryptFinishHash(hash_, result.data(), static_cast<ULONG>(result.size()), 0)); return result;
    }
private:
    CryptoAlgorithm algorithm_; std::vector<std::uint8_t> object_; BCRYPT_HASH_HANDLE hash_ = nullptr;
};
inline std::vector<std::uint8_t> device_aes_cbc(Bytes input, const std::array<std::uint8_t, 16>& key,
                                              std::array<std::uint8_t, 16> iv, bool encrypt) {
    if (input.empty() || input.size() > 32 || input.size() % 16) throw std::invalid_argument("Invalid device AES block count");
    CryptoAlgorithm algorithm(BCRYPT_AES_ALGORITHM); wchar_t mode[] = BCRYPT_CHAIN_MODE_CBC;
    crypto_check(BCryptSetProperty(algorithm.handle, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(mode), sizeof(mode), 0));
    std::vector<std::uint8_t> object(algorithm.object_length());
    struct Key { BCRYPT_KEY_HANDLE handle = nullptr; ~Key() { if (handle) BCryptDestroyKey(handle); } } generated;
    crypto_check(BCryptGenerateSymmetricKey(algorithm.handle, &generated.handle, object.data(), static_cast<ULONG>(object.size()), const_cast<PUCHAR>(key.data()), static_cast<ULONG>(key.size()), 0));
    std::vector<std::uint8_t> result(input.size()); ULONG count = 0;
    const auto operation = encrypt ? BCryptEncrypt : BCryptDecrypt;
    crypto_check(operation(generated.handle, const_cast<PUCHAR>(input.data()), static_cast<ULONG>(input.size()), nullptr, iv.data(), static_cast<ULONG>(iv.size()), result.data(), static_cast<ULONG>(result.size()), &count, 0));
    if (count != input.size()) throw std::runtime_error("Unexpected AES output size");
    return result;
}
#else
inline void crypto_check(int result) { if (result != 1) throw std::runtime_error("OpenSSL cryptography provider failed"); }
class DeviceSha1 {
public:
    DeviceSha1() : context_(EVP_MD_CTX_new(), EVP_MD_CTX_free) {
        if (!context_) throw std::bad_alloc();
        crypto_check(EVP_DigestInit_ex(context_.get(), EVP_sha1(), nullptr));
    }
    void update(Bytes input, const std::stop_token& stop) {
        while (!input.empty()) {
            crypto_cancelled(stop); const auto count = std::min(input.size(), std::size_t{65536});
            crypto_check(EVP_DigestUpdate(context_.get(), input.data(), count)); input = input.subspan(count);
        }
    }
    std::array<std::uint8_t, 20> finish() {
        std::array<std::uint8_t, 20> result; unsigned count = 0; crypto_check(EVP_DigestFinal_ex(context_.get(), result.data(), &count));
        if (count != result.size()) throw std::runtime_error("Unexpected SHA1 output size");
        return result;
    }
private:
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context_;
};
inline std::vector<std::uint8_t> device_aes_cbc(Bytes input, const std::array<std::uint8_t, 16>& key,
                                              std::array<std::uint8_t, 16> iv, bool encrypt) {
    if (input.empty() || input.size() > 32 || input.size() % 16) throw std::invalid_argument("Invalid device AES block count");
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> context(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!context) throw std::bad_alloc();
    crypto_check(EVP_CipherInit_ex2(context.get(), EVP_aes_128_cbc(), key.data(), iv.data(), encrypt ? 1 : 0, nullptr));
    crypto_check(EVP_CIPHER_CTX_set_padding(context.get(), 0));
    std::vector<std::uint8_t> result(input.size() + 16); int written = 0, tail = 0;
    crypto_check(EVP_CipherUpdate(context.get(), result.data(), &written, input.data(), static_cast<int>(input.size())));
    crypto_check(EVP_CipherFinal_ex(context.get(), result.data() + written, &tail));
    if (written < 0 || tail < 0 || static_cast<std::size_t>(written + tail) != input.size()) throw std::runtime_error("Unexpected AES output size");
    result.resize(input.size()); return result;
}
#endif
} // namespace deintunes::ipod::detail
