#include "replay.hpp"

#include "grades.hpp"
#include "path.hpp"

#include <bit>
#include <locale>
#include <sstream>
#include <stdexcept>

#include <sqlite3.h>

namespace dancing_ninja {
namespace {

constexpr int formatVersion = 1;
constexpr int chartVersion = 1;

using Statement = std::unique_ptr<sqlite3_stmt, int(*)(sqlite3_stmt*)>;

void check(sqlite3* db, int status)
{
    if (status != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
}

void execute(sqlite3* db, const char* sql)
{
    check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}

Statement prepare(sqlite3* db, const char* sql)
{
    sqlite3_stmt* statement{};
    const auto status = sqlite3_prepare_v2(db, sql, -1, &statement, nullptr);
    Statement prepared(statement, sqlite3_finalize);
    check(db, status);
    return prepared;
}

void bindValue(sqlite3_stmt* stmt, int index, std::int64_t value)
{
    check(sqlite3_db_handle(stmt), sqlite3_bind_int64(stmt, index, value));
}

void bindValue(sqlite3_stmt* stmt, int index, std::string_view value)
{
    check(sqlite3_db_handle(stmt),
          sqlite3_bind_text64(stmt, index, value.empty() ? "" : value.data(), value.size(), SQLITE_TRANSIENT, SQLITE_UTF8));
}

void bindFingerprint(sqlite3_stmt* stmt, int index, std::optional<std::uint64_t> value)
{
    if (value) bindValue(stmt, index, std::bit_cast<std::int64_t>(*value));
    else check(sqlite3_db_handle(stmt), sqlite3_bind_null(stmt, index));
}

void insert(sqlite3_stmt* stmt)
{
    if (sqlite3_step(stmt) != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(sqlite3_db_handle(stmt)));
}

std::string eventLog(const ReplayTrack& track)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    for (const auto& event : track.events) {
        out << event.at << ' ' << static_cast<int>(event.action);
        switch (event.action) {
        case ReplayAction::input:
        case ReplayAction::ignoredInput:
            out << ' ' << event.lane << ' ' << event.down << ' ' << event.rawDown
                << ' ' << static_cast<int>(event.source) << ' ' << event.elapsed;
            break;
        case ReplayAction::pause:
        case ReplayAction::resume:
            out << ' ' << event.elapsed;
            break;
        default: break;
        }
        out << '\n';
    }
    return out.str();
}

template<class Range, class Write>
void jsonArray(std::ostream& out, const Range& items, Write write)
{
    out << '[';
    const char* separator = "";
    for (const auto& item : items) {
        out << separator;
        write(item);
        separator = ",";
    }
    out << ']';
}

std::string judgmentLog(const ReplayTrack& track)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    const auto& judge = track.judge;
    const auto& result = judge.result();
    out << "{\"hits\":" << result.hits << ",\"misses\":" << result.misses
        << ",\"holds\":" << result.holds << ",\"dropped\":" << result.dropped
        << ",\"minesHit\":" << result.minesHit << ",\"combo\":" << result.combo
        << ",\"bestCombo\":" << result.bestCombo << ",\"points\":" << result.points
        << ",\"possible\":" << result.possible << ",\"life\":" << result.life << ",\"failedAt\":";
    if (const auto failedAt = judge.failedAt()) out << *failedAt;
    else out << "null";
    out << ",\"judgments\":";
    jsonArray(out, result.judgments, [&](int count) { out << count; });
    out << ",\"noteStates\":\"";
    for (std::size_t i = 0; i < track.chart.notes.size(); ++i) out << static_cast<int>(judge.state(i));
    out << "\",\"mines\":\"";
    for (std::size_t i = 0; i < track.chart.mines.size(); ++i) out << judge.mineHit(i);
    out << "\",\"taps\":";
    jsonArray(out, judge.taps(), [&](const JudgedTap& tap) {
        out << '[' << tap.at << ',' << tap.error << ',' << tap.lane << ',' << static_cast<int>(tap.judgment) << ']';
    });
    out << ",\"lifeChanges\":";
    jsonArray(out, judge.lifeChanges(), [&](const LifeChange& change) {
        out << '[' << change.at << ',' << change.level << ']';
    });
    out << ",\"comboSpans\":";
    jsonArray(out, judge.comboSpans(), [&](const ComboSpan& combo) {
        out << '[' << combo.start << ',' << combo.end << ',' << combo.count << ']';
    });
    out << '}';
    return out.str();
}

std::int64_t saveChart(sqlite3* db, const Chart& chart)
{
    const auto snapshot = serializeChart(chart);
    const auto fingerprint = std::bit_cast<std::int64_t>(chartFingerprint(0, chart));
    auto query = prepare(db, "SELECT id FROM replay_charts WHERE version=?1 AND fingerprint=?2 AND snapshot=?3");
    bindValue(query.get(), 1, chartVersion);
    bindValue(query.get(), 2, fingerprint);
    bindValue(query.get(), 3, snapshot);
    const auto status = sqlite3_step(query.get());
    if (status == SQLITE_ROW) return sqlite3_column_int64(query.get(), 0);
    if (status != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db));
    auto stmt = prepare(db, "INSERT INTO replay_charts (version, fingerprint, snapshot) VALUES (?1, ?2, ?3)");
    bindValue(stmt.get(), 1, chartVersion);
    bindValue(stmt.get(), 2, fingerprint);
    bindValue(stmt.get(), 3, snapshot);
    insert(stmt.get());
    return sqlite3_last_insert_rowid(db);
}

}  // namespace

