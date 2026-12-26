// SPDX-License-Identifier: MIT
// Resumable, host-only episode downloads. Reference: retained iOpenPod
// podcasts/resumable_download.py. A transfer only ever continues when the
// server announced the same representation, so unrelated versions of an
// episode are never concatenated.
#include "podcast_download.hpp"
#include "path_text.hpp"
#include "playlist_file.hpp"
#include "user_error.hpp"
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <stdexcept>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace deintunes::desktop::qt {
namespace {

// ── SHA-256 (FIPS 180-4), only used for the download identity ─────────────
class Sha256 {
public:
    void update(std::string_view input) {
        total_ += input.size();
        std::size_t at = 0;
        if (buffered_ != 0) {
            const auto take = std::min(input.size(), std::size_t{64} - buffered_);
            std::copy_n(input.begin(), static_cast<std::ptrdiff_t>(take), buffer_.begin() + static_cast<std::ptrdiff_t>(buffered_));
            buffered_ += take;
            at = take;
            if (buffered_ == 64) { block(buffer_.data()); buffered_ = 0; }
        }
        for (; at + 64 <= input.size(); at += 64)
            block(reinterpret_cast<const std::uint8_t*>(input.data() + at));
        if (const auto rest = input.size() - at; rest) {
            std::copy_n(input.begin() + static_cast<std::ptrdiff_t>(at), static_cast<std::ptrdiff_t>(rest), buffer_.begin());
            buffered_ = rest;
        }
    }
    std::array<std::uint8_t, 32> finish() {
        const auto bits = static_cast<std::uint64_t>(total_) * 8;
        std::array<std::uint8_t, 128> tail{};
        std::copy_n(buffer_.begin(), static_cast<std::ptrdiff_t>(buffered_), tail.begin());
        tail[buffered_] = 0x80;
        const std::size_t blocks = buffered_ < 56 ? 1 : 2;
        const std::size_t length_at = blocks * 64 - 8;
        for (std::size_t index = 0; index < 8; ++index)
            tail[length_at + index] = static_cast<std::uint8_t>(bits >> (56 - 8 * index));
        for (std::size_t index = 0; index < blocks; ++index) block(tail.data() + index * 64);
        std::array<std::uint8_t, 32> digest{};
        for (std::size_t word = 0; word < 8; ++word)
            for (std::size_t byte = 0; byte < 4; ++byte)
                digest[word * 4 + byte] = static_cast<std::uint8_t>(state_[word] >> (24 - 8 * byte));
        return digest;
    }

private:
    static std::uint32_t rotr(std::uint32_t value, int count) { return (value >> count) | (value << (32 - count)); }
    static std::uint32_t load(const std::uint8_t* bytes) {
        return (static_cast<std::uint32_t>(bytes[0]) << 24) | (static_cast<std::uint32_t>(bytes[1]) << 16) |
               (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
    }
    void block(const std::uint8_t* chunk);
    std::array<std::uint32_t, 8> state_ = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                           0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffered_ = 0, total_ = 0;
};

void Sha256::block(const std::uint8_t* chunk) {
    static constexpr std::array<std::uint32_t, 64> k = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::array<std::uint32_t, 64> schedule{};
    for (std::size_t index = 0; index < 16; ++index) schedule[index] = load(chunk + index * 4);
    for (std::size_t index = 16; index < 64; ++index) {
        const auto s0 = rotr(schedule[index - 15], 7) ^ rotr(schedule[index - 15], 18) ^ (schedule[index - 15] >> 3);
        const auto s1 = rotr(schedule[index - 2], 17) ^ rotr(schedule[index - 2], 19) ^ (schedule[index - 2] >> 10);
        schedule[index] = schedule[index - 16] + s0 + schedule[index - 7] + s1;
    }
    auto a = state_[0], b = state_[1], c = state_[2], d = state_[3];
    auto e = state_[4], f = state_[5], g = state_[6], h = state_[7];
    for (std::size_t index = 0; index < 64; ++index) {
        const auto s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const auto choose = (e & f) ^ (~e & g);
        const auto first = h + s1 + choose + k[index] + schedule[index];
        const auto s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const auto second = s0 + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + first; d = c; c = b; b = a; a = first + second;
    }
    state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
    state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
}

std::string hex(const std::uint8_t* bytes, std::size_t count) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(count * 2);
    for (std::size_t index = 0; index < count; ++index) {
        out += digits[bytes[index] >> 4];
        out += digits[bytes[index] & 0x0f];
    }
    return out;
}

std::string sha256_hex(std::string_view input) {
    Sha256 hash;
    hash.update(input);
    const auto digest = hash.finish();
    return hex(digest.data(), digest.size());
}

// ── Reference helpers (podcasts/downloader.py) ────────────────────────────
std::string lowered(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (const char ch : value)
        out += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

std::string trimmed(std::string_view value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.remove_prefix(1);
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.remove_suffix(1);
    return std::string(value);
}

int hex_digit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

// urllib.parse.unquote: percent escapes become UTF-8 bytes, bad escapes stay.
std::string percent_decoded(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text[at] == '%' && at + 2 < text.size()) {
            const auto high = hex_digit(text[at + 1]), low = hex_digit(text[at + 2]);
            if (high >= 0 && low >= 0) {
                out += static_cast<char>((high << 4) | low);
                at += 2;
                continue;
            }
        }
        out += text[at];
    }
    return out;
}

// urlparse(url).path for the shapes feeds actually use.
std::string url_path(std::string_view url) {
    const auto hash = url.find('#');
    if (hash != std::string_view::npos) url = url.substr(0, hash);
    const auto scheme = url.find("://");
    std::string_view path = url;
    if (scheme != std::string_view::npos) {
        path = url.substr(scheme + 3);
        const auto slash = path.find('/');
        path = slash == std::string_view::npos ? std::string_view{} : path.substr(slash);
    } else if (url.starts_with("//")) {
        const auto slash = url.find('/', 2);
        path = slash == std::string_view::npos ? std::string_view{} : url.substr(slash);
    }
    const auto question = path.find('?');
    if (question != std::string_view::npos) path = path.substr(0, question);
    return percent_decoded(path);
}

// pathlib.Path(...).suffix: text after the last dot of the last component,
// empty for a leading dot or a trailing dot.
std::string path_suffix(const std::string& path) {
    const auto slash = path.rfind('/');
    const auto name = slash == std::string::npos ? path : path.substr(slash + 1);
    const auto dot = name.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot == name.size() - 1) return {};
    return name.substr(dot);
}

