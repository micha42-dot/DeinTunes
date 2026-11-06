// SPDX-License-Identifier: MIT
// Podcast feed references from an OPML export or an iTunes library XML.
// Reference: native/src/iopenpod/podcasts/subscription_import.py — feed_key (:28-36)
// and _read_xml (:58-108). Only explicit feed fields are accepted, never arbitrary
// URLs or audio locations.
//
// Boundary: the reference's binary ITL reader (:111-173) decrypts the library body
// with AES-ECB. The port's crypto provider only signs device blocks
// (crypto_provider.hpp:60, at most two 16-byte blocks), so a binary library is
// rejected with the reference's own guidance instead of guessing.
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
// feed_key (the first title wins). A binary library (hdfm/mfdh) and an unsupported
// XML shape report an error instead of a partial list.
std::vector<SubscriptionReference> read_subscriptions(const std::filesystem::path& path,
                                                      QString& error);

} // namespace deintunes::desktop::qt
