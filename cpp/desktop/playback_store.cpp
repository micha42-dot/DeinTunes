// SPDX-License-Identifier: MIT
#include "playback_store.hpp"
#include <QDir>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QUuid>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>
#include <stdexcept>

namespace deintunes::desktop::qt {
namespace {

QString q_text(const std::filesystem::path& path) {
#ifdef _WIN32
    return QString::fromStdWString(path.native());
#else
    return QString::fromUtf8(path.native());
#endif
}

std::filesystem::path fs_path(const QString& value) {
#ifdef _WIN32
    return std::filesystem::path(value.toStdWString());
#else
    return std::filesystem::path(value.toUtf8().constData());
#endif
}

std::string utf8_of(const QString& value) { return value.toUtf8().toStdString(); }

// Paths are keyed as UTF-8; normcase lowercases and uses backslashes on Windows.
std::string path_text(const std::filesystem::path& path) {
    const auto bytes = path.u8string();
    std::string text(bytes.begin(), bytes.end());
    for (auto& ch : text) {
        if (ch == '/') ch = '\\';
        else ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return text;
}

void fail(const QSqlQuery& query, const char* what) {
    throw std::runtime_error(std::string(what) + ": " + utf8_of(query.lastError().text()));
}

} // namespace

std::filesystem::path playback_database_path() {
    // Same rule as the PC index: a portable data directory wins, otherwise the
    // per-user iOpenPod folder.
    const auto portable = qEnvironmentVariable("PODSYNC_NATIVE_DATA_DIR");
    const auto directory = portable.isEmpty() ? QDir::homePath() + "/iOpenPod/library"
                                              : portable + "/data/library";
    return fs_path(directory) / "playback.sqlite3";
}

struct PlaybackStore::Impl {
    QString name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase database = QSqlDatabase::addDatabase("QSQLITE", name);
    ~Impl() {
        database.close();
        database = {};
        QSqlDatabase::removeDatabase(name);
    }
};

PlaybackStore::PlaybackStore(std::filesystem::path path)
    : path_(std::move(path)), impl_(std::make_unique<Impl>()) {
    std::error_code error;
    std::filesystem::create_directories(path_.parent_path(), error);
    impl_->database.setDatabaseName(q_text(path_));
    impl_->database.setConnectOptions("QSQLITE_BUSY_TIMEOUT=500");
    if (!impl_->database.open())
        throw std::runtime_error("Cannot open the playback database: " +
                                 utf8_of(impl_->database.lastError().text()));
    QSqlQuery query(impl_->database);
    // WAL keeps the journal writes out of the long metadata index writes.
    if (!query.exec("PRAGMA journal_mode=WAL")) fail(query, "Cannot enable WAL for the playback database");
    if (!query.exec("CREATE TABLE IF NOT EXISTS playback ("
                    "path TEXT PRIMARY KEY, position INTEGER NOT NULL, duration INTEGER NOT NULL, "
                    "listened REAL NOT NULL, plays INTEGER NOT NULL DEFAULT 0, "
                    "last_played INTEGER NOT NULL DEFAULT 0)"))
        fail(query, "Cannot create the playback table");
}

PlaybackStore::~PlaybackStore() = default;

std::string PlaybackStore::key(const std::filesystem::path& path) {
    std::error_code error;
    auto absolute = std::filesystem::absolute(path, error);
    if (error) {
        error.clear();
        absolute = path;
    }
    return path_text(absolute.lexically_normal());
}

PlaybackState PlaybackStore::playback_state(const std::filesystem::path& path) const {
    QSqlQuery query(impl_->database);
    query.prepare("SELECT position,duration,listened FROM playback WHERE path=?");
    query.addBindValue(QString::fromStdString(key(path)));
    if (!query.exec()) fail(query, "Cannot read the playback state");
    PlaybackState state;
    if (query.next()) {
        state.position = query.value(0).toLongLong();
        state.duration = query.value(1).toLongLong();
        state.listened = query.value(2).toDouble();
    }
    return state;
}

void PlaybackStore::save_playback(const std::filesystem::path& path, std::int64_t position,
                                  std::int64_t duration, double listened, bool completed) {
    QSqlQuery query(impl_->database);
    // The retained upsert: the checkpoint is replaced, plays accumulate and the
    // later timestamp wins.
    query.prepare("INSERT INTO playback (path,position,duration,listened,plays,last_played) "
                  "VALUES(?,?,?,?,?,?) ON CONFLICT(path) DO UPDATE SET "
                  "position=excluded.position,duration=excluded.duration,listened=excluded.listened,"
                  "plays=playback.plays+excluded.plays,"
                  "last_played=MAX(playback.last_played,excluded.last_played)");
    query.addBindValue(QString::fromStdString(key(path)));
    query.addBindValue(static_cast<qint64>(position));
    query.addBindValue(static_cast<qint64>(duration));
    query.addBindValue(listened);
    query.addBindValue(static_cast<qint64>(completed ? 1 : 0));
    query.addBindValue(static_cast<qint64>(completed ? std::time(nullptr) : 0));
    if (!query.exec()) fail(query, "Cannot store the playback state");
}

std::map<std::string, std::pair<std::int64_t, std::int64_t>> PlaybackStore::facts() const {
    QSqlQuery query(impl_->database);
    if (!query.exec("SELECT path,plays,last_played FROM playback")) fail(query, "Cannot read the playback facts");
    std::map<std::string, std::pair<std::int64_t, std::int64_t>> result;
    while (query.next())
        result.emplace(query.value(0).toString().toStdString(),
                       std::make_pair(query.value(1).toLongLong(), query.value(2).toLongLong()));
    return result;
}

PlaybackJournal::PlaybackJournal(PlaybackStore& store, Clock clock)
    : store_(store), clock_(clock ? std::move(clock) : [] {
          return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
      }) {}

double PlaybackJournal::now() const { return clock_(); }

std::int64_t PlaybackJournal::start(const std::filesystem::path& path, bool resume) {
    flush();
    const auto state = store_.playback_state(path);
    path_ = path;
    position_ = resume ? state.position : 0;
    listened_ = resume ? state.listened : 0.0;
    duration_ = state.duration;
    // Closing just as the device reaches the end can save an EOF checkpoint
    // before the next timer tick would have finished the track.
    if (position_ < 0 || (duration_ > 0 && position_ >= duration_)) {
        position_ = 0;
        listened_ = 0.0;
    }
    finished_ = false;
    last_tick_ = saved_at_ = now();
    return position_;
}

void PlaybackJournal::seek(std::int64_t position) {
    position_ = std::max<std::int64_t>(0, position);
    last_tick_ = now();
}

void PlaybackJournal::update(std::int64_t position, std::int64_t duration, bool playing) {
    if (finished_) return;
    const auto moment = now();
    // Only forward progress the wall clock can explain counts as listening;
    // seeking or a stalled player must not inflate the value.
    const auto elapsed = std::max(0.0, (moment - last_tick_) * 1000.0);
    const auto delta = static_cast<double>(position - position_);
    if (playing && delta > 0 && delta <= elapsed + 1500.0) listened_ += std::min(delta, elapsed);
    position_ = std::max<std::int64_t>(0, position);
    duration_ = std::max<std::int64_t>(0, duration);
    last_tick_ = moment;
    if (moment - saved_at_ >= 10.0) flush();
}

bool PlaybackJournal::finish() {
    if (path_.empty() || finished_) return false;
    const auto complete =
        duration_ > 0 && listened_ >= std::min(30000.0, static_cast<double>(duration_) / 2.0);
    store_.save_playback(path_, 0, duration_, 0.0, complete);
    finished_ = true;
    position_ = 0;
    listened_ = 0.0;
    return complete;
}

void PlaybackJournal::flush() {
    if (!path_.empty() && !finished_) {
        // A locked database should not stall every subsequent UI timer tick.
        saved_at_ = now();
        store_.save_playback(path_, position_, duration_, listened_);
    }
}

void PlaybackJournal::stop() {
    flush();
    path_.clear();
}

} // namespace deintunes::desktop::qt
