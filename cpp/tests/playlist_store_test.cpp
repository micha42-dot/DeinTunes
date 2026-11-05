// SPDX-License-Identifier: MIT
// Local playlist store: the reference's SQLite schema, payload round trip, id
// range and deletion (application/local_playlists.py:29-52).
#include "playlist_store.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace deintunes::desktop::qt;

namespace {

void require(bool value, const std::string& message) {
    if (!value) throw std::runtime_error(message);
}

std::string payload_of(const QString& title, const QStringList& paths,
                       const QJsonObject& extra = {}) {
    QJsonObject object{{"Title", title}, {"local_paths", QJsonArray::fromStringList(paths)},
                       {"sort_order", 1}};
    for (auto it = extra.begin(); it != extra.end(); ++it) object.insert(it.key(), it.value());
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact)).toStdString();
}

// Leaves a database behind for the Python readback of the parity harness.
void write_database(const std::filesystem::path& path) {
    PlaylistStore store(path);
    std::string error;
    require(store.open(error), "cannot open " + path.string() + ": " + error);
    const auto first = store.save(payload_of("Urlaub 2026", {"D:/Musik/eins.mp3", "D:/Musik/zwei.mp3"}), error);
    require(first != 0, "cannot store the first playlist: " + error);
    const auto second = store.save(payload_of("Podcasts", {"D:/Podcasts/folge.mp3"},
                                              QJsonObject{{"local_order", "longest"}}),
                                   error);
    require(second != 0, "cannot store the second playlist: " + error);
    std::cout << first << ' ' << second << '\n';
}

// Prints the stored playlists as JSON lines, so the harness can compare them.
void dump_database(const std::filesystem::path& path) {
    PlaylistStore store(path);
    std::string error;
    require(store.open(error), "cannot open " + path.string() + ": " + error);
    for (const auto& playlist : store.all()) {
        QJsonObject row{{"id", QJsonValue(static_cast<qint64>(playlist.id))},
                        {"title", QString::fromStdString(playlist.title)},
                        {"payload", QString::fromStdString(playlist.payload)}};
        std::cout << QJsonDocument(row).toJson(QJsonDocument::Compact).constData() << '\n';
    }
}
void checks() {
    const auto root = QDir::tempPath() + "/deintunes-playlists";
    QDir(root).removeRecursively();
    QDir().mkpath(root);
    const auto file = root.toStdString() + "/nested/playlists.sqlite3";

    // ── The id rule of local_playlists.py:42. ──
    const auto id = new_playlist_id();
    require(id > 0 && (id & (std::int64_t{1} << 61)) != 0, "a new id misses the reference marker bit");
    require(id < (std::int64_t{1} << 62), "a new id exceeds the reference range");
    require(new_playlist_id() != id, "two ids are identical");

    // ── An empty store starts without rows and creates its directory. ──
    PlaylistStore store(file);
    std::string error;
    require(store.open(error), "cannot open the store: " + error);
    require(store.opened() && store.all().empty(), "a fresh store already has playlists");

    // ── A payload without id gets one, and unknown keys survive. ──
    const auto first = store.save(payload_of("Urlaub 2026", {"D:/Musik/eins.mp3"},
                                             QJsonObject{{"local_order", "longest"}}),
                                  error);
    require(first != 0 && error.empty(), "saving failed: " + error);
    {
        const auto stored = store.all();
        require(stored.size() == 1 && stored[0].id == first, "the playlist was not stored");
        require(stored[0].title == "Urlaub 2026", "the title was not stored");
        const auto document = QJsonDocument::fromJson(QByteArray::fromStdString(stored[0].payload)).object();
        require(document.value("playlist_id").toInteger() == first, "the payload misses its id");
        require(document.value("local_order").toString() == "longest", "an unknown key was dropped");
        require(document.value("local_paths").toArray().size() == 1, "the paths were not stored");
    }

    // ── A payload without id is always a new playlist, ordered by id. ──
    const auto second = store.save(payload_of("Podcasts", {}), error);
    require(second != 0 && second != first, "the second playlist got no own id");
    {
        const auto stored = store.all();
        require(stored.size() == 2, "the second playlist is missing");
        require(stored[0].id < stored[1].id, "the rows are not ordered by id");
    }
    const auto third = store.save(payload_of("Urlaub 2026 (neu)", {}), error);
    require(third != 0 && third != first && third != second, "a third payload reused an id");
    require(store.all().size() == 3, "the third playlist is missing");

    // ── Saving an existing id replaces that row only. ──
    {
        auto update = payload_of("Umbenannt", {});
        auto document = QJsonDocument::fromJson(QByteArray::fromStdString(update)).object();
        document.insert("playlist_id", QJsonValue(static_cast<qint64>(second)));
        update = QString::fromUtf8(QJsonDocument(document).toJson(QJsonDocument::Compact)).toStdString();
        require(store.save(update, error) == second, "an existing id was not reused");
        const auto stored = store.all();
        require(stored.size() == 3, "an update created a row");
        for (const auto& playlist : stored)
            if (playlist.id == second) require(playlist.title == "Umbenannt", "the update did not stick");
    }

    // ── Deleting removes exactly one row. ──
    require(store.remove(first, error), "deleting failed: " + error);
    {
        const auto stored = store.all();
        require(stored.size() == 2, "deleting removed the wrong number of rows");
        for (const auto& playlist : stored) require(playlist.id != first, "the deleted row is still there");
    }

    // ── The store persists across a reopen. ──
    store.close();
    require(!store.opened(), "close left the store open");
    PlaylistStore again(file);
    require(again.open(error), "cannot reopen the store: " + error);
    require(again.all().size() == 2, "the playlists did not survive the reopen");

    // ── Refusals: broken payload and a store that was never opened. ──
    require(again.save("not json", error) == 0 && !error.empty(), "a broken payload was accepted");
    PlaylistStore closed(file);
    require(closed.save(payload_of("x", {}), error) == 0, "a closed store accepted a payload");
    require(!closed.remove(1, error) && !error.empty(), "a closed store accepted a delete");

    QDir(root).removeRecursively();
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    try {
        if (argc == 3 && std::string(argv[1]) == "--write-database") {
            write_database(argv[2]);
            return 0;
        }
        if (argc == 3 && std::string(argv[1]) == "--dump") {
            dump_database(argv[2]);
            return 0;
        }
        checks();
        std::cout << "Validated the local playlist store: schema, payloads, id range and deletion\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

