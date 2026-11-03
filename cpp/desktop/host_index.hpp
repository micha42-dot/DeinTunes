// SPDX-License-Identifier: MIT
#pragma once
#include "deintunes/desktop/library.hpp"

namespace deintunes::desktop::qt {
// Reads one completed Python-era scan. Never migrates the schema, scans tags,
// changes the database, or treats cached paths as authority for device writes.
std::shared_ptr<const LibrarySnapshot> read_host_index(const std::filesystem::path& path,
    std::string_view configuration = {}, LibraryLimits limits = {}, std::stop_token stop = {});
}
