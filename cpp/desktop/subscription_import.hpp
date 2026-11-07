// SPDX-License-Identifier: MIT
// Podcast feed references from a binary iTunes library (.itl), an OPML export or an
// iTunes library XML.
// Reference: native/src/iopenpod/podcasts/subscription_import.py — feed_key (:28-36),
// the format dispatch (:39-55), _read_xml (:58-108) and _read_itl (:111-173).
// Only explicit feed fields are accepted, never arbitrary URLs or audio locations.
//
// The binary library is read the way the reference reads it: the leading 102,400
// bytes of the body are AES-128-ECB decrypted with the library's fixed key
// (aes.hpp), the result is zlib inflated unless it already carries the record
// container, and the "hohm"/"mhoh" records then name the feeds. The source file is
// opened read-only and never modified.
#pragma once
#include <QString>
#include <filesystem>
#include <optional>
#include <vector>

namespace deintunes::desktop::qt {

struct SubscriptionReference {
    QString url;
    QString title;
};

// subscription_import.py:28-36 feed_key: HTTP(S) only, scheme and host lower-cased,
// path and query keep their case (private-feed tokens), fragment dropped, control
// characters rejected. Nullopt and a message on an invalid address.
std::optional<QString> feed_key(const QString& value, QString* error = nullptr);

// subscription_import.py:39-55 read_subscriptions: one pass over the file, unique by
// feed_key (the first title wins). A binary library (hdfm/mfdh) is decrypted and
// inflated first; a damaged one and an unsupported XML shape report an error instead
// of a partial list.
std::vector<SubscriptionReference> read_subscriptions(const std::filesystem::path& path,
                                                      QString& error);

} // namespace deintunes::desktop::qt
