#include "grades.hpp"
#include "path.hpp"

#include <algorithm>
#include <bit>
#include <fstream>
#include <stdexcept>
#include <string_view>

#include <sqlite3.h>

namespace dancing_ninja {
namespace {

struct Fingerprint {
    std::uint64_t value{14695981039346656037ull};

    void bytes(std::string_view data)
    {
        for (unsigned char byte : data) {
            value ^= byte;
            value *= 1099511628211ull;
        }
    }

    void number(std::uint64_t number)
    {
        for (int shift = 0; shift < 64; shift += 8) {
            value ^= (number >> shift) & 0xff;
            value *= 1099511628211ull;
        }
    }
};

}  // namespace

std::optional<std::uint64_t> recordingFingerprint(const std::filesystem::path& music)
{
    std::ifstream input(music, std::ios::binary | std::ios::ate);
    const auto length = static_cast<std::streamoff>(input.tellg());
    if (length < 0) return {};
    Fingerprint hash;
    hash.number(length);
    // Bound reads during song browsing, even for a large recording.
    std::array<char, 4096> block{};
    const auto sample = std::min<std::streamoff>(length, block.size());
    for (const auto at : {std::streamoff{}, (length - sample) / 2, length - sample}) {
        input.seekg(at);
        if (!input.read(block.data(), sample)) return {};
        hash.bytes({block.data(), static_cast<std::size_t>(sample)});
        if (sample == length) break;
    }
    return hash.value;
}

std::uint64_t chartFingerprint(std::uint64_t recording, const Chart& chart)
{
    Fingerprint hash;
    // This prefix is part of the saved grade key. Keep it stable across the rename.
    hash.bytes("ddring-chart-v1");
    hash.number(recording);
    hash.number(static_cast<int>(chart.style));
    hash.number(chart.difficulty.size());
    hash.bytes(chart.difficulty);
    hash.number(chart.notes.size());
    for (const auto& note : chart.notes) {
        hash.number(note.at);
        hash.number(note.ends);
        hash.number(note.lane);
        hash.number(note.holdTicks.size());
        for (const auto tick : note.holdTicks) hash.number(tick);
    }
    hash.number(chart.freezes.size());
    for (const auto& freeze : chart.freezes) {
        hash.number(freeze.at);
        hash.number(freeze.ends);
    }
    hash.number(chart.tempo.size());
    for (const auto& tempo : chart.tempo) {
        hash.number(tempo.scrollAt);
        hash.number(std::bit_cast<std::uint64_t>(tempo.bpm));
    }
    if (!chart.mines.empty()) {
        hash.bytes("mines");
        hash.number(chart.mines.size());
        for (const auto& mine : chart.mines) {
            hash.number(mine.at);
            hash.number(mine.lane);
        }
    }
    for (std::size_t i = 0; i < chart.notes.size(); ++i) {
        if (!chart.notes[i].roll) continue;
        hash.bytes("roll");
        hash.number(i);
    }
    return hash.value;
}

SongRecords::SongRecords(const std::filesystem::path& file)
    : db_(nullptr, sqlite3_close), find_(nullptr, sqlite3_finalize), record_(nullptr, sqlite3_finalize),
      findOffset_(nullptr, sqlite3_finalize), saveOffset_(nullptr, sqlite3_finalize),
      findFavorites_(nullptr, sqlite3_finalize), toggleFavorite_(nullptr, sqlite3_finalize),
      findLessons_(nullptr, sqlite3_finalize), recordLesson_(nullptr, sqlite3_finalize),
      findLearningUnlocks_(nullptr, sqlite3_finalize), unlockLearningColumn_(nullptr, sqlite3_finalize)
{
    sqlite3* db{};
    const int opened = sqlite3_open(toUtf8(file).c_str(), &db);
    db_.reset(db);
    if (opened != SQLITE_OK) throw std::runtime_error("Cannot open song records database");
    sqlite3_busy_timeout(db, 3000);
    if (sqlite3_exec(db, "CREATE TABLE IF NOT EXISTS profile_best_grades ("
        "profile TEXT NOT NULL, chart INTEGER NOT NULL, score INTEGER NOT NULL, failed INTEGER NOT NULL, "
        "PRIMARY KEY (profile, chart));"
        "CREATE TABLE IF NOT EXISTS song_offsets (recording INTEGER PRIMARY KEY, offset_ms INTEGER NOT NULL);"
        "CREATE TABLE IF NOT EXISTS profile_song_favorites ("
        "profile TEXT NOT NULL, recording INTEGER NOT NULL, favorite INTEGER NOT NULL, "
        "PRIMARY KEY (profile, recording));"
        "CREATE TABLE IF NOT EXISTS profile_lessons ("
        "profile TEXT NOT NULL, lesson TEXT NOT NULL, score INTEGER NOT NULL, passed INTEGER NOT NULL, "
        "PRIMARY KEY (profile, lesson));"
        "CREATE TABLE IF NOT EXISTS profile_lesson_unlocks ("
        "profile TEXT NOT NULL, lesson TEXT NOT NULL, "
        "PRIMARY KEY (profile, lesson))",
        nullptr, nullptr, nullptr) != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
    preserveLearningColumnAccess();
    find_ = prepare("SELECT score, failed FROM profile_best_grades WHERE profile=?1 AND chart=?2");
    record_ = prepare("INSERT INTO profile_best_grades VALUES (?1, ?2, ?3, ?4) "
        "ON CONFLICT(profile, chart) DO UPDATE SET score=excluded.score, failed=excluded.failed "
        "WHERE excluded.failed < profile_best_grades.failed OR "
        "(excluded.failed = profile_best_grades.failed AND excluded.score > profile_best_grades.score)");
    findOffset_ = prepare("SELECT offset_ms FROM song_offsets WHERE recording=?1");
    saveOffset_ = prepare("INSERT INTO song_offsets (recording, offset_ms) VALUES (?1, ?2) "
                          "ON CONFLICT(recording) DO UPDATE SET offset_ms=excluded.offset_ms");
    findFavorites_ = prepare("SELECT recording FROM profile_song_favorites WHERE profile=?1 AND favorite=1");
    toggleFavorite_ = prepare("INSERT INTO profile_song_favorites (profile, recording, favorite) VALUES (?1, ?2, 1) "
                              "ON CONFLICT(profile, recording) DO UPDATE SET favorite=1-favorite");
    findLessons_ = prepare("SELECT lesson, score, passed FROM profile_lessons WHERE profile=?1");
    recordLesson_ = prepare("INSERT INTO profile_lessons (profile, lesson, score, passed) VALUES (?1, ?2, ?3, ?4) "
                            "ON CONFLICT(profile, lesson) DO UPDATE SET "
                            "score=max(profile_lessons.score, excluded.score), "
                            "passed=max(profile_lessons.passed, excluded.passed)");
    // The same table stores legacy lesson IDs and namespaced column IDs.
    findLearningUnlocks_ = prepare("SELECT lesson FROM profile_lesson_unlocks WHERE profile=?1");
    unlockLearningColumn_ = prepare("INSERT INTO profile_lesson_unlocks (profile, lesson) VALUES (?1, ?2) "
                                    "ON CONFLICT(profile, lesson) DO NOTHING");
}

SongRecords::Statement SongRecords::prepare(const char* sql)
{
    sqlite3_stmt* statement{};
    if (sqlite3_prepare_v2(db_.get(), sql, -1, &statement, nullptr) != SQLITE_OK)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
    return Statement(statement, sqlite3_finalize);
}

void SongRecords::preserveLearningColumnAccess()
{
    auto* db = db_.get();
    {
        const auto version = prepare("PRAGMA user_version");
        if (sqlite3_step(version.get()) != SQLITE_ROW) throw std::runtime_error(sqlite3_errmsg(db));
        if (sqlite3_column_int(version.get(), 0) != 0) return;
    }
    // Remember columns that were earned before On the beat and Beginner gained timing lessons.
    constexpr auto migration =
        "BEGIN IMMEDIATE;"
        "INSERT OR IGNORE INTO profile_lesson_unlocks (profile, lesson) "
        "SELECT profile, 'column:getting-started' FROM profile_lessons "
        "WHERE lesson='first-song' AND passed=1 AND (SELECT user_version FROM pragma_user_version)=0;"
        "INSERT OR IGNORE INTO profile_lesson_unlocks (profile, lesson) "
        "SELECT profile, 'column:intermediate' FROM profile_lessons "
        "WHERE lesson IN ('side-to-side','forward-and-back','quarter-combos','eighths') AND passed=1 "
        "AND (SELECT user_version FROM pragma_user_version)=0 GROUP BY profile HAVING count(*)=4;"
        "PRAGMA user_version=1;"
        "COMMIT;";
    if (sqlite3_exec(db, migration, nullptr, nullptr, nullptr) != SQLITE_OK) {
        const std::string error = sqlite3_errmsg(db);
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw std::runtime_error(error);
    }
}

std::optional<Result> SongRecords::find(std::string_view profile, std::uint64_t chart)
{
    auto* statement = find_.get();
    sqlite3_bind_text(statement, 1, profile.data(), static_cast<int>(profile.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement, 2, std::bit_cast<std::int64_t>(chart));
    const int status = sqlite3_step(statement);
    std::optional<Result> best;
    if (status == SQLITE_ROW) {
        best.emplace();
        best->arcadeScore = sqlite3_column_int(statement, 0);
        best->failed = sqlite3_column_int(statement, 1) != 0;
    }
    sqlite3_reset(statement);
    if (status != SQLITE_ROW && status != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_.get()));
    return best;
}

void SongRecords::record(std::string_view profile, std::uint64_t chart, const Result& result)
{
    auto* statement = record_.get();
    sqlite3_bind_text(statement, 1, profile.data(), static_cast<int>(profile.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement, 2, std::bit_cast<std::int64_t>(chart));
    sqlite3_bind_int(statement, 3, result.arcadeScore);
    sqlite3_bind_int(statement, 4, result.failed);
    const int status = sqlite3_step(statement);
    if (sqlite3_reset(statement) != SQLITE_OK || status != SQLITE_DONE)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
}

int SongRecords::songOffset(std::uint64_t recording)
{
    auto* statement = findOffset_.get();
    sqlite3_bind_int64(statement, 1, std::bit_cast<std::int64_t>(recording));
    const int status = sqlite3_step(statement);
    const auto offset = status == SQLITE_ROW ? sqlite3_column_int64(statement, 0) : 0;
    sqlite3_reset(statement);
    if (status != SQLITE_ROW && status != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db_.get()));
    return static_cast<int>(std::clamp<std::int64_t>(offset, -songOffsetLimit, songOffsetLimit));
}

void SongRecords::saveSongOffset(std::uint64_t recording, int milliseconds)
{
    if (milliseconds < -songOffsetLimit || milliseconds > songOffsetLimit)
        throw std::out_of_range("Song offset is out of range");
    auto* statement = saveOffset_.get();
    sqlite3_bind_int64(statement, 1, std::bit_cast<std::int64_t>(recording));
    sqlite3_bind_int(statement, 2, milliseconds);
    const int status = sqlite3_step(statement);
    if (sqlite3_reset(statement) != SQLITE_OK || status != SQLITE_DONE)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
}

FavoriteRecordings SongRecords::favorites(std::string_view profile)
{
    auto* statement = findFavorites_.get();
    sqlite3_bind_text(statement, 1, profile.data(), static_cast<int>(profile.size()), SQLITE_TRANSIENT);
    FavoriteRecordings result;
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW)
        result.insert(std::bit_cast<std::uint64_t>(sqlite3_column_int64(statement, 0)));
    if (sqlite3_reset(statement) != SQLITE_OK || status != SQLITE_DONE)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
    return result;
}

void SongRecords::toggleFavorite(std::string_view profile, std::uint64_t recording)
{
    auto* statement = toggleFavorite_.get();
    sqlite3_bind_text(statement, 1, profile.data(), static_cast<int>(profile.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int64(statement, 2, std::bit_cast<std::int64_t>(recording));
    const int status = sqlite3_step(statement);
    if (sqlite3_reset(statement) != SQLITE_OK || status != SQLITE_DONE)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
}

LearningProgress SongRecords::learningProgress(std::string_view profile)
{
    auto* statement = findLessons_.get();
    sqlite3_bind_text(statement, 1, profile.data(), static_cast<int>(profile.size()), SQLITE_TRANSIENT);
    LearningProgress progress;
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW) {
        const auto* lesson = reinterpret_cast<const char*>(sqlite3_column_text(statement, 0));
        progress.emplace(lesson, LessonResult{sqlite3_column_int(statement, 1), sqlite3_column_int(statement, 2) != 0});
    }
    if (sqlite3_reset(statement) != SQLITE_OK || status != SQLITE_DONE)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
    return progress;
}

void SongRecords::recordLesson(std::string_view profile, std::string_view lesson, LessonResult result)
{
    auto* statement = recordLesson_.get();
    sqlite3_bind_text(statement, 1, profile.data(), static_cast<int>(profile.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, lesson.data(), static_cast<int>(lesson.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int(statement, 3, result.score);
    sqlite3_bind_int(statement, 4, result.passed);
    const int status = sqlite3_step(statement);
    if (sqlite3_reset(statement) != SQLITE_OK || status != SQLITE_DONE)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
}

LearningUnlocks SongRecords::learningUnlocks(std::string_view profile)
{
    auto* statement = findLearningUnlocks_.get();
    sqlite3_bind_text(statement, 1, profile.data(), static_cast<int>(profile.size()), SQLITE_TRANSIENT);
    LearningUnlocks unlocks;
    int status;
    while ((status = sqlite3_step(statement)) == SQLITE_ROW)
        unlocks.emplace(reinterpret_cast<const char*>(sqlite3_column_text(statement, 0)));
    if (sqlite3_reset(statement) != SQLITE_OK || status != SQLITE_DONE)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
    return unlocks;
}

void SongRecords::unlockLearningColumn(std::string_view profile, int column)
{
    const auto id = learningColumns.at(column).id;
    auto* statement = unlockLearningColumn_.get();
    sqlite3_bind_text(statement, 1, profile.data(), static_cast<int>(profile.size()), SQLITE_TRANSIENT);
    sqlite3_bind_text(statement, 2, id.data(), static_cast<int>(id.size()), SQLITE_TRANSIENT);
    const int status = sqlite3_step(statement);
    if (sqlite3_reset(statement) != SQLITE_OK || status != SQLITE_DONE)
        throw std::runtime_error(sqlite3_errmsg(db_.get()));
}

}  // namespace dancing_ninja
