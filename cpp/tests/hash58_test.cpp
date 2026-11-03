// SPDX-License-Identifier: MIT
#include "deintunes/ipod/hash58.hpp"
#include "deintunes/ipod/database.hpp"
#include <algorithm>
#include <iostream>

using namespace deintunes::ipod;
namespace {
using Bytes = std::vector<std::uint8_t>;
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
std::string hex(Hash58Digest value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (auto byte : value) { result += digits[byte >> 4]; result += digits[byte & 15]; }
    return result;
}
}
int main() {
    try {
        const Bytes id{0, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77};
        const std::pair<std::size_t, const char*> vectors[] = {
            {0, "db6714a432d5c2546b64123ba4ed7dd421395888"},
            {3, "9803837bea36a01e71cb593026b60b2a2ce188d7"},
            {55, "c769c9c5ae9765b6ed11e400c8f74cb3660938bb"},
            {56, "3466a0553e52dbad36c3e7948e29848a4fb043bf"},
            {64, "8af0e7168e43f94c61941a11294552aee7997ee6"},
            {108, "6b6dc56e4cc0dda78775c6b18e508485e5ab21dd"},
        };
        for (auto [length, expected] : vectors) {
            Bytes input(length);
            for (std::size_t i = 0; i < length; ++i) input[i] = static_cast<std::uint8_t>(i);
            require(hex(compute_hash58(id, input)) == expected, "HASH58 reference digest differs");
        }
        Bytes database(108);
        for (std::size_t i = 0; i < database.size(); ++i) database[i] = static_cast<std::uint8_t>(i);
        std::copy_n("mhbd", 4, database.begin());
        const auto before = database;
        const auto expected = hash58_signature(database, id);
        require(hex(expected) == "24123b12eced9cd61173165396f51fe752f9cd10", "Normalized HASH58 differs");
        require(database == before, "Signature calculation modified input");
        sign_hash58(database, id);
        require(verify_hash58(database, id), "Signed database rejected");
        for (std::size_t i = 0; i < before.size(); ++i)
            if (i != 48 && i != 49 && (i < 88 || i >= 108))
                require(database[i] == before[i], "Signing changed an excluded field");
        const auto signed_bytes = database;
        sign_hash58(database, id);
        require(database == signed_bytes, "Repeated signing changed bytes");
        database[24] ^= 1; database[50] ^= 1;
        require(verify_hash58(database, id), "Excluded fields changed signature");
        database[80] ^= 1;
        require(!verify_hash58(database, id), "Changed signed data accepted");
        database = signed_bytes; database[48] = 2;
        require(!verify_hash58(database, id), "Other signature scheme accepted");
        auto wrong_id = id; wrong_id[3] ^= 1;
        require(!verify_hash58(signed_bytes, wrong_id), "Wrong device key accepted");
        database = signed_bytes;
        try { sign_hash58(database, Bytes(7)); throw std::runtime_error("Short device ID accepted"); }
        catch (const std::invalid_argument&) {}
        require(database == signed_bytes, "Failed signing modified buffer");
        for (std::size_t n = 0; n < 108; ++n) {
            database.assign(before.begin(), before.begin() + static_cast<std::ptrdiff_t>(n));
            const auto copy = database;
            try { sign_hash58(database, id); throw std::runtime_error("Short database accepted"); }
            catch (const DatabaseError&) {}
            require(database == copy, "Failed header validation modified buffer");
        }
        std::cout << "Validated HASH58 digests, normalization, verification and atomic buffer updates\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n'; return 1;
    }
}