// re.sub(r"[^\w\-.]", "_", value) with Python's Unicode \w semantics.
std::string word_only(const std::string& value) {
    const auto text = QString::fromUtf8(value.data(), static_cast<int>(value.size()));
    QString out;
    out.reserve(text.size());
    for (const auto unit : text) {
        const bool keep = unit.isLetterOrNumber() || unit == QLatin1Char('_') ||
                          unit == QLatin1Char('-') || unit == QLatin1Char('.');
        out += keep ? unit : QLatin1Char('_');
    }
    return out.toStdString();
}

std::int64_t number(std::string_view text) {
    if (text.empty() || text.size() > 18) return -1;
    std::int64_t value = 0;
    for (const char ch : text) {
        if (ch < '0' || ch > '9') return -1;
        value = value * 10 + (ch - '0');
    }
    return value;
}

struct ByteRange {
    std::int64_t first = 0, last = 0, complete = 0;
};

struct ManifestState {
    std::string validator;
};

ManifestState read_manifest(const std::filesystem::path& manifest) {
    ManifestState state;
    std::error_code ignored;
    if (!std::filesystem::is_regular_file(manifest, ignored)) return state;
    std::ifstream input(manifest, std::ios::binary);
    if (!input) return state;
    const QByteArray bytes = QByteArray::fromStdString(
        std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()));
    const auto document = QJsonDocument::fromJson(bytes);
    if (!document.isObject()) return state;
    const auto value = document.object().value(QStringLiteral("validator"));
    if (value.isString()) state.validator = value.toString().toStdString();
    return state;
}

bool write_manifest(const std::filesystem::path& manifest, const std::filesystem::path& temporary,
                    const std::string& validator) {
    QJsonObject document;
    document.insert(QStringLiteral("validator"), QString::fromStdString(validator));
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        const auto bytes = QJsonDocument(document).toJson(QJsonDocument::Compact).toStdString();
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        output.flush();
        if (!output) return false;
    }
    std::error_code ignored;
    std::filesystem::rename(temporary, manifest, ignored);
    if (ignored) {  // some file systems refuse to replace an existing target
        std::filesystem::remove(manifest, ignored);
        std::filesystem::rename(temporary, manifest, ignored);
    }
    return !ignored;
}

