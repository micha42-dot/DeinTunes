// SPDX-License-Identifier: MIT
// Checks the resumable episode download against a local HTTP server that can
// misbehave in every way the reference was written for.
// Reference: podcasts/resumable_download.py.
#include "podcast_download.hpp"
#include <QCoreApplication>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUuid>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace deintunes::desktop::qt;
namespace fs = std::filesystem;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::string read_all(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

void write_file(const fs::path& file, const std::string& content) {
    std::ofstream output(file, std::ios::binary | std::ios::trunc);
    output.write(content.data(), static_cast<std::streamsize>(content.size()));
}

// Minimal HTTP/1.0 responder with the switches the reference reacts to.
class LocalServer : public QTcpServer {
public:
    struct Response {
        QByteArray body;
        QByteArray etag = "\"v1\"";
        QByteArray last_modified = "Mon, 05 Feb 2024 10:00:00 GMT";
        QByteArray content_type = "audio/mpeg";
        QByteArray content_encoding;
        bool supports_ranges = true;
        bool ignore_if_range = false;
        bool reject_ranges = false;  // answer a range with 416
        int status = 200;
        int truncate_at = -1;        // announce more bytes than are sent
        // Answer every path except this one with a 302 to it (a redirecting host).
        QByteArray redirect_to;
    } response;

    int requests = 0;
    int redirects = 0;
    QString last_range, last_if_range;

    LocalServer() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (auto* socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { serve(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    QString url() const { return QStringLiteral("http://127.0.0.1:%1/episode.mp3").arg(serverPort()); }

private:
    void serve(QTcpSocket* socket) {
        const auto request = socket->property("pending").toByteArray() + socket->readAll();
        if (!request.contains("\r\n\r\n")) {
            socket->setProperty("pending", request);
            return;
        }
        ++requests;
        QByteArray range, if_range;
        for (const auto& line : QString::fromUtf8(request).split(QStringLiteral("\r\n"))) {
            if (line.startsWith(QStringLiteral("Range:"), Qt::CaseInsensitive))
                range = line.mid(6).trimmed().toLatin1();
            if (line.startsWith(QStringLiteral("If-Range:"), Qt::CaseInsensitive))
                if_range = line.mid(9).trimmed().toLatin1();
        }
        last_range = QString::fromLatin1(range);
        last_if_range = QString::fromLatin1(if_range);

        // The requested path of the request line ("GET /episode.mp3 HTTP/1.0").
        const auto request_line = QString::fromUtf8(request).section(QStringLiteral("\r\n"), 0, 0);
        const auto path = request_line.section(QLatin1Char(' '), 1, 1);
        if (!response.redirect_to.isEmpty() &&
            path != QString::fromLatin1(response.redirect_to)) {
            // A redirecting host answers with a 302 and no payload; the client has to ask
            // the new location (Qt follows same-scheme redirects, the reference's requests
            // library does the same).
            ++redirects;
            socket->write("HTTP/1.0 302 Found\r\nLocation: " + response.redirect_to +
                          "\r\nContent-Length: 0\r\n\r\n");
            socket->flush();
            socket->disconnectFromHost();
            return;
        }

        int status = response.status;
        qint64 first = 0;
        const qint64 size = response.body.size();
        qint64 last = size - 1;
        bool partial = false;
        if (status == 200 && !range.isEmpty() && range.startsWith("bytes=")) {
            const auto text = std::string(range.constData() + 6);
            const auto dash = text.find('-');
            first = dash == std::string::npos || dash == 0 ? -1 : std::stoll(text.substr(0, dash));
            if (response.reject_ranges) {
                status = 416;
            } else if (response.supports_ranges && first >= 0 && first < size &&
                       (response.ignore_if_range || if_range == response.etag)) {
                last = size - 1;
                partial = true;
                status = 206;
            }
        }
        if (status == 200) first = 0; // A mismatched If-Range restarts from byte zero.
        if (status == 206 && first > last) status = 416;

        QByteArray head = "HTTP/1.0 " + QByteArray::number(status) + (status == 206 ? " Partial Content\r\n"
                                                                                   : status == 416 ? " Range Not Satisfiable\r\n"
                                                                                                   : " OK\r\n");
        QByteArray payload;
        if (status == 200 || status == 206) {
            payload = response.body.mid(static_cast<int>(first), static_cast<int>(last - first + 1));
            if (response.truncate_at >= 0) payload.truncate(response.truncate_at);
        }
        head += "Content-Type: " + response.content_type + "\r\n";
        head += "Etag: " + response.etag + "\r\n";
        if (!response.last_modified.isEmpty()) head += "Last-Modified: " + response.last_modified + "\r\n";
        if (!response.content_encoding.isEmpty()) head += "Content-Encoding: " + response.content_encoding + "\r\n";
        if (response.supports_ranges) head += "Accept-Ranges: bytes\r\n";
        if (status == 206 || status == 416)
            head += "Content-Range: bytes " + QByteArray::number(first) + "-" + QByteArray::number(last) + "/" +
                    QByteArray::number(size) + "\r\n";
        head += "Content-Length: " + QByteArray::number(status == 416 ? 0 : last - first + 1) + "\r\n\r\n";
        socket->write(head);
        socket->write(payload);
        socket->flush();
        socket->disconnectFromHost();
    }
};

std::string payload_of(std::size_t size) {
    std::string bytes(size, '\0');
    for (std::size_t index = 0; index < size; ++index) bytes[index] = static_cast<char>('a' + index % 26);
    return bytes;
}

void naming_checks() {
    require(podcast_extension_for_content_type("audio/mpeg; charset=UTF-8") == ".mp3", "MIME parameters were not cut");
    require(podcast_extension_for_content_type("AUDIO/MP4") == ".m4a", "The MIME type is not matched case insensitively");
    require(podcast_extension_for_content_type("audio/x-wav") == ".wav", "audio/x-wav is not mapped");
    require(podcast_extension_for_content_type("text/html").empty(), "An unknown type must map to nothing");
    require(podcast_extension_for_content_type("").empty(), "An absent type must map to nothing");
    require(podcast_extension_for_content_type("audio/x-m4b") == ".m4b", "audio/x-m4b is not mapped");

    PodcastEpisode episode;
    episode.guid = "ep-1";
    episode.audio_url = "https://example.invalid/ep-1.mp3";
    require(podcast_safe_filename(episode) == "ep-1.mp3", "The simple GUID name is wrong");
    episode.title = "Erste Folge";
    require(podcast_safe_filename(episode, "Tagesschau") == "Tagesschau_-_Erste_Folge.mp3",
            "Show and episode titles must name the file");
    episode.title.clear();
    require(podcast_safe_filename(episode) == "ep-1.mp3", "Empty titles must keep the GUID name");
    require(podcast_download_identity(episode) == "98e0037a07c78e3652f98013c88c5de3", "The identity is wrong");

    episode.guid = "Titel: äöü / Folge #2?";
    episode.title.clear();
    episode.audio_url = "https://h/a/b%20c.M4A?x=1";
    require(podcast_safe_filename(episode) == "Titel__äöü___Folge__2_.m4a",
            "Unsafe characters or the URL extension are handled wrongly");
    require(podcast_download_identity(episode) == "d13adece78f292c7ab6f6132d1e216c9", "The identity is not UTF-8 exact");

    episode.title = "Folge/2: Test?";
    require(podcast_safe_filename(episode, "Show/Name") == "Show-Name_-_Folge-2__Test_.m4a",
            "Slashes must not create subdirectories");

    episode.guid = std::string(130, 'x');
    episode.title = std::string(130, 'y');
    episode.audio_url = "https://h/a.php";
    require(podcast_safe_filename(episode, "Show") == "3afbb132863c57f08bdc3220.mp3",
            "A long name must fall back to its hash without a known extension");

    episode.guid = "ep.4";
    episode.title.clear();
    episode.audio_url.clear();
    require(podcast_safe_filename(episode) == "ep.4.mp3", "The fallback extension is wrong");
}

fs::path fresh_directory(const fs::path& base, const std::string& name) {
    const auto directory = base / name;
    std::error_code ignored;
    fs::remove_all(directory, ignored);
    fs::create_directories(directory);
    return directory;
}

std::string manifest_text(const std::string& validator) {
    QJsonObject object;
    object.insert(QStringLiteral("validator"), QString::fromStdString(validator));
    return QJsonDocument(object).toJson(QJsonDocument::Compact).toStdString();
}

void download_checks(const fs::path& base) {
    LocalServer server;
    require(server.listen(QHostAddress::LocalHost), "The test server could not listen");
    const auto payload = payload_of(20000);
    server.response.body = QByteArray(payload.data(), static_cast<int>(payload.size()));

    // ── fresh transfer ───────────────────────────────────────────────────
    auto directory = fresh_directory(base, "fresh");
    PodcastEpisode episode;
    episode.guid = "ep-1";
    episode.title = "Erste Folge";
    episode.audio_url = server.url().toStdString();
    std::vector<std::int64_t> received;
    const auto result = download_local_episode(episode, directory,
                                               [&](std::int64_t done, std::int64_t) { received.push_back(done); },
                                               {}, {}, "Tagesschau");
    require(!result.reused_existing_file, "A first transfer must not claim a reused file");
    require(result.size_bytes == static_cast<std::int64_t>(payload.size()), "The reported size is wrong");
    require(read_all(result.path) == payload, "The downloaded bytes differ");
    require(result.path.filename() == fs::path("Tagesschau_-_Erste_Folge.mp3"), "The file was not named after show and episode");
    require(episode.status == std::string(podcast_status_downloaded), "The episode status was not updated");
    require(episode.downloaded_path == result.path.string(), "The episode path was not updated");
    require(episode.size_bytes == payload.size(), "The episode size was not updated");
    require(!received.empty() && received.front() == 0 &&
                received.back() == static_cast<std::int64_t>(payload.size()),
            "Progress was not reported from zero to the full size");
    const auto identity = podcast_download_identity(episode);
    require(!fs::exists(directory / (".podsync-" + identity + ".part")),
            "The partial file survived a finished transfer");
    require(!fs::exists(directory / (".podsync-" + identity + ".json")),
            "The resume manifest survived a finished transfer");

    // ── same show+episode twice: never overwrite, count up ─────────────
    // A foreign same-named file must not be reused, even with the same length.
    {
        auto collision_dir = fresh_directory(base, "collision");
        const auto original = collision_dir / u8"Hörspiel_-_Grüße_aus_東京.mp3";
        const std::string foreign(payload.size(), 'x');
        write_file(original, foreign);
        PodcastEpisode duplicate;
        duplicate.guid = "ep-1-again";
        duplicate.title = "Grüße aus 東京";
        duplicate.audio_url = server.url().toStdString();
        const auto second = download_local_episode(duplicate, collision_dir, {}, {}, {}, "Hörspiel");
        require(second.path.filename() == fs::path(u8"Hörspiel_-_Grüße_aus_東京 (2).mp3"),
                "A duplicate name must count up instead of overwriting");
        require(QString::fromStdString(duplicate.downloaded_path) == QString::fromStdU16String(second.path.u16string()),
                "The persisted UTF-8 download path differs from the actual file");
        require(read_all(second.path) == payload, "The duplicate bytes differ");
        require(read_all(original) == foreign,
                "The foreign file must survive untouched");
    }

    // A second writer can claim the final name while audio is still arriving.
    {
        const auto folder = fresh_directory(base, "late-collision");
        const auto claimed = folder / "late.mp3";
        PodcastEpisode late;
        late.guid = "late";
        late.audio_url = server.url().toStdString();
        const auto saved = download_local_episode(late, folder, [&](std::int64_t done, std::int64_t) {
            if (done == 0) write_file(claimed, "other file");
        });
        require(read_all(claimed) == "other file" && saved.path == folder / "late (2).mp3" &&
                    read_all(saved.path) == payload, "A new file was overwritten during download");
    }

    // ── a 302 redirect is followed ───────────────────────────────────────
    // Podcast hosts redirect episode addresses (http→https, CDN); the reference downloads
    // through requests, which follows them. The redirect answer must not decide the
    // download - it used to end with "Unerwartete Downloadantwort: 302".
    auto redirect_directory = fresh_directory(base, "redirect");
    PodcastEpisode redirected;
    redirected.guid = "ep-redirect";
    redirected.audio_url = server.url().toStdString();
    server.response.redirect_to = "/moved.mp3";
    const auto redirects_before = server.redirects;
    const auto redirected_result = download_local_episode(redirected, redirect_directory);
    server.response.redirect_to.clear();
    require(server.redirects == redirects_before + 1,
            "The redirect answer was accepted as the download instead of being followed");
    require(!redirected_result.reused_existing_file &&
                read_all(redirected_result.path) == payload,
            "The redirected download does not carry the whole payload");
    require(redirected.status == std::string(podcast_status_downloaded) &&
                redirected.size_bytes == payload.size(),
            "The redirected download did not update the episode");

    // An existing file is reused instead of transferring again.
    const auto requests_before = server.requests;
    const auto again = download_local_episode(episode, directory, {}, {}, {}, "Tagesschau");
    require(again.reused_existing_file && read_all(again.path) == payload, "An existing file must be reused");
    require(server.requests == requests_before + 1, "Reusing a file still costs exactly one request");

    // ── resume with a matching validator ─────────────────────────────────
    directory = fresh_directory(base, "resume");
    PodcastEpisode resumed;
    resumed.guid = "ep-2";
    resumed.audio_url = server.url().toStdString();
    const auto resumed_identity = podcast_download_identity(resumed);
    write_file(directory / (".podsync-" + resumed_identity + ".part"), payload.substr(0, 5000));
    write_file(directory / (".podsync-" + resumed_identity + ".json"), manifest_text("\"v1\""));
    server.last_range.clear();
    const auto resumed_result = download_local_episode(resumed, directory);
    require(server.last_range == QStringLiteral("bytes=5000-"),
            "The transfer was not resumed at the size of the partial file");
    require(read_all(resumed_result.path) == payload, "The resumed file is not byte identical");
    require(resumed.size_bytes == payload.size(), "The resumed size is wrong");
    require(!fs::exists(directory / (".podsync-" + resumed_identity + ".part")),
            "The partial file survived the resume");

    // ── a changed representation restarts the transfer ───────────────────
    directory = fresh_directory(base, "changed");
    PodcastEpisode changed;
    changed.guid = "ep-3";
    changed.audio_url = server.url().toStdString();
    const auto changed_identity = podcast_download_identity(changed);
    write_file(directory / (".podsync-" + changed_identity + ".part"), payload.substr(0, 5000));
    write_file(directory / (".podsync-" + changed_identity + ".json"), manifest_text("\"old\""));
    server.response.ignore_if_range = true;
    server.response.etag = "\"new\"";
    const auto before_change = server.requests;
    const auto changed_result = download_local_episode(changed, directory);
    require(server.requests == before_change + 2, "A changed representation must cost a second request");
    require(read_all(changed_result.path) == payload, "The restart did not produce the whole file");
    server.response.etag = "\"v1\"";
    server.response.ignore_if_range = false;

    // ── 416 restarts without a range ─────────────────────────────────────
    directory = fresh_directory(base, "range-not-satisfiable");
    PodcastEpisode rejected;
    rejected.guid = "ep-4";
    rejected.audio_url = server.url().toStdString();
    const auto rejected_identity = podcast_download_identity(rejected);
    write_file(directory / (".podsync-" + rejected_identity + ".part"), payload.substr(0, 5000));
    write_file(directory / (".podsync-" + rejected_identity + ".json"), manifest_text("\"v1\""));
    server.response.reject_ranges = true;
    const auto before_416 = server.requests;
    const auto rejected_result = download_local_episode(rejected, directory);
    require(server.requests == before_416 + 2, "A 416 must cost a second request");
    require(server.last_range.isEmpty(), "The retry must not send a range again");
    require(read_all(rejected_result.path) == payload, "The 416 retry did not produce the whole file");
    server.response.reject_ranges = false;

    // ── refusals keep the reference messages ─────────────────────────────
    const auto expect_error = [&base](PodcastEpisode& target, const char* name, const std::string& message) {
        const auto where = fresh_directory(base, name);
        std::string actual;
        try {
            download_local_episode(target, where);
        } catch (const std::runtime_error& error) {
            actual = error.what();
        }
        require(actual == message, "Expected \"" + message + "\", got \"" + actual + "\"");
    };

    PodcastEpisode unusable;
    unusable.guid = "ep-5";
    unusable.audio_url = server.url().toStdString();
    server.response.content_encoding = "gzip";
    expect_error(unusable, "encoding", "Der Server liefert keine sicher fortsetzbare Dateiübertragung.");
    server.response.content_encoding.clear();

    server.response.content_type = "Text/HTML; charset=utf-8";
    expect_error(unusable, "expired", "Der Server hat keine Audiodatei geliefert.");
    require(unusable.downloaded_path.empty() && !fs::exists(base / "expired" / "ep-5.mp3"),
            "An HTML error page became a downloaded episode");
    server.response.content_type = "audio/mpeg";

    server.response.truncate_at = 5000;
    expect_error(unusable, "truncated", "Der Download ist unvollständig und kann erneut fortgesetzt werden.");
    // A restart after a changed ETag must not leave the old validator next
    // to the new partial file when the manifest cannot be updated.
    {
        const auto folder = fresh_directory(base, "manifest-failure");
        const auto prefix = ".podsync-" + podcast_download_identity(unusable);
        write_file(folder / (prefix + ".part"), "old payload");
        write_file(folder / (prefix + ".json"), manifest_text("\"old\""));
        fs::create_directory(folder / (prefix + ".tmp"));
        bool failed = false;
        try {
            download_local_episode(unusable, folder);
        } catch (const std::runtime_error&) {
            failed = true;
        }
        require(failed && !fs::exists(folder / (prefix + ".json")) &&
                    read_all(folder / (prefix + ".part")) == payload.substr(0, 5000),
                "The old ETag survived a restart with different partial bytes");
    }
    server.response.truncate_at = -1;

    server.response.status = 404;
    expect_error(unusable, "missing", "Unerwartete Downloadantwort: 404");
    server.response.status = 200;

    PodcastEpisode addressless;
    addressless.guid = "ep-6";
    expect_error(addressless, "addressless", "Die Folge hat keine Downloadadresse.");

    std::stop_source cancel;
    cancel.request_stop();
    PodcastEpisode stopping;
    stopping.guid = "ep-7";
    stopping.audio_url = server.url().toStdString();
    const auto cancelled_directory = fresh_directory(base, "cancelled");
    std::string cancelled_message;
    try {
        download_local_episode(stopping, cancelled_directory, {}, cancel.get_token());
    } catch (const std::runtime_error& error) {
        cancelled_message = error.what();
    }
    require(cancelled_message == "Abgebrochen", "A cancelled token must stop before the request");

    // An empty target file is refilled instead of being reused.
    directory = fresh_directory(base, "empty-target");
    PodcastEpisode blank;
    blank.guid = "ep-1";
    blank.audio_url = server.url().toStdString();
    write_file(directory / "ep-1.mp3", "");
    const auto filled = download_local_episode(blank, directory);
    require(!filled.reused_existing_file && read_all(filled.path) == payload,
            "An empty target must be refilled");
}

void print(const QJsonObject& row) {
    std::cout << QJsonDocument(row).toJson(QJsonDocument::Compact).toStdString() << '\n';
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    const QByteArray mode = argc >= 2 ? QByteArray(argv[1]) : QByteArray{};

    // Probe lines for the reference parity harness, one JSON answer each.
    if (mode == "--probe") {
        std::string line;
        while (std::getline(std::cin, line)) {
            const auto separator = line.find('\t');
            if (separator == std::string::npos) continue;
            const auto kind = line.substr(0, separator);
            const auto rest = line.substr(separator + 1);
            if (kind == "ext") {
                print(QJsonObject{{"ext", QString::fromStdString(podcast_extension_for_content_type(rest))}});
            } else if (kind == "name") {
                const auto second = rest.find('\t');
                const auto third = second == std::string::npos ? std::string::npos : rest.find('\t', second + 1);
                const auto fourth = third == std::string::npos ? std::string::npos : rest.find('\t', third + 1);
                PodcastEpisode episode;
                episode.guid = second == std::string::npos ? rest : rest.substr(0, second);
                std::string feed;
                if (second != std::string::npos) {
                    episode.title = third == std::string::npos ? rest.substr(second + 1) : rest.substr(second + 1, third - second - 1);
                    if (third != std::string::npos) {
                        feed = fourth == std::string::npos ? rest.substr(third + 1) : rest.substr(third + 1, fourth - third - 1);
                        if (fourth != std::string::npos) episode.audio_url = rest.substr(fourth + 1);
                    }
                }
                print(QJsonObject{{"filename", QString::fromStdString(podcast_safe_filename(episode, feed))},
                                  {"identity", QString::fromStdString(podcast_download_identity(episode))}});
            }
        }
        return 0;
    }
    if (mode == "--download" && argc >= 5) {
        PodcastEpisode episode;
        episode.guid = argv[4];
        if (argc >= 6) episode.title = argv[5];
        std::string feed;
        if (argc >= 7) feed = argv[6];
        episode.audio_url = argv[2];
        try {
            const auto result = download_local_episode(episode, fs::path(argv[3]), {}, {}, {}, feed);
            print(QJsonObject{{"ok", true},
                              {"name", QString::fromStdString(result.path.filename().string())},
                              {"size", static_cast<qint64>(result.size_bytes)},
                              {"reused", result.reused_existing_file},
                              {"status", QString::fromStdString(episode.status)},
                              {"episode_size", static_cast<qint64>(episode.size_bytes)}});
            return 0;
        } catch (const std::exception& error) {
            print(QJsonObject{{"ok", false}, {"error", QString::fromStdString(error.what())}});
            return 1;
        }
    }

    try {
        const auto base = fs::temp_directory_path() / ("deintunes-download-tests-" + QUuid::createUuid().toString().toStdString());
        fs::create_directories(base);
        naming_checks();
        download_checks(base);
        std::error_code ignored;
        fs::remove_all(base, ignored);
        std::cout << "Validated episode downloads: naming, redirects, resume, changed "
                     "representation, 416 and refusals\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
