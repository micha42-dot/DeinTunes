// SPDX-License-Identifier: MIT
#include "host_index.hpp"
#include "host_index_fixture.hpp"
#include "deintunes/ipod/smart_evaluation.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <iostream>

using namespace deintunes::desktop;
using namespace deintunes::desktop::qt;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
std::filesystem::path path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}
QByteArray hash(const QString& file) { QFile input(file); require(input.open(QIODevice::ReadOnly), "Cannot hash index"); return QCryptographicHash::hash(input.readAll(), QCryptographicHash::Sha256); }
template<class F> void rejects(F operation, const char* message) { try { operation(); } catch (const std::exception&) { return; } throw std::runtime_error(message); }
void edit(const QString& file, const QString& sql) { host_fixture::Connection connection(file); QSqlQuery query(connection.database); host_fixture::sql(query, sql); }
LibraryLoadNotice terminal(LibraryReader& reader, std::uint64_t ticket) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) if (auto notice = reader.wait_notice(std::chrono::milliseconds(20))) {
        require(notice->ticket == ticket, "Stale PC worker result");
        if (notice->stage == LibraryLoadStage::ready || notice->stage == LibraryLoadStage::failed || notice->stage == LibraryLoadStage::cancelled) return *notice;
    }
    throw std::runtime_error("PC worker timed out");
}
QJsonObject dump(const LibrarySnapshot& source) {
    QJsonArray rows;
    for (const auto& row : source.tracks) rows.push_back(QJsonObject{{"id", static_cast<qint64>(row.id)}, {"category", static_cast<int>(row.category)},
        {"title", row.title ? QString::fromUtf8(row.title->data(), row.title->size()) : QString{}}, {"artist", row.artist ? QString::fromUtf8(row.artist->data(), row.artist->size()) : QString{}},
        {"duration_ms", static_cast<qint64>(row.duration_ms.value_or(0))}, {"added_mac", static_cast<qint64>(row.date_added_mac.value_or(0))}, {"released_mac", static_cast<qint64>(row.date_released_mac.value_or(0))}});
    return {{"host_index", source.host_index}, {"configuration", QString::fromStdString(source.configuration)}, {"tracks", rows}};
}
void checks() {
    QTemporaryDir temporary(QDir::tempPath() + "/deintunes-host-test-XXXXXX"); temporary.setAutoRemove(false);
    require(temporary.isValid() && QFileInfo(temporary.path()).dir().absolutePath() == QDir::tempPath(), "Invalid private host test directory");
    const auto file = temporary.path() + "/media-index.sqlite3";
    struct Cleanup { QString file, directory; ~Cleanup() { for (const auto& suffix : {"", "-wal", "-shm", "-journal"}) QFile::remove(file + suffix); QDir().rmdir(directory); } } cleanup{file, temporary.path()};
    host_fixture::write(file); const auto original = hash(file);
    const auto snapshot = read_host_index(path(file));
    require(snapshot->host_index && !snapshot->database && snapshot->configuration == "one" && snapshot->tracks.size() == 3, "PC index projection included stale cache entries");
    require(snapshot->tracks[0].local_path && snapshot->tracks[0].date_added_mac == 3782844800ULL && snapshot->tracks[1].category == MediaCategory::podcasts && snapshot->tracks[2].category == MediaCategory::audiobooks, "PC paths, timestamps or media types were lost");
    LibraryFilter filter; filter.search = "STRASSE";
    require(select_library(*snapshot, filter).size() == 3, "PC Unicode search differs from device search");
    require(hash(file) == original, "Read-only PC adapter changed the index");
    require(snapshot->tracks[0].smart_metadata == snapshot->tracks[1].smart_metadata,
            "Equivalent sparse metadata was duplicated");
    edit(file, "UPDATE tracks SET plays=id,metadata=json_set(metadata,'$.year',2000+id,'$.composer','Name '||id)");
    const auto distinct = read_host_index(path(file));
    for (const auto& track : distinct->tracks) {
        const auto& facts = *track.smart_metadata;
        require(facts.get(0x16) && std::get<std::uint64_t>(*facts.get(0x16)) == track.id &&
                facts.get(0x07) && std::get<std::uint64_t>(*facts.get(0x07)) == 2000 + track.id &&
                facts.get(0x12) && std::get<std::string>(*facts.get(0x12)) == "Name " + std::to_string(track.id),
                "A track inherited another track's play count, year or composer");
    }
    edit(file, "UPDATE tracks SET metadata=json_set(metadata,'$.path',replace(json_extract(metadata,'$.path'),"
               "'Straße 1.mp3','other/../Straße 1.mp3')) WHERE id=1");
    require(read_host_index(path(file))->tracks.size() == 3, "Equivalent paths must still normalize to the same file");
    edit(file, "UPDATE tracks SET metadata=json_set(metadata,'$.path',path||'.other') WHERE id=1");
    rejects([&] { read_host_index(path(file)); }, "Mismatched metadata path was accepted");
    edit(file, "UPDATE tracks SET metadata=json_set(metadata,'$.path',path) WHERE id=1");
    LibraryReader reader;
    auto loader = [](const auto& file, auto limits, auto stop) { return read_host_index(file, {}, limits, stop); };
    const auto ticket = reader.open_projected(path(file), loader);
    const auto notice = terminal(reader, ticket);
    require(notice.stage == LibraryLoadStage::ready && notice.snapshot->tracks.size() == 3, "PC worker did not deliver real index rows");
    std::stop_source stop; stop.request_stop(); rejects([&] { read_host_index(path(file), {}, {}, stop.get_token()); }, "PC adapter ignored cancellation");
    rejects([&] { read_host_index(path(file), {}, {16, 100}); }, "PC adapter ignored database size budget");
    rejects([&] { read_host_index(path(file), {}, {64 * 1024 * 1024, 2}); }, "PC adapter ignored track budget");
    edit(file, "INSERT INTO snapshots SELECT 'two',paths FROM snapshots WHERE configuration='one'");
    bool choice_required = false;
    try { read_host_index(path(file)); } catch (const LibrarySourceChoiceRequired& choice) { choice_required = choice.choices.size() == 2 && choice.choices[0].key == "one"; }
    require(choice_required, "Multiple historical scans were silently merged");
    const auto choice_notice = terminal(reader, reader.open_projected(path(file), loader));
    require(choice_notice.stage == LibraryLoadStage::failed && choice_notice.choices.size() == 2, "PC worker lost source choices");
    require(read_host_index(path(file), "two")->tracks.size() == 3, "Explicit PC collection failed");
    rejects([&] { read_host_index(path(file), "missing"); }, "Missing PC collection was silently replaced");
    edit(file, "UPDATE snapshots SET paths=json_insert(paths,'$[#]',json_extract(paths,'$[0]')) WHERE configuration='two'");
    rejects([&] { read_host_index(path(file), "two"); }, "Duplicate snapshot path was accepted");
    rejects([&] { read_host_index(path(file), "one"); }, "Malformed unselected snapshot escaped validation");
    edit(file, "DELETE FROM snapshots WHERE configuration='two'");
    edit(file, "UPDATE tracks SET metadata='{}' WHERE id=4");
    require(read_host_index(path(file))->tracks.size() == 3, "Unreferenced stale metadata broke the active PC collection");
    edit(file, "UPDATE tracks SET metadata='[]' WHERE id=1"); rejects([&] { read_host_index(path(file)); }, "Malformed active PC track was accepted");
    edit(file, "DELETE FROM tracks WHERE id=1"); rejects([&] { read_host_index(path(file)); }, "Incomplete PC collection was reported as successful");
    // An exclusive writer must fail promptly, not block the UI worker for minutes.
    {
        host_fixture::Connection lock(file); QSqlQuery query(lock.database); host_fixture::sql(query, "BEGIN EXCLUSIVE");
        const auto started = std::chrono::steady_clock::now();
        rejects([&] { read_host_index(path(file)); }, "Locked PC index was accepted");
        require(std::chrono::steady_clock::now() - started < std::chrono::seconds(2), "Locked PC index waited too long");
        host_fixture::sql(query, "ROLLBACK");
    }
    edit(file, "DROP TABLE snapshots; "); // one statement per exec
    rejects([&] { read_host_index(path(file)); }, "Unrecognized index schema was accepted");
    require(!QSqlDatabase::connectionNames().size(), "Host adapter leaked SQL connections");
}
}
int main(int argc, char** argv) {
    QCoreApplication application(argc, argv);
    try {
        if (argc >= 3 && QByteArray(argv[1]) == "--dump") {
            const auto source = read_host_index(path(application.arguments()[2]), argc >= 4 ? argv[3] : "");
            std::cout << QJsonDocument(dump(*source)).toJson(QJsonDocument::Compact).constData() << '\n'; return 0;
        }
        checks(); std::cout << "Validated read-only PC snapshots, cache membership, Unicode, choices, budgets, cancellation and lock failures\n"; return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