void flush_file(const std::filesystem::path& file) {
#ifdef _WIN32
    if (auto* handle = _wfopen(file.c_str(), L"rb+")) {
        std::fflush(handle);
        _commit(_fileno(handle));
        std::fclose(handle);
    }
#else
    if (auto* handle = std::fopen(file.string().c_str(), "rb+")) {
        std::fflush(handle);
        ::fsync(fileno(handle));
        std::fclose(handle);
    }
#endif
}

// re.fullmatch(r"bytes (\d+)-(\d+)/(\d+)", header)
std::optional<ByteRange> byte_range(const std::string& header) {
    const auto text = trimmed(header);
    if (!text.starts_with("bytes ")) return std::nullopt;
    const auto body = std::string_view(text).substr(6);
    const auto dash = body.find('-');
    const auto slash = body.rfind('/');
    if (dash == std::string_view::npos || slash == std::string_view::npos || slash < dash) return std::nullopt;
    const auto first = number(body.substr(0, dash));
    const auto last = number(body.substr(dash + 1, slash - dash - 1));
    const auto complete = number(body.substr(slash + 1));
    if (first < 0 || last < 0 || complete < 0) return std::nullopt;
    return ByteRange{first, last, complete};
}

constexpr std::string_view known_audio_extensions[] = {".mp3", ".m4a", ".m4b", ".aac",
                                                       ".ogg", ".opus", ".wav", ".flac"};

} // namespace

std::string podcast_extension_for_content_type(std::string_view content_type) {
    const auto semicolon = content_type.find(';');
    const auto mime = lowered(trimmed(content_type.substr(0, semicolon)));
    struct Entry { std::string_view type, extension; };
    static constexpr Entry map[] = {{"audio/mpeg", ".mp3"}, {"audio/mp3", ".mp3"},
                                    {"audio/mp4", ".m4a"},  {"audio/x-m4a", ".m4a"},
                                    {"audio/m4a", ".m4a"},  {"audio/aac", ".aac"},
                                    {"audio/x-m4b", ".m4b"}, {"audio/ogg", ".ogg"},
                                    {"audio/opus", ".opus"}, {"audio/flac", ".flac"},
                                    {"audio/wav", ".wav"},  {"audio/x-wav", ".wav"}};
    for (const auto& entry : map)
        if (mime == entry.type) return std::string(entry.extension);
    return {};
}

std::string podcast_safe_filename(const PodcastEpisode& episode, std::string_view feed_title) {
    auto extension = lowered(path_suffix(url_path(episode.audio_url)));
    bool known = false;
    for (const auto candidate : known_audio_extensions)
        if (extension == candidate) known = true;
    if (!known) extension = ".mp3"; // corrected later from the Content-Type
    // Human-readable first: "Show - Episode". Windows forbids <>:"/\|?* plus
    // control characters; word_only already maps those (and whitespace) to "_".
    // Slashes would create subdirectories, so they become "-" before sanitizing.
    auto dash = [](std::string value) {
        for (auto& ch : value)
            if (ch == '/' || ch == '\\') ch = '-';
        return value;
    };
    std::string base = trimmed(std::string(feed_title));
    const auto title = trimmed(episode.title);
    if (!title.empty()) {
        if (!base.empty()) base += " - ";
        base += title;
    }
    auto safe = base.empty() ? word_only(episode.guid) : word_only(dash(base));
    if (QString::fromStdString(safe).toUcs4().size() > 120) safe = sha256_hex(episode.guid).substr(0, 24);
    return safe + extension;
}

std::string podcast_download_identity(const PodcastEpisode& episode) {
    return sha256_hex(episode.guid + "\n" + episode.audio_url).substr(0, 32);
}