std::vector<ReplayEvent> deserializeReplayEvents(std::string_view log)
{
    std::istringstream in{std::string(log)};
    in.imbue(std::locale::classic());
    std::vector<ReplayEvent> events;
    ReplayEvent event;
    int action{};
    while (in >> std::ws && !in.eof()) {
        event = {};
        if (!(in >> event.at >> action) || action < 0 || action > static_cast<int>(ReplayAction::resume))
            throw std::runtime_error("Invalid replay action");
        event.action = static_cast<ReplayAction>(action);
        if (event.action == ReplayAction::input || event.action == ReplayAction::ignoredInput) {
            int source{};
            if (!(in >> event.lane >> event.down >> event.rawDown >> source >> event.elapsed)
                || event.lane < 0 || event.lane >= 8 || source < 0 || source > static_cast<int>(ReplaySource::system))
                throw std::runtime_error("Invalid replay input");
            event.source = static_cast<ReplaySource>(source);
        } else if (event.action == ReplayAction::pause || event.action == ReplayAction::resume) {
            if (!(in >> event.elapsed)) throw std::runtime_error("Invalid replay pause");
        }
        events.push_back(event);
    }
    return events;
}

ReplayStore::ReplayStore(const std::filesystem::path& file)
    : db_(nullptr, sqlite3_close)
{
    sqlite3* db{};
    const auto opened = sqlite3_open(toUtf8(file).c_str(), &db);
    db_.reset(db);
    if (opened != SQLITE_OK) throw std::runtime_error("Cannot open replay database");
    check(db, sqlite3_busy_timeout(db, 3000));
    execute(db, "PRAGMA foreign_keys=ON;"
                "CREATE TABLE IF NOT EXISTS replay_plays ("
                "id INTEGER PRIMARY KEY, format_version INTEGER NOT NULL, scoring_version INTEGER NOT NULL,"
                "started_ms INTEGER NOT NULL, title TEXT NOT NULL, artist TEXT NOT NULL, pack TEXT NOT NULL,"
                "recording INTEGER, mode INTEGER NOT NULL, end_reason INTEGER NOT NULL, autoplay INTEGER NOT NULL,"
                "rate INTEGER NOT NULL, audio_offset_ms INTEGER NOT NULL, song_offset_ms INTEGER NOT NULL,"
                "start_us INTEGER NOT NULL, target_us INTEGER NOT NULL, end_us INTEGER NOT NULL,"
                "planned_end_us INTEGER NOT NULL, lesson TEXT NOT NULL);"
                "CREATE TABLE IF NOT EXISTS replay_charts ("
                "id INTEGER PRIMARY KEY, version INTEGER NOT NULL, fingerprint INTEGER NOT NULL, snapshot TEXT NOT NULL);"
                "CREATE INDEX IF NOT EXISTS replay_chart_lookup ON replay_charts (version, fingerprint);"
                "CREATE TABLE IF NOT EXISTS replay_tracks ("
                "play INTEGER NOT NULL REFERENCES replay_plays(id), pad INTEGER NOT NULL,"
                "chart INTEGER NOT NULL REFERENCES replay_charts(id), profile TEXT NOT NULL,"
                "source_style INTEGER NOT NULL, source_chart INTEGER, full_chart INTEGER NOT NULL,"
                "joined_us INTEGER NOT NULL, initial_fail_mode INTEGER NOT NULL, scroll_speed INTEGER NOT NULL,"
                "foot_guide INTEGER NOT NULL, score INTEGER NOT NULL, failed INTEGER NOT NULL,"
                "events TEXT NOT NULL, judgments TEXT NOT NULL, PRIMARY KEY(play, pad));"
                "CREATE INDEX IF NOT EXISTS replay_profile_lookup ON replay_tracks (profile, play);");
}

