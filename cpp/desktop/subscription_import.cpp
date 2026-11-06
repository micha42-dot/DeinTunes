// SPDX-License-Identifier: MIT
#include "subscription_import.hpp"
#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStringList>
#include <QXmlStreamReader>
#include <set>

namespace deintunes::desktop::qt {
namespace {

// subscription_import.py:18-19: the reference refuses libraries above 256 MiB.
constexpr qint64 kMaxInput = 256LL * 1024 * 1024;

QString collect_track_url(const QHash<QString, QString>& fields) {
    // :98-100 - only explicit feed fields, in the reference's order.
    for (const char* key : {"Podcast URL", "Podcast Feed URL", "Feed URL"}) {
        const auto value = fields.value(QString::fromLatin1(key));
        if (!value.isEmpty()) return value;
    }
    return {};
}

QString collect_track_title(const QHash<QString, QString>& fields) {
    // :100 - "Album" first, then "Name".
    const auto album = fields.value(QStringLiteral("Album"));
    return album.isEmpty() ? fields.value(QStringLiteral("Name")) : album;
}

} // namespace

std::optional<QString> feed_key(const QString& value, QString* error) {
    // :28-36: preserve path/query case and private-feed tokens; normalize scheme/host.
    const auto invalid = [error] {
        if (error) *error = QStringLiteral("Invalid HTTP(S) podcast feed address");
        return std::optional<QString>{};
    };
    const auto trimmed = value.trimmed();
    for (const auto character : trimmed)
        if (character.unicode() < 32) return invalid();
    const auto scheme_end = trimmed.indexOf(QStringLiteral("://"));
    if (scheme_end <= 0) return invalid();
    const auto scheme = trimmed.left(scheme_end).toLower();
    if (scheme != QStringLiteral("http") && scheme != QStringLiteral("https")) return invalid();
    auto rest = trimmed.mid(scheme_end + 3);
    const auto fragment = rest.indexOf(QLatin1Char('#'));
    if (fragment >= 0) rest.truncate(fragment);
    auto authority_end = rest.indexOf(QLatin1Char('/'));
    const auto query = rest.indexOf(QLatin1Char('?'));
    if (query >= 0 && (authority_end < 0 || query < authority_end)) authority_end = query;
    const auto authority = authority_end < 0 ? rest : rest.left(authority_end);
    auto path_and_query = authority_end < 0 ? QString{} : rest.mid(authority_end);
    if (authority.isEmpty()) return invalid();
    // Userinfo (private tokens) keeps its case; the host is folded.
    const auto at = authority.lastIndexOf(QLatin1Char('@'));
    const auto userinfo = at >= 0 ? authority.left(at + 1) : QString{};
    const auto host = at >= 0 ? authority.mid(at + 1) : authority;
    if (host.isEmpty()) return invalid();
    if (path_and_query.isEmpty()) path_and_query = QStringLiteral("/");
    else if (!path_and_query.startsWith(QLatin1Char('/')) &&
             !path_and_query.startsWith(QLatin1Char('?')))
        path_and_query.prepend(QLatin1Char('/'));
    return scheme + QStringLiteral("://") + userinfo + host.toLower() + path_and_query;
}

std::vector<SubscriptionReference> read_subscriptions(const std::filesystem::path& path,
                                                      QString& error) {
    // :39-55
    QFile file(QString::fromStdWString(path.wstring()));
    const auto size = QFileInfo(file).size();
    if (size > kMaxInput) {
        error = QStringLiteral("Die Mediathek überschreitet die 256-MiB-Grenze.");
        return {};
    }
    if (!file.open(QIODevice::ReadOnly)) {
        error = QStringLiteral("Die Datei konnte nicht gelesen werden.");
        return {};
    }
    const auto raw = file.readAll();
    if (raw.left(4) == QByteArrayLiteral("hdfm") || raw.left(4) == QByteArrayLiteral("mfdh")) {
        // The reference's binary reader needs AES-ECB over the body (:111-173).
        error = QStringLiteral("Nicht unterstütztes ITL-Format. Exportiere die Mediathek in "
                               "iTunes als XML und wähle diese Datei.");
        return {};
    }
    if (raw.contains("<!ENTITY") || raw.contains('\0')) {
        // :59-60
        error = QStringLiteral("Nicht unterstützte XML-Kodierung oder Entity-Deklaration.");
        return {};
    }
    QXmlStreamReader reader(raw);
    std::vector<SubscriptionReference> result;
    QStringList stack;
    QString root;
    QString pending_key;
    bool has_library = false;
    bool tracks_open = false;
    int tracks_depth = -1;
    bool in_track = false;
    int track_depth = -1;
    QHash<QString, QString> track;
    while (!reader.atEnd()) {
        const auto token = reader.readNext();
        if (token == QXmlStreamReader::StartElement) {
            const auto name = reader.name().toString();
            if (stack.isEmpty()) {
                // :69-71
                root = name;
                if (root != QStringLiteral("opml") && root != QStringLiteral("plist")) {
                    error = QStringLiteral("Wähle eine iTunes-Mediathek-XML oder einen "
                                           "OPML-Abo-Export.");
                    return {};
                }
            } else if (root == QStringLiteral("plist")) {
                if (stack.size() == 1 && name != QStringLiteral("dict")) {
                    error = QStringLiteral("Ungültige iTunes-Mediathek-XML.");
                    return {};
                }
                if (stack.size() == 1) has_library = true;
            }
            if (root == QStringLiteral("opml") && name == QStringLiteral("outline")) {
                // :84-85 - "xmlUrl" with title, else text.
                const auto attributes = reader.attributes();
                auto url = attributes.value(QStringLiteral("xmlUrl")).toString();
                if (url.isEmpty()) url = attributes.value(QStringLiteral("xmlurl")).toString();
                if (!url.isEmpty()) {
                    auto title = attributes.value(QStringLiteral("title")).toString();
                    if (title.isEmpty()) title = attributes.value(QStringLiteral("text")).toString();
                    result.push_back({url, title});
                }
            }
            if (root == QStringLiteral("plist") && !in_track && name == QStringLiteral("dict") &&
                stack.size() == 2 && pending_key == QStringLiteral("Tracks")) {
                // :77-80 - the Tracks dictionary.
                tracks_open = true;
                tracks_depth = static_cast<int>(stack.size());
            } else if (tracks_open && !in_track && name == QStringLiteral("dict") &&
                       static_cast<int>(stack.size()) == tracks_depth + 1) {
                // :88-89 - one track dictionary.
                in_track = true;
                track_depth = static_cast<int>(stack.size());
                track.clear();
            } else if (in_track && static_cast<int>(stack.size()) == track_depth + 1 &&
                       name == QStringLiteral("key")) {
                pending_key = reader.readElementText();
                continue;
            } else if (in_track && static_cast<int>(stack.size()) == track_depth + 1 &&
                       name == QStringLiteral("string")) {
                track.insert(pending_key, reader.readElementText());
                continue;
            } else if (root == QStringLiteral("plist") && !in_track &&
                       name == QStringLiteral("key")) {
                // :86-87 - a plist key names the next value; the track id key between
                // the Tracks dictionary and a track dictionary must not join the stack.
                pending_key = reader.readElementText();
                continue;
            }
            stack.append(name);
            continue;
        }
        if (token == QXmlStreamReader::EndElement) {
            const auto name = reader.name().toString();
            if (in_track && name == QStringLiteral("dict") &&
                static_cast<int>(stack.size()) == track_depth + 1) {
                const auto url = collect_track_url(track);
                if (!url.isEmpty()) result.push_back({url, collect_track_title(track)});
                in_track = false;
                track.clear();
            } else if (tracks_open && name == QStringLiteral("dict") &&
                       static_cast<int>(stack.size()) == tracks_depth + 1) {
                tracks_open = false;
            }
            if (!stack.isEmpty()) stack.removeLast();
            continue;
        }
    }


    if (reader.hasError()) {
        error = QStringLiteral("Die Datei ist kein gültiges XML: ") + reader.errorString();
        return {};
    }
    if (root == QStringLiteral("plist") && !has_library) {
        // :106-107
        error = QStringLiteral("Ungültige iTunes-Mediathek-XML.");
        return {};
    }
    // :51-55 - unique by feed_key, the first title wins; invalid addresses are dropped.
    std::vector<SubscriptionReference> unique;
    std::set<QString> seen;
    for (const auto& reference : result) {
        const auto key = feed_key(reference.url);
        if (!key || !seen.insert(*key).second) continue;
        unique.push_back({*key, reference.title});
    }
    return unique;
}

} // namespace deintunes::desktop::qt