namespace {

struct HttpPage {
    int status = 0;
    std::string content_encoding, etag, last_modified, content_type, content_range;
    std::int64_t content_length = 0;
};

std::string header_text(const QNetworkReply* reply, const char* name) {
    return reply->rawHeader(name).toStdString();
}

HttpPage page_of(const QNetworkReply* reply) {
    HttpPage page;
    page.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    page.content_encoding = header_text(reply, "Content-Encoding");
    page.etag = header_text(reply, "ETag");
    page.last_modified = header_text(reply, "Last-Modified");
    page.content_type = header_text(reply, "Content-Type");
    page.content_range = header_text(reply, "Content-Range");
    page.content_length = number(header_text(reply, "Content-Length"));
    if (page.content_length < 0) page.content_length = 0;
    return page;
}

// requests: a strong ETag wins, otherwise Last-Modified decides.
std::string representation_validator(const HttpPage& page) {
    if (!page.etag.empty() && !page.etag.starts_with("W/")) return page.etag;
    return page.last_modified;
}

std::filesystem::path destination_for(const PodcastEpisode& episode, const std::filesystem::path& directory,
                                      const HttpPage& page, std::string_view feed_title) {
    auto destination = directory / path_from_utf8(podcast_safe_filename(episode, feed_title));
    if (auto extension = podcast_extension_for_content_type(page.content_type); !extension.empty()) {
        destination.replace_extension(extension); // Path.with_suffix
    }
    return destination;
}

// Same show+episode twice (re-published feed, duplicate titles): never
// overwrite, count up instead. Called only after the reuse check, so a finished
// transfer of the same episode still reuses its file.
inline std::filesystem::path unique_destination(const std::filesystem::path& wanted,
                                                const std::filesystem::path& directory) {
    const auto available = [](const std::filesystem::path& file) {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(file, error);
        if (status.type() == std::filesystem::file_type::not_found) return true;
        // Only a regular, empty placeholder may be replaced.
        return std::filesystem::is_regular_file(status) &&
               std::filesystem::file_size(file, error) == 0 && std::filesystem::remove(file, error);
    };
    if (available(wanted)) return wanted;
    const auto stem = wanted.stem();
    const auto extension = wanted.extension();
    for (int counter = 2; counter < 1000; ++counter) {
        auto candidate = directory / stem;
        candidate += " (" + std::to_string(counter) + ")";
        candidate += extension;
        if (available(candidate)) return candidate;
    }
    throw std::runtime_error("Kein freier Dateiname für die Podcast-Folge gefunden.");
}

} // namespace