void ReplayStore::save(const ReplayPlay& play)
{
    auto* db = db_.get();
    const auto recording = play.song.music.empty() ? std::nullopt : recordingFingerprint(play.song.music);
    execute(db, "BEGIN IMMEDIATE");
    try {
        auto entry = prepare(db, "INSERT INTO replay_plays"
                                 " (format_version,scoring_version,started_ms,title,artist,pack,recording,mode,end_reason,"
                                 " autoplay,rate,audio_offset_ms,song_offset_ms,start_us,target_us,end_us,planned_end_us,lesson)"
                                 " VALUES (?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18)");
        bindValue(entry.get(), 1, formatVersion);
        bindValue(entry.get(), 2, Judge::scoringVersion);
        bindValue(entry.get(), 3, play.startedMs);
        bindValue(entry.get(), 4, play.song.title);
        bindValue(entry.get(), 5, play.song.artist);
        bindValue(entry.get(), 6, play.song.pack);
        bindFingerprint(entry.get(), 7, recording);
        bindValue(entry.get(), 8, static_cast<int>(play.mode));
        bindValue(entry.get(), 9, static_cast<int>(play.end));
        bindValue(entry.get(), 10, play.autoplay);
        bindValue(entry.get(), 11, play.rate);
        bindValue(entry.get(), 12, play.audioOffsetMs);
        bindValue(entry.get(), 13, play.songOffsetMs);
        bindValue(entry.get(), 14, play.start);
        bindValue(entry.get(), 15, play.target);
        bindValue(entry.get(), 16, play.endAt);
        bindValue(entry.get(), 17, play.plannedEnd);
        bindValue(entry.get(), 18, play.lesson);
        insert(entry.get());
        const auto id = sqlite3_last_insert_rowid(db);
        auto row = prepare(db, "INSERT INTO replay_tracks"
                               " (play,pad,chart,profile,source_style,source_chart,full_chart,joined_us,initial_fail_mode,"
                               " scroll_speed,foot_guide,score,failed,events,judgments)"
                               " VALUES (?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15)");
        for (const auto& track : play.tracks) {
            const auto chart = saveChart(db, track.chart);
            const auto source = recording && track.sourceChart
                ? std::optional{chartFingerprint(*recording, *track.sourceChart)} : std::nullopt;
            bindValue(row.get(), 1, id);
            bindValue(row.get(), 2, track.pad);
            bindValue(row.get(), 3, chart);
            bindValue(row.get(), 4, track.profile);
            bindValue(row.get(), 5, static_cast<int>(track.sourceStyle));
            bindFingerprint(row.get(), 6, source);
            bindValue(row.get(), 7, track.fullChart);
            bindValue(row.get(), 8, track.joinedAt);
            bindValue(row.get(), 9, static_cast<int>(track.initialFailMode));
            bindValue(row.get(), 10, track.scrollSpeed);
            bindValue(row.get(), 11, track.footGuide);
            bindValue(row.get(), 12, track.judge.result().arcadeScore);
            bindValue(row.get(), 13, track.judge.result().failed);
            bindValue(row.get(), 14, eventLog(track));
            bindValue(row.get(), 15, judgmentLog(track));
            insert(row.get());
            check(db, sqlite3_reset(row.get()));
        }
        execute(db, "COMMIT");
    } catch (...) {
        sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
        throw;
    }
}

}  // namespace dancing_ninja
