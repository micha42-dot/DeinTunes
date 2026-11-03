// SPDX-License-Identifier: MIT
#pragma once
#include "database_references.hpp"
#include <functional>
#include <set>

namespace deintunes::ipod {
using PersistentIdSource = std::function<std::uint64_t()>;
// One preparation job owns one allocator. Existing records are never renumbered.
// 32-bit track/album/artist/composer IDs advance above all current record IDs.
// Persistent IDs use the OS crypto provider by default; injected sources still
// pass the same zero/collision/retry checks (useful for deterministic callers).
class DeviceIdentityAllocator {
public:
    explicit DeviceIdentityAllocator(const DatabaseContent& source, PersistentIdSource random = {}, std::stop_token stop = {});
    DeviceIdentityAllocator(const DeviceIdentityAllocator&) = delete;
    DeviceIdentityAllocator& operator=(const DeviceIdentityAllocator&) = delete;
    DeviceIdentityAllocator(DeviceIdentityAllocator&&) = default;
    DeviceIdentityAllocator& operator=(DeviceIdentityAllocator&&) = default;
    std::uint32_t next_record_id();
    std::uint64_t next_persistent_id();
private:
    std::uint64_t next_record_ = 1;
    std::set<std::uint64_t> persistent_;
    PersistentIdSource random_;
    std::stop_token stop_;
};
}