DownloadResult download_local_episode(PodcastEpisode& episode, const std::filesystem::path& directory,
                                      const DownloadProgressCallback& progress, std::stop_token stop,
                                      const DownloadOptions& options, std::string_view feed_title) {
    if (episode.audio_url.empty()) throw std::runtime_error("Die Folge hat keine Downloadadresse.");
    std::error_code ignored;
    std::filesystem::create_directories(directory, ignored);

    const auto identity = podcast_download_identity(episode);
    const auto partial = directory / (".podsync-" + identity + ".part");
    const auto manifest = directory / (".podsync-" + identity + ".json");
    const auto temporary = directory / (".podsync-" + identity + ".tmp");
    for (const auto& path : {partial, manifest, temporary})
        if (std::filesystem::is_symlink(path, ignored))
            throw UserError("download/link-file", "Download-Zwischendatei ist eine Verknüpfung.");

    const auto saved_validator = read_manifest(manifest).validator;
    std::int64_t offset = 0;
    if (!saved_validator.empty() && std::filesystem::exists(partial, ignored))
        offset = static_cast<std::int64_t>(std::filesystem::file_size(partial, ignored));

    const auto cancelled = [&stop] {
        if (stop.stop_requested()) throw std::runtime_error("Abgebrochen");
    };

    // Retry once without a range when the representation changed or the server
    // cannot satisfy it: two versions of an episode are never concatenated.
    for (int attempt = 0; attempt < 2; ++attempt) {
        cancelled();
        QNetworkAccessManager manager;
        const auto target = QString::fromUtf8(episode.audio_url.data(),
                                              static_cast<int>(episode.audio_url.size()));
        QNetworkRequest request(target);
        request.setHeader(QNetworkRequest::UserAgentHeader, QString::fromStdString(options.user_agent));
        request.setRawHeader("Accept-Encoding", "identity");
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        request.setTransferTimeout(std::max(options.connect_timeout_ms, options.read_timeout_ms));
        if (offset > 0) {
            request.setRawHeader("Range", "bytes=" + QByteArray::number(static_cast<qlonglong>(offset)) + "-");
            request.setRawHeader("If-Range", QByteArray::fromStdString(saved_validator));
        }
        QNetworkReply* reply = manager.get(request);
        // Wake a stalled request immediately on Esc or shutdown, on its own Qt thread.
        std::stop_callback abort_request(stop, [reply] {
            QMetaObject::invokeMethod(reply, &QNetworkReply::abort, Qt::QueuedConnection);
        });

        std::ofstream output;
        std::filesystem::path destination;
        std::int64_t done = offset, total = 0;
        std::string failure, failure_status;
        bool retry = false, reuse = false, streaming = false, decided = false, timed_out = false;

        QEventLoop loop;
        QTimer deadline;
        deadline.setSingleShot(true);
        QObject::connect(&deadline, &QTimer::timeout, &loop, [&] { timed_out = true; reply->abort(); });
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);

        // Everything except the payload is decided once the headers are in.
        QObject::connect(reply, &QNetworkReply::metaDataChanged, &loop, [&] {
            if (decided) return;
            // From here the read timeout counts: a full episode may take minutes,
            // only silence is a failure (resumable_download.py: timeout=(15, 30)). It
            // also bounds a hanging redirect chain.
            deadline.start(options.read_timeout_ms);
            const auto page = page_of(reply);
            // A redirect arrives as its own response before the manager requests the new
            // location, so its 3xx must not decide the download: the response that carries
            // the payload does. (The reference downloads through requests, which follows
            // redirects as well; reporting "302" as the download answer was the bug.)
            if (page.status >= 300 && page.status < 400 && page.status != 304) return;
            decided = true;
            if (offset > 0 && page.status == 416) {
                offset = 0;
                retry = true;
                reply->abort();
                return;
            }
            if (page.status != 200 && page.status != 206) {
                failure = "Unerwartete Downloadantwort: " + std::to_string(page.status);
                failure_status = std::to_string(page.status);
                reply->abort();
                return;
            }
            // Some expired enclosures redirect to a sign-in or error page
            // served with HTTP 200. Never publish that page as an audio file.
            const auto mime = lowered(trimmed(page.content_type.substr(0, page.content_type.find(';'))));
            if (mime == "text/html" || mime == "application/xhtml+xml" || mime == "application/json") {
                failure = "Der Server hat keine Audiodatei geliefert.";
                reply->abort();
                return;
            }
            const auto encoding = lowered(page.content_encoding);
            if (!encoding.empty() && encoding != "identity") {
                failure = "Der Server liefert keine sicher fortsetzbare Dateiübertragung.";
                reply->abort();
                return;
            }
            const auto current_validator = representation_validator(page);
            total = page.content_length;
            if (page.status == 206) {
                const auto range = byte_range(page.content_range);
                if (!range || range->first != offset || range->last + 1 != range->complete) {
                    failure = "Ungültiger Fortsetzungsbereich vom Downloadserver.";
                    reply->abort();
                    return;
                }
                if (offset > 0 && current_validator != saved_validator) {
                    offset = 0;
                    retry = true;
                    reply->abort();
                    return;
                }
                total = range->complete;
            } else {
                offset = 0;
                done = 0;
            }
            destination = destination_for(episode, directory, page, feed_title);
            if (std::filesystem::is_symlink(destination, ignored)) {
                failure = "Die Zieldatei ist eine Verknüpfung.";
                reply->abort();
                return;
            }
            // A matching title and length alone do not identify a download.
            if (total > 0 && !episode.downloaded_path.empty() &&
                path_from_utf8(episode.downloaded_path) == destination &&
                std::filesystem::is_regular_file(destination, ignored) &&
                std::filesystem::file_size(destination, ignored) == static_cast<std::uintmax_t>(total)) {
                reuse = true;
                reply->abort();
                return;
            }
            // Truncate before publishing the validator, so an interrupted
            // restart cannot pair old bytes with a new ETag.
            output.open(partial, std::ios::binary | (offset > 0 ? std::ios::app : std::ios::trunc));
            if (!output) {
                failure = "Die Zieldatei kann nicht geschrieben werden.";
                reply->abort();
                return;
            }
            // A previous validator must never survive alongside new bytes.
            // Without a writable manifest the download can still finish, but
            // only when the old resume information can safely be discarded.
            if (!write_manifest(manifest, temporary, current_validator)) {
                std::error_code error;
                std::filesystem::remove(manifest, error);
                if (error) {
                    failure = "Die Download-Informationen konnten nicht aktualisiert werden.";
                    reply->abort();
                    return;
                }
            }
            streaming = true;
            if (progress) progress(done, total);
        });
        QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
            if (!streaming) return;
            // Every received chunk proves the transfer is alive; the clock restarts
            // so a long download is never cut off by a fixed total deadline.
            deadline.start(options.read_timeout_ms);
            const auto chunk = reply->readAll();
            if (chunk.isEmpty()) return;
            if (stop.stop_requested()) {
                failure = "Abgebrochen";
                reply->abort();
                return;
            }
            if (total > 0 && done + chunk.size() > total) {
                failure = "Die Downloadgröße stimmt nicht mit der Serverantwort überein.";
                reply->abort();
                return;
            }
            output.write(chunk.constData(), static_cast<std::streamsize>(chunk.size()));
            if (!output) {
                failure = "Die Zieldatei kann nicht geschrieben werden.";
                reply->abort();
                return;
            }
            done += chunk.size();
            if (progress) progress(done, total);
        });

        // The handshake gets the connect timeout; metaDataChanged/readyRead restart
        // the clock with the read timeout (see above).
        deadline.start(options.connect_timeout_ms);
        if (!reply->isFinished()) loop.exec();
        deadline.stop();
        if (streaming) {
            const auto rest = reply->readAll();
            if (!rest.isEmpty()) {
                if (total > 0 && done + rest.size() > total) {
                    if (failure.empty()) failure = "Die Downloadgröße stimmt nicht mit der Serverantwort überein.";
                } else {
                    output.write(rest.constData(), static_cast<std::streamsize>(rest.size()));
                    done += rest.size();
                    if (progress) progress(done, total);
                }
            }
        }
        const auto network_error = reply->error();
        const auto network_text = reply->errorString().toStdString();
        // The status the reply ended with: a redirect the manager refuses (a downgrade to
        // http) never produces a payload response, so this names what came instead.
        const auto final_status = page_of(reply).status;
        reply->deleteLater();

        if (failure.empty() && timed_out) failure = "Zeitüberschreitung beim Download.";
        if (failure.empty() && !streaming && !retry && !reuse) {
            if (network_error != QNetworkReply::NoError) {
                failure = network_text;
            } else {
                failure = "Unerwartete Downloadantwort: " + std::to_string(final_status);
                failure_status = std::to_string(final_status);
            }
        }
        if (!failure.empty()) {
            // A refused redirect ends here: the status names what came instead.
            if (!failure_status.empty())
                throw UserError("download/unexpected-response", failure, {failure_status});
            throw std::runtime_error(failure);
        }
        if (retry) continue;
        if (reuse) {
            episode.downloaded_path = qt_path(destination).toStdString();
            episode.status = std::string(podcast_status_downloaded);
            return DownloadResult{destination,
                                  static_cast<std::int64_t>(std::filesystem::file_size(destination, ignored)), true};
        }

        cancelled();
        output.flush();
        output.close();
        if (!output || std::filesystem::file_size(partial, ignored) != static_cast<std::uintmax_t>(done))
            throw std::runtime_error("Die Zieldatei kann nicht geschrieben werden.");
        // A broken chunked response has no Content-Length to check against.
        if (network_error != QNetworkReply::NoError || done == 0 || (total > 0 && done != total))
            throw UserError("download/incomplete",
                             "Der Download ist unvollständig und kann erneut fortgesetzt werden.");
        flush_file(partial);
        // Select the name after the transfer. QFile refuses to overwrite a file
        // that appeared between the last check and the rename.
        {
            static std::mutex publish_mutex;
            std::lock_guard lock(publish_mutex);
            destination = unique_destination(destination, directory);
            if (!QFile::rename(qt_path(partial), qt_path(destination)))
                throw std::runtime_error("Der Download konnte nicht abgeschlossen werden.");
        }
        std::filesystem::remove(manifest, ignored);
        episode.downloaded_path = qt_path(destination).toStdString();
        episode.status = std::string(podcast_status_downloaded);
        episode.size_bytes = static_cast<std::uint32_t>(std::min<std::int64_t>(done, 0xffffffff));
        return DownloadResult{destination, done, false};
    }
    throw UserError("download/server-changed",
                     "Der Server hat die Datei während des Downloads verändert. Bitte erneut versuchen.");
}

} // namespace deintunes::desktop::qt
