#include "calibration.hpp"
#include "chart.hpp"
#include "frame_timing.hpp"
#include "grades.hpp"
#include "judge.hpp"
#include "learning.hpp"
#include "menu_input.hpp"
#include "menu_motion.hpp"
#include "scroll_speed.hpp"
#include "replay.hpp"
#include "session.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <stdexcept>

#include <sqlite3.h>

namespace {

using namespace dancing_ninja;
namespace fs = std::filesystem;

void expect(bool valid, const char* message)
{
    if (!valid) throw std::runtime_error(message);
}

void write(const fs::path& path, const char* value)
{
    std::ofstream output(path);
    output << value;
    expect(static_cast<bool>(output), "write fixture");
}

class Temp {
public:
    Temp()
        : path(fs::temp_directory_path() / ("dancing-ninja-test-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count())))
    {
        fs::create_directory(path);
    }
    ~Temp() { std::error_code ignored; fs::remove_all(path, ignored); }
    fs::path path;
};

void importTest()
{
    Temp temp;
    const auto song = temp.path / "Songs" / "Test Pack" / "Song";
    const auto invalid = song.parent_path() / "Invalid";
    fs::create_directories(song);
    fs::create_directory(invalid);
    write(song / "audio.ogg", "");
    write(song / "movie.avi", "");
    write(song / "jacket.png", "");
    write(song / "banner.JPG", "");
    write(song / "chart.ssc", R"(
#TITLE:Test Song;
#MUSIC:AUDIO.ogg;
#JACKET:JACKET.png;
#BANNER:banner.jpg;
#BACKGROUND:../cover.png;
#SAMPLESTART:1.625;
#SAMPLELENGTH:3.2;
#OFFSET:-0.250;
#BPMS:0=120,4=240;
#STOPS:4=0.5;
#DELAYS:4=0.125;
#BGCHANGES:4=movie.avi=1.25=0=0=1;
#NOTEDATA:;
#STEPSTYPE:dance-single;
#DIFFICULTY:Easy;
#METER:4;
#NOTES:
1000
0200
0011
0300
,
1000
0001
0000
1000
;
#NOTEDATA:;
#STEPSTYPE:dance-single;
#DIFFICULTY:Hard;
#METER:8;
#SCROLLS:0=2;
#NOTES:
1000
;
)");
    write(song / "chart.sm", R"(
#TITLE:Fallback;
#MUSIC:audio.ogg;
#BPMS:0=120;
#NOTES:dance-single::Beginner:1:0,0,0,0,0:
1000
;
)");
    write(invalid / "chart.sm", "#TITLE:Invalid;#MUSIC:../Song/audio.ogg;#BPMS:0=120;"
        "#NOTES:dance-single::Easy:3:0,0,0,0,0:\n1000;");
    const auto cache = temp.path / "cache.db";
    const auto library = loadLibrary(temp.path / "Songs", cache);
    expect(library.songs.size() == 1 && library.parsed == 2, "library imports SSC and isolates invalid media path");
    const auto& loaded = library.songs.front();
    expect(loaded.pack == "Test Pack" && loaded.title == "Test Song", "pack identity and SSC precedence");
    expect(loaded.charts.size() == 1 && loaded.charts.front().meter == 4, "unsupported timing rejected per chart");
    expect(loaded.videoStart == 2'375'000 && loaded.videoRate == 1.25, "video timing");
    expect(loaded.sampleStart == 1'625'000 && loaded.sampleLength == 3'200'000
               && !loaded.previewArtwork[0].empty() && fs::equivalent(loaded.previewArtwork[0], song / "jacket.png")
               && !loaded.previewArtwork[1].empty() && fs::equivalent(loaded.previewArtwork[1], song / "banner.JPG")
               && loaded.previewArtwork[2].empty(),
           "sample timing and artwork resolve in tag preference order within the song folder");
    const auto& n = loaded.charts.front().notes;
    expect(n.size() == 7 && n[0].at == 250'000, "chart notes and offset");
    expect(n[1].ends == 1'750'000 && n[1].at == 750'000, "hold matching");
    expect(n[1].holdTicks == std::vector<Microseconds>{1'250'000}, "hold countdown follows quarter beats");
    expect(n[4].at == 2'375'000 && n[5].at == 3'125'000, "stop and delay boundary");
    const auto& freezes = loaded.charts.front().freezes;
    expect(freezes.size() == 1 && freezes[0].at == 2'250'000 && freezes[0].ends == 2'875'000
               && freezes[0].quarter == 250'000
               && scrollingTime(freezes, 2'400'000) == scrollingTime(freezes, 2'750'000)
               && scrollingTime(freezes, 3'125'000) == 2'500'000,
           "mixed stop and delay freeze the scroll clock at the tempo change");
    const auto warm = loadLibrary(temp.path / "Songs", cache);
    expect(warm.parsed == 0 && warm.reused == 2 && warm.songs.front().charts.front().notes[5].at == n[5].at,
           "warm reuse");
    expect(warm.songs.front().sampleStart == loaded.sampleStart && warm.songs.front().sampleLength == loaded.sampleLength
               && warm.songs.front().previewArtwork == loaded.previewArtwork, "preview metadata survives warm import");
    write(song / "chart-bg.png", "");
    const auto withBackground = loadLibrary(temp.path / "Songs", cache);
    expect(withBackground.reused == 2
               && withBackground.songs.front().previewArtwork[1] == loaded.previewArtwork[1]
               && withBackground.songs.front().previewArtwork.back() == fs::canonical(song / "chart-bg.png"),
           "find a local background alongside tagged artwork on warm import");
    const auto& warmChart = warm.songs.front().charts.front();
    expect(warmChart.freezes.front().ends == freezes.front().ends && warmChart.notes[1].holdTicks == n[1].holdTicks,
           "stop and hold timing survive warm import");
    auto slower = warmChart;
    slower.tempo.push_back({2'750'000, 6, 240});
    slower.tempo.push_back({3'250'000, 8, 90});
    const auto spans = chartTimeline(slower, 0, 5'000'000);
    expect(spans.size() == 4 && spans[0].start == 0 && spans[0].end == 2'250'000 && spans[0].bpm == 120
               && spans[1].start == 2'250'000 && spans[1].end == 2'875'000 && spans[1].bpm == 0
               && spans[2].start == 2'875'000 && spans[2].end == 3'875'000 && spans[2].bpm == 240
               && spans[3].start == 3'875'000 && spans[3].end == 5'000'000 && spans[3].bpm == 90,
           "timeline uses audio-time boundaries and applies a new BPM after a stop on the same beat");
    const auto excerpt = chartTimeline(slower, 2'500'000, 3'000'000);
    expect(excerpt.size() == 2 && excerpt[0].start == 2'500'000 && excerpt[0].bpm == 0
               && excerpt[1].end == 3'000'000 && excerpt[1].bpm == 240,
           "practice timeline clips a stall at the excerpt boundary");
    const auto incoming = stallCountdown(warmChart, 250'000, 5'000'000);
    const auto paused = stallCountdown(warmChart, 2'250'000, 5'000'000);
    const auto resuming = stallCountdown(warmChart, 2'625'000, 5'000'000);
    expect(!stallCountdown(warmChart, -500'000, 5'000'000)
               && incoming && !incoming->resuming && incoming->beats == 4
               && paused && paused->resuming && paused->beats == 3
               && resuming && resuming->resuming && resuming->beats == 1
               && !stallCountdown(warmChart, 2'875'000, 5'000'000),
           "stall countdown switches from chart beats to resume beats and clears at the end");
    const auto& stop = warmChart.freezes.front();
    expect(stallBeatsRemaining(stop, 250'000) == 3
               && stallBeatsRemaining(stop, 2'375'000) == 2
               && stallBeatsRemaining(stop, 2'625'000) == 1
               && stallBeatsRemaining(stop, 2'875'000) == 0
               && stallBeatsRemaining(stop, 3'000'000) == 0,
           "note-field stall marker shows the full duration on approach and counts down to zero");
    const TimingFreeze roundedStop{0, 1'200'000, 199'913};
    expect(stallBeatsRemaining(roundedStop, 0) == 6
               && stallBeatsRemaining(roundedStop, roundedStop.ends - 1) == 1,
           "rounded simfile timing does not add an almost empty beat to the countdown");
    slower.freezes.push_back({3'875'000, 4'100'000, 666'667});
    const auto beforeFirst = stallCountdown(slower, 2'000'000, 5'000'000);
    const auto afterFirst = stallCountdown(slower, 2'875'000, 5'000'000);
    expect(beforeFirst && beforeFirst->beats == 1
               && afterFirst && !afterFirst->resuming && afterFirst->beats == 4,
           "countdown prioritizes the nearest stall and then follows the new tempo");
    auto changing = warmChart;
    changing.tempo = {{0, 0, 60}, {4'000'000, 4, 120}};
    changing.freezes = {{5'000'000, 5'800'000, 500'000}};
    const auto fiveBeats = stallCountdown(changing, 1'000'000, 9'000'000);
    expect(!stallCountdown(changing, 0, 9'000'000) && fiveBeats && fiveBeats->beats == 5,
           "five-quarter warning spans a tempo change instead of subtracting seconds");
    const auto beat = [&](Microseconds at) { return beatAtSongTime(warmChart, at); };
    expect(beat(0) == -0.5 && beat(750'000) == 1 && beat(2'400'000) == 4 && beat(2'750'000) == 4
               && beat(3'125'000) == 5,
           "cached beat animation respects negative lead-in, delays, stops, and BPM changes");
    Chart slowdown;
    slowdown.tempo = {{0, 0, 300}, {2'000'000, 10, 60}, {3'000'000, 11, 300}};
    slowdown.freezes = {{3'000'000, 4'200'000, 200'000}};
    expect(beatAtSongTime(slowdown, 1'000'000) == 5 && beatAtSongTime(slowdown, 2'500'000) == 10.5
               && beatAtSongTime(slowdown, 3'100'000) == 11 && beatAtSongTime(slowdown, 4'100'000) == 11
               && beatAtSongTime(slowdown, 4'400'000) == 12,
           "arrow travel clock slows before a stop, stays still during it, and resumes at the new tempo");
    write(song / "chart.ssc", "#TITLE:Malformed;");
    const auto fallback = loadLibrary(song, cache);
    expect(fallback.songs.size() == 1 && fallback.songs.front().title == "Fallback", "fallback after SSC changes");
    expect(fallback.songs.front().sampleStart == 0 && fallback.songs.front().sampleLength == 12'000'000,
           "legacy charts without preview tags sample the opening");
    constexpr std::array meters{1, 2, 3, 4, 5, 7, 8, 12, 13, 15};
    constexpr std::array<std::string_view, meters.size()> tiers{
        "novice", "novice", "beginner", "beginner", "medium", "medium", "hard", "hard", "insane", "insane"};
    for (std::size_t i = 0; i < meters.size(); ++i)
        expect(difficultyTierName(difficultyTier(meters[i])) == tiers[i], "difficulty follows meter");
}

void itgCompatibilityTest()
{
    Temp temp;
    const auto pack = temp.path / "Pack";
    const auto song = pack / "Song";
    fs::create_directories(song);
    write(song / "audio.ogg", "");
    write(pack / "Pack.ini", "[Group]\nSyncOffset=ITG\n");
    write(song / "chart.sm", R"(
#MUSIC:audio.ogg;
#BPMS:0=120,2=-120,3=120;
#STOPS:4=.25,6=-.5;
#NOTES:dance-single::Hard:9:0,0,0,0,0:
4000
3000
0M00
0100
,
0010
000M
1000
0100
;
)");
    const auto cache = temp.path / "cache.db";
    const auto cold = loadLibrary(pack, cache);
    expect(cold.songs.size() == 1 && cold.warnings.empty(), "import ITG-style chart");
    const auto& chart = cold.songs.front().charts.front();
    expect(chart.notes.size() == 3 && chart.notes[0].roll && chart.notes[0].at == -9'000
               && chart.notes[0].ends == 491'000 && chart.notes[1].at == 991'000
               && chart.notes[2].at == 2'241'000 && chart.mines.size() == 1
               && chart.mines[0].at == 1'741'000 && chart.mines[0].lane == 3,
           "legacy warps skip authored rows and keep post-warp audio sync");
    write(pack / "Pack.ini", "[Group]\nSyncOffset=NULL\n");
    const auto warm = loadLibrary(pack, cache);
    const auto& unbiased = warm.songs.front().charts.front();
    expect(warm.reused == 1 && unbiased.notes[0].roll && unbiased.notes[0].at == 0
               && unbiased.mines[0].at == 1'750'000 && beatAtSongTime(unbiased, 1'000'000) == 4,
           "warm cache preserves note types and responds to pack sync changes");
    write(song / "chart.ssc", R"(
#MUSIC:audio.ogg;
#BPMS:0=120;
#WARPS:1=2;
#STOPS:1=.25;
#NOTEDATA:;
#STEPSTYPE:dance-single;
#DIFFICULTY:Hard;
#NOTES:
1000
0100
0010
0001
;
)");
    const auto explicitWarp = loadLibrary(pack, cache);
    const auto& warped = explicitWarp.songs.front().charts.front();
    expect(warped.notes.size() == 3 && warped.notes[1].at == 500'000 && warped.notes[2].at == 750'000
               && beatAtSongTime(warped, 600'000) == 1 && beatAtSongTime(warped, 750'000) == 3,
           "SSC warp preserves the stop and then jumps to the destination");

    Chart gameplay{"Hard", 9, {{0, 1'500'000, 0, Subdivision::quarter, {}, true}, {2'000'000, 2'000'000, 1}}};
    gameplay.mines.push_back({500'000, 2});
    Judge judge(gameplay);
    judge.input(0, 0, true);
    judge.input(399'000, 0, false);
    judge.input(400'000, 0, true);
    judge.input(500'000 + Judge::mineWindow + 1, 2, true);
    judge.input(501'000 + Judge::mineWindow + 1, 2, false);
    for (Microseconds at : {800'000, 1'200'000}) {
        judge.input(at - 1'000, 0, false);
        judge.input(at, 0, true);
    }
    judge.advance(1'500'000);
    judge.input(2'000'000, 1, true);
    expect(judge.perfectCombo() && !judge.mineHit(0) && judge.result().holds == 1
               && judge.result().arcadeScore == 1'000'000 && judge.result().possible == 9,
           "roll refreshes and avoided mines preserve the existing score");

    Judge missed(gameplay);
    missed.input(0, 0, true);
    missed.input(100'000, 2, true);
    missed.input(600'000, 2, false);
    missed.advance(1'500'000);
    expect(missed.mineHit(0) && missed.result().minesHit == 1 && missed.result().dropped == 1
               && missed.result().life == 348 && missed.result().possible == 6 && !missed.perfectCombo(),
           "holding a panel trips its mine and holding a roll without retapping lets it expire");

    Chart adjacent{"Hard", 9, {{450'000, 450'000, 0}, {550'000, 550'000, 0}}};
    adjacent.mines.push_back({500'000, 0});
    Judge precise(adjacent);
    precise.input(450'000, 0, true);
    precise.input(451'000, 0, false);
    precise.input(550'000, 0, true);
    precise.advance(600'000);
    expect(precise.perfectCombo(), "precise taps on neighboring arrows do not trip a mine");
    Judge mineInstead(adjacent);
    expect(!mineInstead.input(500'000, 0, true) && mineInstead.mineHit(0) && mineInstead.taps().empty(),
           "an input aimed at the mine does not also receive an arrow judgment");
}

void judgeTest()
{
    const Chart chart{"Easy", 1, {{100'000, 100'000, 0}, {100'000, 100'000, 3},
                                 {280'000, 500'000, 1}, {300'000, 300'000, 2},
                                 {680'000, 880'000, 1}}};
    Judge judge(chart);
    judge.input(100'000, 0, true);
    expect(judge.result().possible == 0, "an incomplete jump has no row judgment");
    const auto hit = judge.input(102'000, 3, true);
    expect(hit && hit->at == 100'000 && hit->error == 2'000 && hit->lane == 3,
           "judgment exposes signed tap error and panel");
    expect(judge.result().possible == 3 && judge.result().percent() == 100 && judge.result().life == 508,
           "live percent counts judged rows and the gauge starts at half");
    judge.input(104'000, 0, false);
    judge.input(104'000, 3, false);
    judge.input(260'000, 1, true);
    expect(judge.result().points == 5 && judge.result().possible == 6, "perfect adds two EX");
    judge.input(350'000, 1, false);
    judge.advance(500'000);
    judge.input(690'000, 1, true);
    judge.input(840'000, 1, false);
    const auto& result = judge.result();
    expect(result.hits == 4 && result.misses == 1 && result.holds == 1 && result.dropped == 1,
           "jump, missed tap, and hold outcomes");
    expect(result.bestCombo == 2 && result.points == 11 && result.possible == 18
               && result.arcadeScore == 666'660 && result.life == 372
               && std::string_view(result.grade()) == "C+",
           "tournament EX, million-point grade, combo, and life");
    expect(judge.taps().size() == 4 && judge.taps()[2].error == -20'000
               && judge.taps()[2].judgment == Judgment::perfect && judge.holdCompletedAt(1) == 840'000
               && !judge.holdCompletedAt(2),
           "timing keeps both panels in a jump and exposes timestamps for tap and hold flashes");

    const Chart lifeChart{"Easy", 1, {{500'000, 500'000, 0}, {1'000'000, 1'000'000, 1},
                                     {1'500'000, 1'500'000, 2}, {2'000'000, 2'000'000, 3}}};
    Judge life(lifeChart);
    life.input(520'000, 0, true);
    const auto perfectEx = life.result().percent();
    expect(life.result().life == 508, "perfect adds 0.8 percentage points of life");
    life.input(1'050'000, 1, true);
    expect(life.result().life == 512 && life.result().percent() < perfectEx,
           "great adds 0.4 percentage points of life even when EX score drops");
    life.input(1'620'000, 2, true);
    expect(life.result().life == 512, "good leaves life unchanged");
    life.advance(2'200'000);
    expect(life.result().life == 432, "a miss deducts 8 percentage points of life");
    const auto& history = life.lifeChanges();
    expect(history.size() == 3 && history[0].at == 520'000 && history[0].level == 508
               && history[1].at == 1'050'000 && history[1].level == 512
               && history[2].at == 2'200'000 && history[2].level == 432,
           "life history records when the gauge changes, independently of EX");

    Chart misses{"Easy", 1, {}};
    for (int i = 0; i < 8; ++i) misses.notes.push_back({i * 500'000, i * 500'000, 0});
    Judge arcade(misses, FailMode::immediate);
    arcade.advance(3'400'000);
    expect(arcade.eliminated() && arcade.failedAt() == 3'400'000
               && !arcade.input(3'500'000, 0, true) && arcade.state(7) == NoteState::pending,
           "immediate fail stops judgment at the first zero and leaves remaining arrows unjudged");

    Judge versus(misses, FailMode::immediateContinue);
    versus.advance(3'400'000);
    expect(versus.input(3'500'000, 0, true) && versus.result().life == 0 && !versus.eliminated()
               && versus.lifeChanges().size() == 1 && versus.failedAt() == 3'400'000,
           "arcade versus keeps judging with life locked at zero");

    Judge practice(misses, FailMode::atEnd);
    practice.advance(3'400'000);
    expect(practice.input(3'500'000, 0, true) && practice.result().life == 8 && !practice.eliminated()
               && practice.failedAt() == 3'400'000 && std::string_view(practice.result().grade()) == "F",
           "practice recovers after zero and retains the first failure and F grade");
    expect(practice.lifeChanges().size() == 2 && practice.lifeChanges().front().level == 0
               && practice.lifeChanges().back().level == 8,
           "life history shows both the failure and the recovery");
}

void comboHistoryTest()
{
    Chart chart{"Easy", 3, {}};
    for (int row = 0; row < 70; ++row) {
        const Microseconds at = row * 250'000LL;
        chart.notes.push_back({at, at + (row == 30 || row == 42 ? 120'000 : 0), 0});
    }
    Judge judge(chart);
    const auto step = [&](int row, bool drop = false) {
        const auto& note = chart.notes[row];
        expect(judge.input(note.at, note.lane, true).has_value(), "combo test hits a chart row");
        judge.input(drop ? note.at + 1'000 : std::max(note.ends, note.at + 1'000), note.lane, false);
    };
    for (int row = 0; row < 20; ++row) step(row);
    expect(judge.result().bestCombo == 20 && judge.comboSpans().empty(), "a combo of exactly 20 has no timeline block");
    judge.advance(chart.notes[20].at + Judge::hitWindow + 1);
    for (int row = 21; row <= 41; ++row) step(row);
    const auto& spans = judge.comboSpans();
    expect(spans.size() == 1 && spans[0].start == chart.notes[21].at && spans[0].end == chart.notes[41].at
               && spans[0].count == 21 && judge.result().holds == 1,
           "a miss breaks the run and a completed hold preserves it");
    step(42, true);
    expect(spans.size() == 1 && spans[0].end == chart.notes[42].at && spans[0].count == 22
               && judge.result().combo == 0 && judge.result().dropped == 1,
           "the block extends to the last hit before a dropped hold breaks the streak");
    for (int row = 43; row < 70; ++row) step(row);
    expect(spans.size() == 2 && spans[1].start == chart.notes[43].at && spans[1].end == chart.notes.back().at
               && spans[1].count == 27 && judge.result().bestCombo == 27,
           "the final combo is visible without a later miss");
}

void perfectComboTest()
{
    const Chart chart{"Easy", 1, {{100'000, 100'000, 0}, {100'000, 100'000, 3}, {500'000, 800'000, 1}}};
    Judge clear(chart);
    clear.input(100'000, 0, true);
    expect(!clear.perfectCombo(), "a partial jump cannot qualify for Perfect Combo");
    clear.input(220'000, 3, true);
    clear.input(500'000, 1, true);
    expect(!clear.perfectCombo(), "a hold in progress cannot qualify for Perfect Combo");
    clear.advance(800'000);
    expect(clear.perfectCombo() && clear.result().judgments[static_cast<int>(Judgment::good)] == 1,
           "every arrow and hold completed earns Perfect Combo even with a Good");

    Judge drop(chart);
    drop.input(100'000, 0, true);
    drop.input(100'000, 3, true);
    drop.input(500'000, 1, true);
    drop.input(550'000, 1, false);
    expect(!drop.perfectCombo() && drop.result().misses == 0, "a dropped hold disqualifies Perfect Combo");

    Judge miss(chart);
    miss.input(100'000, 0, true);
    miss.input(500'000, 1, true);
    miss.advance(800'000);
    expect(!miss.perfectCombo(), "missing one panel of a jump disqualifies Perfect Combo");

    const Chart empty{"Empty", 1, {}};
    expect(!Judge(empty).perfectCombo(), "an empty chart cannot earn Perfect Combo");
}

void playStyleTest()
{
    Temp temp;
    write(temp.path / "audio.ogg", "");
    const auto file = temp.path / "styles.sm";
    write(file, R"(
#MUSIC:audio.ogg;
#BPMS:0=120;
#NOTES:dance-single::Beginner:1:0,0,0,0,0:
1000
;
#NOTES:dance-double::Easy:2:0,0,0,0,0:
10000001
;
#NOTES:dance-couple::Easy:2:0,0,0,0,0:
10000001
;
#NOTES:dance-couple::Medium:4:0,0,0,0,0:
0010
&
0100
;
)");
    const auto cache = temp.path / "cache.db";
    const auto library = loadLibrary(file, cache);
    expect(library.songs.size() == 1 && library.songs.front().charts.size() == 4, "all four-panel styles import");
    const auto warm = loadLibrary(file, cache);
    const auto& charts = warm.songs.front().charts;
    expect(warm.reused == 1 && charts[1].style == ChartStyle::doubles && charts[1].notes.back().lane == 7,
           "Doubles style and second pad lane survive caching");
    Judge doubles(charts[1]);
    doubles.input(0, 0, true);
    doubles.input(0, 7, true);
    expect(doubles.result().points == 3 && doubles.result().arcadeScore == 1'000'000,
           "Doubles combines both pads in one jump");
    expect(charts[2].style == ChartStyle::couples && couplePart(charts[2], 0).notes.front().lane == 0
               && couplePart(charts[2], 1).notes.front().lane == 3
               && couplePart(charts[3], 0).notes.front().lane == 2
               && couplePart(charts[3], 1).notes.front().lane == 1,
           "Couples splits both supported representations into four-lane player charts");
}

void calibrationTest()
{
    const std::array<JudgedTap, 3> left{{{0, -61'000}, {0, -60'000}, {0, 131'000}}};
    const std::array<JudgedTap, 5> right{{{0, -39'000}, {0, -40'000}, {0, -41'000}, {0, -40'000}, {0, -39'000}}};
    std::array<std::span<const JudgedTap>, 2> players{left, right};
    expect(songTimingCorrection(players) == -50, "the song correction weights player medians equally");
    players[0] = {};
    expect(songTimingCorrection(players) == -40, "only players with timed hits contribute a song correction");
    players[1] = {};
    expect(!songTimingCorrection(players), "an empty result has no automatic song correction");

    for (const auto delay : {72'000, -53'000}) {
        TapCalibration taps;
        expect(!taps.tap(TapCalibration::beatPeriod, 3), "ignore count-in taps");
        expect(!taps.tap(TapCalibration::countInBeats * TapCalibration::beatPeriod, 3),
               "reject the wrong foot on the click");
        for (int beat = TapCalibration::countInBeats; beat < TapCalibration::totalBeats; ++beat) {
            const auto at = beat * TapCalibration::beatPeriod + delay;
            const auto error = beat % 7 == 0 ? 220'000 : (beat % 3 - 1) * 6'000;
            const int lane = TapCalibration::laneForBeat(beat);
            expect(taps.tap(at + error, lane), "register alternating beat");
            expect(!taps.tap(at + error + 1'000, lane), "ignore duplicate tap");
        }
        const auto estimate = taps.estimate();
        expect(estimate && std::abs(estimate->milliseconds - delay / 1000) <= 6
                   && estimate->taps < TapCalibration::measuredBeats,
               "estimate signed offset despite a few outliers");
    }
    TapCalibration uneven;
    TapCalibration sparse;
    for (int beat = TapCalibration::countInBeats; beat < TapCalibration::totalBeats; ++beat) {
        const auto at = beat * TapCalibration::beatPeriod;
        const int lane = TapCalibration::laneForBeat(beat);
        uneven.tap(at + (beat % 2 ? -180'000 : 180'000), lane);
        if (beat % 2) sparse.tap(at, lane);
    }
    expect(!uneven.estimate() && !sparse.estimate(), "reject uneven and sparse samples");

    SongCalibration refinement;
    for (int i = 0; i < 20; ++i) {
        const auto note = i * 500'000;
        const auto audio = note + (i % 7 == 0 ? 120'000 : -18'000);
        refinement.tap(note, audio - note - refinement.offsetAt(audio), audio);
        refinement.tap(note, 100'000, audio);
    }
    refinement.tap(-500'000, 0, -500'000);
    refinement.tap(SongCalibration::duration, 0, SongCalibration::duration);
    const auto correction = refinement.estimate();
    expect(refinement.count() == 20 && correction && correction->milliseconds == -18 && correction->taps == 17,
           "song refinement uses median residuals and counts each row once");

    SongCalibration live(20);
    const auto hit = [&](Microseconds note, Microseconds absolute) {
        const auto audio = note + absolute;
        live.tap(note, absolute - live.offsetAt(audio), audio);
    };
    hit(1'000'000, 60'000);
    expect(live.offsetAt(1'060'000) == 20'000 && live.offsetAt(1'160'000) == 28'000,
           "live song sync slews toward the hit without jumping the chart clock");
    for (int i = 2; i <= 12; ++i) hit(i * 1'000'000, 60'000);
    const auto saved = live.estimate();
    expect(live.offsetAt(12'700'000) == 60'000 && live.recentErrors().size() == SongCalibration::historySize
               && live.recentErrors().front() == 0 && saved && saved->milliseconds == 60,
           "song sync saves the absolute offset and evicts hits that have left the display window");
    hit(13'000'000, -45'000);
    hit(14'000'000, -45'000);
    expect(live.offsetAt(14'500'000) == 60'000, "two changed samples cannot move the median of five");
    hit(15'000'000, -45'000);
    expect(live.offsetAt(15'500'000) < 60'000 && live.offsetAt(17'000'000) == -45'000,
           "the live offset follows the latest five hits as old hits leave the estimator");
}

void frameTimingTest()
{
    FrameTiming timing;
    for (std::uint64_t i = 0; i <= 32; ++i)
        timing.record(1 + i * 16'666'667, FrameWork{0, 0, 0, 0, 0, 400'000}, static_cast<int>(i / 2), true);
    expect(timing.window.count == 32 && timing.window.uploads == 16,
           "the frame log keeps video uploads and game frames separate");
    timing.record(1 + 32 * 16'666'667 + 50'000'000, FrameWork{0, 0, 0, 0, 0, 24'000'000}, 16, true);
    timing.record(1 + 32 * 16'666'667 + 66'667'000, {}, 18, false);
    expect(timing.window.slow == 1 && timing.window.worstMs == 50 && timing.window.peak.back() == 24'000'000
               && timing.window.uploads == 16,
           "frame window records stalls and their phase");
}

void subdivisionTest()
{
    Temp temp;
    write(temp.path / "audio.ogg", "");
    const auto chart = temp.path / "subdivision.sm";
    {
        std::ofstream output(chart);
        output << "#MUSIC:audio.ogg;#BPMS:0=120,1=210;#STOPS:0.5=0.25;"
               << "#NOTES:dance-single::Easy:1:0,0,0,0,0:\n";
        for (int row = 0; row < 32; ++row)
            output << (row == 0 || row == 1 || row == 2 || row == 4 || row == 8 ? "1000" : "0000") << '\n';
        output << ",\n1000\n1000\n1000\n;";
    }
    const auto db = temp.path / "cache.db";
    for (int pass = 0; pass < 2; ++pass) {
        const auto library = loadLibrary(chart, db);
        expect(library.songs.size() == 1 && library.reused == pass, "subdivision fixture imports and reuses");
        const auto& notes = library.songs.front().charts.front().notes;
        expect(notes.size() == 8 && notes[0].subdivision == Subdivision::quarter
                   && notes[1].subdivision == Subdivision::thirtySecond
                   && notes[2].subdivision == Subdivision::sixteenth
                   && notes[3].subdivision == Subdivision::eighth
                   && notes[4].subdivision == Subdivision::quarter
                   && notes[6].subdivision == Subdivision::twelfth,
               "subdivision is derived from chart rows and survives caching");
    }
}

void sessionTest()
{
    Library library;
    Song beta, alpha, number;
    beta.pack = alpha.pack = "Pack A";
    number.pack = "Pack B";
    beta.title = "Beta";
    alpha.title = "alpha";
    number.title = "7";
    beta.artist = "Aaron";
    alpha.artist = "agnes";
    library.songs = {beta, alpha, number};
    SongBrowser browser(library);
    expect(browser.depth() == 0 && browser.grouping() == Grouping::pack && browser.selectedSong() == 1,
           "browser starts at pack grouping with titles in alphabetical order");
    expect(browser.down() && browser.groups()[browser.groupIndex()].label == "Pack A" && browser.down(),
           "browser enters the pack and then its songs");
    browser.horizontal(1);
    expect(browser.selectedSong() == 0 && browser.up() && browser.up() && !browser.up(),
           "browser changes songs horizontally and goes back up");
    browser.horizontal(1);
    expect(browser.grouping() == Grouping::artist && browser.down() && browser.groups().front().label == "#",
           "unknown artists are grouped under #");
    browser.horizontal(1);
    expect(browser.groups()[browser.groupIndex()].label == "A" && browser.selectedSong() == 0,
           "artist groups are case-insensitive and ordered by artist");
    browser.up();
    browser.horizontal(1);
    expect(browser.grouping() == Grouping::title && browser.down() && browser.groups().size() == 3,
           "titles form their own letter groups");
    browser.horizontal(-1);
    expect(browser.groups()[browser.groupIndex()].label == "B" && browser.up(), "select the B title group");
    browser.horizontal(1);
    expect(browser.grouping() == Grouping::pack && browser.down(), "return to packs");
    browser.horizontal(1);
    expect(browser.groups()[browser.groupIndex()].label == "Pack B" && browser.up(), "select the second pack");
    browser.horizontal(1);
    expect(browser.groups()[browser.groupIndex()].label == "A", "returning to artist restores its own group");
    browser.horizontal(1);
    expect(browser.groups()[browser.groupIndex()].label == "B", "returning to title restores its own group");
    library.songs.pop_back();
    SongBrowser restored(library, browser.selection());
    expect(restored.grouping() == Grouping::title && restored.groupIndex() == 1
               && restored.groups()[restored.groupIndex()].label == "B",
           "a saved group is restored by label after catalog indexes change");
    restored.horizontal(1);
    expect(restored.groups()[restored.groupIndex()].label == "Pack A" && restored.selection().groups[0] == "Pack B",
           "an unavailable pack falls back without forgetting the saved name");
    SongBrowser onePack(library);
    expect(onePack.down() && onePack.down(), "enter songs in the only pack");
    onePack.horizontal(1);
    onePack.up();
    onePack.horizontal(1);
    expect(onePack.down() && onePack.selectedSong() == 0,
           "returning through the only pack keeps the song selected");

    Library tempos;
    tempos.songs.resize(6);
    constexpr std::array ranges{std::array{100.0, 109.9}, std::array{110.0, 110.0}, std::array{125.0, 150.0},
                                std::array{200.0, 200.0}, std::array{100.0, 200.1}, std::array{0.0, 0.0}};
    for (std::size_t i = 0; i < ranges.size(); ++i) {
        auto& song = tempos.songs[i];
        song.pack = "Main";
        song.title = "Track " + std::to_string(i);
        song.artist = "Artist";
        song.bpmRange = ranges[i];
    }
    tempos.songs[3].otherPacks = {"Alias"};
    tempos.songs[0].charts = {{"Beginner", 0, {}, ChartStyle::doubles}, {"Easy", 3, {}, ChartStyle::couples}};
    tempos.songs[1].charts = {{"Medium", 5, {}, ChartStyle::doubles}};
    tempos.songs[2].charts = {{"Medium", 5, {}, ChartStyle::single}, {"Hard", 9, {}, ChartStyle::couples}};
    tempos.songs[3].charts = {{"Easy", 4, {}, ChartStyle::couples}, {"Hard", 7, {}, ChartStyle::doubles}};
    tempos.songs[4].charts = {{"Medium", 6, {}, ChartStyle::couples}, {"Challenge", 10, {}, ChartStyle::single}};
    SongBrowser speedBrowser(tempos);
    expect(speedBrowser.groups().size() == 2 && speedBrowser.groups().back().songs.size() == 6,
           "all songs includes unknown tempos and tracks shared with another pack");
    speedBrowser.setFilters({.speed = SongSpeedFilter::fast});
    expect(speedBrowser.groups().size() == 2 && speedBrowser.groups().front().songs == std::vector<std::size_t>{3}
               && speedBrowser.groups().back().songs == std::vector<std::size_t>{2, 3},
           "150 and 200 BPM are both fast and filtered pack aliases keep their canonical song");
    speedBrowser.horizontal(1);
    expect(speedBrowser.down() && speedBrowser.groups().front().songs == std::vector<std::size_t>{2, 3}
               && speedBrowser.down(),
           "artist grouping is filtered too");
    speedBrowser.setFilters({.speed = SongSpeedFilter::medium});
    speedBrowser.horizontal(1);
    expect(speedBrowser.depth() == 0 && speedBrowser.grouping() == Grouping::title
               && speedBrowser.groups().front().songs == std::vector<std::size_t>{1},
           "changing bands resets depth and keeps grouping while classifying 110 BPM as medium");
    speedBrowser.setFilters({.speed = SongSpeedFilter::slow});
    expect(speedBrowser.groups().front().songs == std::vector<std::size_t>{0}, "below 110 BPM is slow");
    speedBrowser.setFilters({.speed = SongSpeedFilter::insane});
    expect(speedBrowser.groups().front().songs == std::vector<std::size_t>{4},
           "a variable-tempo song is classified by its fastest playable BPM");
    SongBrowser filteredMemory(tempos, {Grouping::pack, {"alias", {}, {}}});
    filteredMemory.setFilters({.speed = SongSpeedFilter::slow});
    expect(filteredMemory.groups()[filteredMemory.groupIndex()].label == "Main",
           "a speed filter can hide the saved pack");
    filteredMemory.setFilters({.speed = SongSpeedFilter::fast});
    expect(filteredMemory.groups()[filteredMemory.groupIndex()].label == "Alias",
           "the saved pack is restored when its speed band is visible again");
    onePack.setFilters({.speed = SongSpeedFilter::slow});
    expect(onePack.groups().empty() && !onePack.down(), "an empty speed band is safe to browse");
    speedBrowser.reset();
    expect(speedBrowser.filters().speed == SongSpeedFilter::insane && speedBrowser.grouping() == Grouping::title,
           "returning to Browse by keeps applied filters and the last grouping");

    const SongFilters fastCouples{SongSpeedFilter::fast, SongDifficultyFilter::fourToSix, SongChartFilter::couples};
    filteredMemory.setFilters(fastCouples);
    expect(filteredMemory.groups().size() == 2 && filteredMemory.groups().front().songs == std::vector<std::size_t>{3}
               && filteredMemory.groups().back().songs == std::vector<std::size_t>{3},
           "one chart must satisfy both chart filters, and the song must satisfy the speed filter");
    filteredMemory.setGrouping(Grouping::artist);
    expect(filteredMemory.groups().front().songs == std::vector<std::size_t>{3},
           "combined filters also apply under artist grouping without pointer duplicates");
    filteredMemory.setFilters({.difficulty = SongDifficultyFilter::sevenToNine, .type = SongChartFilter::doubles});
    expect(filteredMemory.groups().front().songs == std::vector<std::size_t>{3}, "Double can be combined with a meter range");
    filteredMemory.setFilters({.difficulty = SongDifficultyFilter::oneToThree, .type = SongChartFilter::doubles});
    expect(filteredMemory.groups().empty(), "unrated charts are outside numbered meter ranges");
    filteredMemory.setFilters({.difficulty = SongDifficultyFilter::oneToThree});
    expect(filteredMemory.groups().front().songs == std::vector<std::size_t>{0}, "meter 3 belongs in 1–3");
    filteredMemory.setFilters({.difficulty = SongDifficultyFilter::tenPlus});
    expect(filteredMemory.groups().front().songs == std::vector<std::size_t>{4}, "meter 10 belongs in 10+");
    filteredMemory.setFilters({});
    expect(filteredMemory.groups().front().songs.size() == tempos.songs.size(), "clearing filters shows every song again");

    const SongFilters favoritesOnly{.favoritesOnly = true};
    filteredMemory.setFilters(favoritesOnly, {false, true, false, true});
    expect(filteredMemory.groups().front().songs == std::vector<std::size_t>{1, 3}
               && filteredMemory.down() && filteredMemory.down(),
           "favorites filter shows only songs favorited by the session's profiles");
    filteredMemory.horizontal(1);
    filteredMemory.setFilters(favoritesOnly, {true, false, false, true});
    expect(filteredMemory.depth() == 2 && filteredMemory.selectedSong() == 3,
           "changing active favorites keeps the current song when it still matches");
    filteredMemory.setFilters(favoritesOnly, {});
    expect(filteredMemory.depth() == 0 && filteredMemory.groups().empty(),
           "removing every active favorite returns to a safe empty browser");
    filteredMemory.setFilters({.speed = SongSpeedFilter::fast, .favoritesOnly = true}, {false, true, true});
    expect(filteredMemory.groups().front().songs == std::vector<std::size_t>{2},
           "favorites and existing filters must both match");

    const Chart low{"Easy", 5, {}}, near{"Medium", 7, {}}, exact{"Hard", 8, {}}, high{"Hard", 9, {}};
    const std::array between{&high, &near, &low};
    const std::array next{&low, &high};
    const std::array returning{&low, &high, &exact};
    const auto meter = std::optional{8};
    expect(between[nearestChartIndex(between, meter)]->meter == 7
               && next[nearestChartIndex(next, meter)]->meter == 9
               && returning[nearestChartIndex(returning, meter)]->meter == 8,
           "each song resolves against the explicit meter, and ties favor the easier chart");

    const Chart chart{"Easy", 1, {{0, 500'000, 0}, {250'000, 250'000, 2},
                                  {750'000, 750'000, 0}, {750'000, 750'000, 3},
                                  {1'000'000, 1'000'000, 0}, {1'000'000, 1'000'000, 1},
                                  {1'000'000, 1'000'000, 2}}};
    const auto path = planFootwork(chart);
    expect(path.feet[0] != Foot::none && path.feet[1] != path.feet[0] && path.feet[2] != path.feet[3]
               && (path.rows.back().patterns & stepPattern(StepPattern::bracket))
               && std::ranges::all_of(path.feet, [](auto foot) { return foot != Foot::none; }),
           "foot guide holds one foot in place, splits jumps, and assigns bracketable triples");

    const Chart couples{"Medium", 7, {{0, 0, 0}, {0, 0, 4}, {0, 0, 7}, {125'000, 125'000, 1},
        {500'000, 750'000, 2}, {1'000'000, 1'000'000, 3}, {1'000'000, 1'000'000, 5}},
        ChartStyle::couples, {{1'750'000, 2'000'000, 500'000}}};
    const auto left = chartStats(couples, 0), right = chartStats(couples, 1);
    expect(left.taps == 3 && left.jumps == 0 && left.holds == 1 && left.gallops == 1 && left.stalls == 1
               && right.taps == 3 && right.jumps == 1 && right.holds == 0 && right.gallops == 0 && right.stalls == 1,
           "chart stats count each Couples part separately and include shared stalls");
    const Chart stream{"Hard", 10, {{0, 0, 0}, {125'000, 125'000, 1},
        {250'000, 250'000, 2}, {375'000, 375'000, 3}}};
    expect(chartStats(stream, 0).gallops == 0, "sixteenth-note streams are not counted as gallops");
}

void menuMotionTest()
{
    MenuSpring focus;
    focus.snap(2);
    focus.move(3, 1'000'000'000);
    const auto halfway = focus.position(1'080'000'000);
    expect(halfway > 2 && halfway < 3, "arcade selection travels instead of snapping");
    focus.move(2, 1'080'000'000);
    expect(focus.position(1'080'000'000) == halfway && focus.position(1'550'000'000) == 2,
           "rapid direction changes continue from the live position and settle at the new choice");
    expect(wrappedOption(-1, 6) == 5 && wrappedOption(7, 6) == 1,
           "the option wheel can scroll across its seam in both directions");
}

void menuPadPressTest()
{
    constexpr std::uint64_t start = 1'000'000'000;
    MenuPadPress right, left, otherPadRight;
    expect(right.press(start) && right.release(), "a pad tap moves on release");
    expect(!right.press(start + 60'000'000) && !right.release(), "a quick re-hit adds no move");
    expect(left.press(start + 80'000'000) && left.release(), "a different direction can move immediately");
    expect(otherPadRight.press(start + 90'000'000) && otherPadRight.release(), "each pad has its own window");
    expect(!right.press(start + scrollRepeatDelay - 1) && !right.release(), "the window covers the initial hold delay");
    expect(right.press(start + scrollRepeatDelay) && right.release(), "re-hits do not extend the original window");
    expect(right.press(start + 2 * scrollRepeatDelay), "a repeatable direction can begin a new hold");
    right.consumeRelease();
    expect(!right.release(), "a move on press does not add another move on release");
}

void footworkTest()
{
    using enum Foot;
    const auto steps = [](std::initializer_list<int> lanes, Microseconds gap = 125'000,
                          ChartStyle style = ChartStyle::single) {
        Chart chart{"Test", 1, {}, style};
        Microseconds at{};
        for (int lane : lanes) {
            chart.notes.push_back({at, at, lane});
            at += gap;
        }
        return chart;
    };
    const auto has = [](const StepPhraseRow& row, StepPattern pattern) { return (row.patterns & stepPattern(pattern)) != 0; };
    for (const auto& chart : {steps({0, 1, 3, 1, 0}), steps({3, 1, 0, 1, 3})}) {
        const auto path = planFootwork(chart);
        expect(std::adjacent_find(path.feet.begin(), path.feet.end()) == path.feet.end()
                   && std::ranges::any_of(path.rows, [&](const auto& row) { return has(row, StepPattern::crossover); })
                   && std::ranges::any_of(path.rows, [&](const auto& row) {
                       return has(row, StepPattern::crossoverExit) && row.setup < row.at;
                   }),
               "the parity planner alternates through fast crossovers and marks their exits and lead-in");
    }
    const auto slow = planFootwork(steps({0, 1, 3, 1, 0}, 500'000));
    expect(std::ranges::none_of(slow.rows, [&](const auto& row) { return has(row, StepPattern::crossoverExit); }),
           "a widely spaced return step is not a crossover exit opportunity");
    expect(suggestFeet(steps({1, 2, 0, 1, 3, 1, 0})).front() == left
               && suggestFeet(steps({1, 2, 3, 1, 0, 1, 3})).front() == right,
           "the first of two identical center steps anticipates the side of the coming crossover");
    expect(suggestFeet(steps({0, 0, 0, 0})) == std::vector{left, left, left, left},
           "a quick repeated panel can stay on the same foot");
    expect(suggestFeet(steps({3, 4, 3, 4}, 125'000, ChartStyle::doubles)) == std::vector{left, right, left, right},
           "the planner alternates across the inner panels of a double pad");

    for (const int side : {0, 3}) {
        const auto free = side == 0 ? left : right;
        const auto anchored = side == 0 ? right : left;
        Chart hold{"Test", 1, {{0, 2'000'000, 1}, {2'075'000, 2'075'000, side}}};
        expect(suggestFeet(hold) == std::vector{anchored, free},
               "a sparse hold can use the first step after its release to choose its foot");

        hold.notes.resize(1);
        for (Microseconds at = 125'000; at <= 1'500'000; at += 125'000)
            hold.notes.push_back({at, at, 2});
        hold.notes.push_back({2'075'000, 2'075'000, 2});
        hold.notes.push_back({2'200'000, 2'200'000, side});
        hold.notes.push_back({2'325'000, 2'325'000, 2});
        hold.notes.push_back({2'450'000, 2'450'000, side});
        const auto feet = suggestFeet(hold);
        const auto exit = feet.size() - 4;
        expect(feet.front() == anchored
                   && std::ranges::all_of(std::span(feet).subspan(1, exit - 1), [=](Foot foot) { return foot == free; })
                   && feet[exit] == anchored && feet[exit + 1] == free,
               "forced steps preserve the anchored foot and leave lookahead for the release");
    }

    const Chart overlap{"Test", 1, {{0, 500'000, 0}, {100'000, 400'000, 3}, {200'000, 200'000, 1},
                                    {400'000, 400'000, 2}, {500'000, 500'000, 0}, {500'000, 500'000, 3}}};
    const auto heldBracket = planFootwork(overlap);
    expect(heldBracket.feet[0] == left && heldBracket.feet[1] == right
               && heldBracket.feet[2] == left && heldBracket.rows[2].holdConstrained
               && has(heldBracket.rows[3], StepPattern::holdExit),
           "the planner can bracket a tap during overlapping holds and finds the exit");

    Chart practice{"Hard", 7, {}, ChartStyle::single, {}, {{0, 0, 120}}};
    for (int i = 0; i < 4; ++i) {
        const auto at = i * 2'000'000;
        practice.notes.push_back({at, at + 400'000, 0});
        practice.notes.push_back({at + 525'000, at + 525'000, 3});
    }
    const auto plan = planFootwork(practice);
    Judge judge(practice);
    for (int i = 0; i < 3; ++i) {
        const auto at = i * 2'000'000;
        judge.input(at, 0, true);
        judge.input(at + 400'000, 0, false);
        if (i == 2) {
            judge.input(at + 525'000, 3, true);
            judge.input(at + 535'000, 3, false);
        }
        judge.advance(at + 750'000);
        if (i == 1) expect(!repeatedStepMistake(plan, judge), "two missed exits alone need another judged opportunity");
    }
    const auto advice = repeatedStepMistake(plan, judge);
    expect(advice && advice->pattern == StepPattern::holdExit && advice->mistakes == 2 && advice->opportunities == 3
               && advice->at == 525'000 && advice->setup == 0,
           "advice reports repeated hold exits, ignores unplayed sections, and keeps the pattern lead-in");
}

void pointersAndGradesTest()
{
    Temp temp;
    const auto root = temp.path / "Songs";
    const auto song = root / "[03] Earlier" / "Nested" / "Cross-listed Song";
    fs::create_directories(song);
    write(song / "renamed.ogg", "audio");
    write(song / "chart.png", "");
    write(song / "chart.sm", "#TITLE:\xec\x95\x84\xeb\xa6\x84\xeb\x8b\xa4\xec\x9a\xb4" "21c;\n"
          "#TITLETRANSLIT:Beautiful 21c;\n#ARTIST:Beyonc\xe9;\n" R"(
#MUSIC:old-name.ogg;
#BANNER:old-name.png;
#SAMPLELENGTH:9
#BPMS:0=120,2=240;
#NOTES:
 dance-single:
:
 Easy:
 3:
 0,0,0,0,0:
1000
0100
0010
0001
;
)");
    write(root / "releases.ddring-pointers.tsv",
          "# release memberships\n"
          "Later\t[03] Earlier/Nested/Cross-listed Song\n"
          "Later\t[03] Earlier/Nested/Cross-listed Song\n"
          "Bad\t../outside\n"
          "Missing\t[03] Earlier/No song\n");
    const auto cache = temp.path / "songs.sqlite3";
    const auto probe = [](const fs::path& audio) -> Microseconds {
        return static_cast<Microseconds>(fs::file_size(audio)) * 20'000'000;
    };
    const auto library = loadLibrary(root, cache, probe);
    expect(library.songs.size() == 1 && library.warnings.size() == 2, "pointer addition imports one canonical song");
    const auto& entry = library.songs.front();
    expect(entry.title == "\xec\x95\x84\xeb\xa6\x84\xeb\x8b\xa4\xec\x9a\xb4" "21c"
           && entry.artist == "Beyonc\xc3\xa9", "keep UTF-8 metadata and convert legacy Windows text");
    expect(entry.previewArtwork[1] == fs::canonical(song / "chart.png"),
           "find the local banner when a pack renamed its art");
    expect(entry.pack == "[03] Earlier" && entry.otherPacks == std::vector<std::string>{"Later"}
           && entry.music.filename() == "renamed.ogg" && entry.sampleLength == 9'000'000,
           "nested numbered pack, unique audio fallback and missing tag terminator");
    expect(entry.bpmRange == std::array{120.0, 240.0}, "song retains its minimum and maximum tempo");
    expect(entry.musicDuration == 100'000'000, "song duration comes from the resolved audio");
    SongBrowser browser(library);
    expect(browser.down() && browser.groups().size() == 2 && browser.selectedSong() == 0,
           "canonical pack uses the one chart");
    browser.horizontal(1);
    expect(browser.groups()[browser.groupIndex()].label == "Later" && browser.selectedSong() == 0,
           "pointer pack resolves to the same entry");
    browser.up();
    browser.horizontal(1);
    expect(browser.groups().size() == 1 && browser.groups().front().songs.size() == 1,
           "artist browse contains only the canonical entry");

    const auto recording = recordingFingerprint(entry.music);
    expect(recording.has_value(), "can fingerprint the canonical recording");
    const auto key = chartFingerprint(*recording, entry.charts.front());
    auto revised = entry.charts.front();
    revised.notes.front().lane = 3;
    expect(key != chartFingerprint(*recording, revised), "changed steps receive their own grade");
    const auto db = temp.path / "grades.sqlite3";
    {
        SongRecords first(db), second(db);
        expect(!first.find("Alice", key), "unplayed charts have no grade");
        expect(first.songOffset(*recording) == 0, "unadjusted recordings start at zero");
        first.saveSongOffset(*recording, -52);
        expect(second.songOffset(*recording) == -52 && second.songOffset(*recording + 1) == 0,
               "song offsets are shared across connections and independent per recording");
        second.saveSongOffset(*recording, 24);
        Result result;
        result.failed = true;
        result.arcadeScore = 980'000;
        first.record("Alice", key, result);
        second.record("Bob", key, result);
        result.failed = false;
        result.arcadeScore = 899'000;
        second.record("Alice", key, result);
        result.arcadeScore = 800'000;
        first.record("Alice", key, result);
        const auto alice = second.find("Alice", key);
        const auto bob = second.find("Bob", key);
        expect(alice && std::string_view(alice->grade()) == "AA-", "clear outranks failure and lower clears");
        expect(bob && bob->failed && !first.find("Carol", key), "profiles have independent best grades for the same chart");
        expect(first.favorites("Alice").empty(), "new profiles have no favorite songs");
        first.toggleFavorite("Alice", *recording);
        expect(second.favorites("Alice") == FavoriteRecordings{*recording} && second.favorites("Bob").empty(),
               "favorites are immediately visible across connections and isolated by profile");
        second.toggleFavorite("Bob", *recording);
        second.toggleFavorite("Alice", *recording);
        expect(first.favorites("Alice").empty() && first.favorites("Bob") == FavoriteRecordings{*recording},
               "toggling off one profile's favorite leaves the other profile's favorite intact");
    }
    fs::rename(root / "releases.ddring-pointers.tsv", root / "releases.dancing-ninja-pointers.tsv");
    const auto warm = loadLibrary(root, cache, [](const fs::path&) -> Microseconds { return 0; });
    const auto& restored = warm.songs.front();
    expect(warm.reused == 1 && restored.otherPacks == entry.otherPacks, "pointers are applied after cache load");
    expect(restored.musicDuration == entry.musicDuration, "warm import reuses the audio duration");
    expect(chartFingerprint(*recording, restored.charts.front()) == key, "warm import preserves grade identity");
    SongRecords restoredGrades(db);
    const auto alice = restoredGrades.find("Alice", chartFingerprint(*recording, restored.charts.front()));
    expect(alice && alice->arcadeScore == 899'000
           && !restoredGrades.find("Alice", chartFingerprint(*recording, revised)),
           "grades persist by profile and chart identity");
    expect(restoredGrades.songOffset(*recording) == 24, "the last song offset persists when reopened");
    expect(restoredGrades.favorites("Bob") == FavoriteRecordings{*recording} && restoredGrades.favorites("Alice").empty(),
           "added and removed favorites persist across database reopen");
    restoredGrades.saveSongOffset(*recording, 0);
    expect(restoredGrades.songOffset(*recording) == 0, "resetting a song offset saves zero");
    write(song / "renamed.ogg", "audio replacement");
    const auto replaced = loadLibrary(root, cache, probe);
    expect(replaced.reused == 1 && replaced.songs.front().musicDuration == 340'000'000,
           "replacing the audio refreshes its duration without reparsing the chart");
}

void chartPreviewStatsTest()
{
    const Chart chart{"Medium", 7, {{0, 0, 0}, {250'000, 250'000, 1}, {500'000, 500'000, 4},
        {8'000'000, 9'000'000, 2}}, ChartStyle::couples, {{1'750'000, 2'000'000, 500'000}},
        {{0, 0, 120}, {2'000'000, 4, 110}, {3'000'000, 6, 100}, {4'000'000, 8, 120},
         {10'000'000, 20, 160}}};
    const auto left = chartIntensity(chart, 0), right = chartIntensity(chart, 1);
    expect(left.peak == 2 && right.peak == 1, "peak NPS measures each Couples chart independently");
    expect(left.samples.front() > 0 && left.samples[42] == 0 && right.samples.back() == 0,
           "intensity follows note times and preserves silent sections");
    expect(chartStats(chart, 0).speedChanges == 2 && chartStats(chart, 1).stalls == 1,
           "rapid BPM changes group into a sequence and stalls keep a separate count");

    Chart near{"", 1, {}}, across{"", 1, {}};
    for (int i = 0; i < 32; ++i) {
        const auto at = i * 125'000;
        near.notes.push_back({at, at, i % 2});
        constexpr std::array route{0, 1, 3, 1};
        across.notes.push_back({at, at, route[i % route.size()]});
    }
    const auto compact = chartIntensity(near, 0, 8'000'000);
    const auto crossing = chartIntensity(across, 0, 8'000'000);
    expect(compact.peak == crossing.peak && crossing.peakDifficulty > compact.peakDifficulty
               && crossing.samples.back() == 0,
           "section difficulty distinguishes travel and crossovers at equal NPS and shows the audio outro");
}

void displayTempoTest()
{
    const Chart drift{"Easy", 3, {{0, 0, 0}}, ChartStyle::single, {{2'500'000, 3'000'000, 600'000}},
        {{0, 0, 100}, {1'000'000, 1, 102}, {2'000'000, 3, 105}, {3'500'000, 6, 101}}};
    expect(!noticeableTempoChange(100, 109.99) && noticeableTempoChange(100, 110)
           && !noticeableTempoChange(100, 90.01) && noticeableTempoChange(100, 90),
           "the ten percent tempo threshold uses change relative to the previous speed");
    const auto stable = displayTimeline(drift, 0, 5'000'000);
    expect(stable.size() == 3 && stable[0].bpm == 105 && stable[0].end == 2'500'000
           && stable[1].bpm == 0 && stable[1].end == 3'000'000
           && stable[2].bpm == 105 && chartStats(drift, 0).speedChanges == 0 && tempoCues(drift, stable).empty(),
           "small drift uses one tempo color and keeps the real stall");
    expect(beatAtScrollTime(drift, 1'500'000) > 1.8 && chartTimeline(drift, 0, 5'000'000).size() > stable.size(),
           "display tolerance leaves the chart's exact timing intact");

    const Chart mixed{"Medium", 6, {{0, 0, 0}}, ChartStyle::single, {},
        {{0, 0, 120}, {1'000'000, 2, 124}, {6'000'000, 12, 180}, {7'000'000, 15, 185},
         {12'000'000, 30, 123}}};
    const auto bands = displayTimeline(mixed, 0, 15'000'000);
    expect(bands.size() == 3 && bands[0].bpm == 120 && bands[1].bpm == 180 && bands[2].bpm == 120
           && !bands[1].rampTo && chartStats(mixed, 0).speedChanges == 2,
           "a varied chart suppresses drift in each section, and returning to a tempo reuses its color");
    const auto cues = tempoCues(mixed, bands);
    expect(cues.size() == 2 && cues[0].at == 6'000'000 && std::lround(cues[0].changePercent) == 45
           && cues[1].at == 12'000'000 && std::lround(cues[1].changePercent) == -34,
           "tempo cues measure actual scroll speed in either direction despite snapping similar colors together");

    const Chart subtle{"Hard", 7, {{0, 0, 0}}, ChartStyle::doubles, {{54'000'000, 54'833'000, 413'335}},
        {{0, 0, 145.606}, {67'000'000, 163, 150}, {79'715'000, 185, 146.279},
         {87'508'381, 204, 138.587}}};
    const auto subtleTimeline = displayTimeline(subtle, 0, 96'000'000);
    expect(subtleTimeline.size() == 3 && subtleTimeline.front().bpm == subtleTimeline.back().bpm
           && tempoCues(subtle, subtleTimeline).empty() && chartStats(subtle, 0).speedChanges == 0,
           "the late Telephone Operator slowdown is below the display threshold and the stall still displays");

    const Chart ramp{"Hard", 10, {{0, 0, 0}}, ChartStyle::single, {{3'900'000, 5'100'000, 200'000}},
        {{0, 0, 302.521}, {800'000, 4, 300.07}, {2'000'000, 10, 214}, {2'280'000, 11, 145},
         {2'695'000, 12, 105}, {3'270'000, 13, 64}, {3'900'000, 14, 300.131}}};
    const auto slowdown = displayTimeline(ramp, 0, 10'000'000);
    expect(slowdown.size() == 7 && slowdown[0].end == 2'000'000 && !slowdown[0].rampTo
           && slowdown[1].rampTo == 145 && slowdown[2].rampTo == 105 && slowdown[3].rampTo == 64
           && slowdown[4].bpm == 64 && !slowdown[4].rampTo && slowdown[5].bpm == 0
           && slowdown[6].bpm == slowdown[0].bpm && slowdown[6].start == 5'100'000
           && chartStats(ramp, 0).speedChanges == 1,
           "a rapid slowdown forms one ramp into a separate stall and the same color resumes");
    const auto rampCues = tempoCues(ramp, slowdown);
    expect(rampCues.size() == 2 && rampCues[0].at == 2'000'000 && std::lround(rampCues[0].changePercent) == -79
           && rampCues[1].at == 5'100'000 && std::lround(rampCues[1].changePercent) == 369,
           "one cue shows the total slowdown through the ramp and another measures the faster tempo on resume");
}

void scrollSpeedTest()
{
    const auto slow = ScrollSpeed::fromSetting("auto-slow");
    const auto medium = ScrollSpeed::fromSetting("auto-medium");
    const auto fast = ScrollSpeed::fromSetting("auto-fast");
    expect(medium.resolve(150) == 150 && medium.resolve(180) == 125 && medium.resolve(174) == 129,
           "auto speed selects a whole percent for each chart's peak BPM");
    expect(slow.resolve(150) == 120 && fast.resolve(150) == 180
           && slow.resolve(900) == 50 && fast.resolve(60) == 400 && medium.resolve(0) == 100,
           "auto presets use distinct targets, respect scroll limits and fall back at missing tempos");
    expect(ScrollSpeed::fromSetting(medium.setting()) == medium && ScrollSpeed::fromSetting("125").resolve(180) == 125,
           "auto presets round-trip and existing profile settings remain fixed percentages");
    const auto fixed = ScrollSpeed::fromSetting("137");
    expect(fixed.atSlot(fixed.slot()).resolve(180) == 137 && fixed.stepped(-1).resolve(180) == 112,
           "manual options preserve fixed speeds between the menu's 25 percent increments");
    const auto minimum = ScrollSpeed::fromSetting("50");
    expect(minimum.stepped(-1) == fast && fast.stepped(-1) == medium && medium.stepped(-1) == slow
           && slow.stepped(-1) == slow && fast.stepped(1) == minimum,
           "the speed strip connects the auto presets and the manual options");

    const Chart chart{"Easy", 3, {{500'000, 500'000, 0}, {1'900'000, 1'900'000, 1}}, ChartStyle::single, {},
        {{0, 0, 400}, {500'000, 3, 150}, {900'000, 4, 155}, {1'400'000, 5, 100}, {1'800'000, 6, 150}}};
    expect(chartBpmRange(chart) == std::array{100.0, 155.0} && medium.resolve(chartBpmRange(chart)[1]) == 145,
           "auto speed uses the raw peak even when display tempos merge and ignores the lead-in BPM");
}

void introTempoTest()
{
    Temp temp;
    write(temp.path / "audio.ogg", "");
    const auto file = temp.path / "intro.sm";
    write(file, R"(
#MUSIC:audio.ogg;
#BPMS:0=90,2=120,8=180;
#STOPS:1=0.5;
#NOTES:dance-single::Easy:3:0,0,0,0,0:
0000
0000
1000
0000
,
0100
0000
0010
0000
,
0001
0000
0000
0000
;
)");
    const auto library = loadLibrary(file, {});
    const auto& song = library.songs.at(0);
    const auto& chart = song.charts.front();
    expect(song.bpmRange == std::array{120.0, 180.0} && chart.tempo.front().bpm == 90,
           "song BPM range excludes tempos before the first arrow and preserves the exact timing map");
    const auto spans = displayTimeline(chart, 0, 7'000'000);
    const auto cues = tempoCues(chart, spans);
    expect(spans.size() == 4 && spans[0].bpm == 120 && spans[1].bpm == 0
           && spans[2].bpm == 120 && spans[3].bpm == 180 && cues.size() == 1
           && std::lround(cues[0].changePercent) == 50 && chartStats(chart, 0).speedChanges == 1,
           "the first arrow sets the display baseline and a later change and the early stall still count");

    const Chart couples{"Easy", 3, {{0, 0, 0}, {3'000'000, 3'000'000, 4}}, ChartStyle::couples, {},
        {{0, 0, 120}, {2'000'000, 4, 180}}};
    expect(chartStats(couples, 0).speedChanges == 1 && chartStats(couples, 1).speedChanges == 0,
           "Couples uses each pad's first arrow for chart stats");
}

void learningTest()
{
    LearningProgress progress;
    const auto unlocked = [&](int column) { return learningColumnUnlocked(column, progress, {}); };
    expect(unlocked(0) && !unlocked(1), "First steps is open to a new dancer");
    for (int column = 0; column + 1 < static_cast<int>(learningColumns.size()); ++column) {
        for (const auto& entry : lessons()) {
            if (entry.column != column) continue;
            progress[std::string(entry.id)] = {lessonPassingScore - 10, false};
            expect(!unlocked(column + 1), "the next column stays locked while any lesson is uncleared");
            progress[std::string(entry.id)] = {lessonPassingScore, true};
        }
        expect(unlocked(column + 1), "clearing the last lesson opens the next column");
    }

    const int intermediate = lesson(Skill::gallops).column;
    const LearningUnlocks dojo{std::string(learningColumns[intermediate].id)};
    expect(learningColumnUnlocked(intermediate, {}, dojo)
           && !learningColumnUnlocked(intermediate - 1, {}, dojo)
           && !learningColumnUnlocked(intermediate + 1, {}, dojo),
           "a dojo visit opens the selected column without granting clears");
    LearningProgress placement;
    for (const auto& entry : lessons())
        if (entry.column == intermediate) placement[std::string(entry.id)] = {lessonPassingScore, true};
    expect(learningColumnUnlocked(intermediate + 1, placement, dojo),
           "clearing a dojo-opened column starts normal progression without needing earlier clears");

    const LearningProgress legacy{{"fast-drills", {650'000, false}}};
    expect(learningColumnUnlocked(lesson(Skill::fastDrills).column, legacy, {})
           && !lessonPassed(legacy, Skill::fastDrills),
           "an old attempt preserves access to its whole column and keeps its original result");
    expect(moveLessonFocus(Skill::panels, 3) == Skill::quarterTiming
           && moveLessonFocus(Skill::quarterTiming, 1) == Skill::firstSong
           && moveLessonFocus(Skill::quarterTiming, 3) == Skill::alternating
           && moveLessonFocus(Skill::alternating, 1) == Skill::jumps
           && moveLessonFocus(Skill::holds, 3) == Skill::quarterCombos
           && moveLessonFocus(Skill::sideToSide, 1) == Skill::forwardAndBack
           && moveLessonFocus(Skill::forwardAndBack, 1) == Skill::quarterCombos
           && moveLessonFocus(Skill::quarterCombos, 1) == Skill::eighths
           && moveLessonFocus(Skill::eighths, 1) == Skill::eighthTiming
           && moveLessonFocus(Skill::eighthTiming, 3) == Skill::jacks
           && lessonRowsInColumn(0) == 1 && lessonRowsInColumn(1) == 2
           && lessonRowsInColumn(2) == 3 && lessonRowsInColumn(3) == 5,
           "arrows browse columns and individual lesson rows");

    const auto& quarterTiming = lesson(Skill::quarterTiming);
    const auto quarter = syntheticLesson(quarterTiming);
    expect(quarterTiming.showsLiveTiming() && quarterTiming.column == 1
           && !quarter.chart.notes.empty() && std::ranges::all_of(quarter.chart.notes, [&](const Note& note) {
               return note.subdivision == Subdivision::quarter && note.at % quarter.beatPeriod == 0;
           }), "the first timing drill lands every note on the beat in the second column");
    const auto& eighthTiming = lesson(Skill::eighthTiming);
    const auto eighth = syntheticLesson(eighthTiming);
    expect(eighthTiming.showsLiveTiming() && eighthTiming.column == 3
           && eighthTiming.row == lessonRowsInColumn(3) - 1
           && std::ranges::count(eighth.chart.notes, Subdivision::eighth, &Note::subdivision) * 2
              == static_cast<std::ptrdiff_t>(eighth.chart.notes.size())
           && std::ranges::all_of(eighth.chart.notes, [&](const Note& note) {
               const auto phase = note.at % eighth.beatPeriod;
               return (note.subdivision == Subdivision::quarter && phase == 0)
                   || (note.subdivision == Subdivision::eighth && phase == eighth.beatPeriod / 2);
           }), "the last Beginner drill practices an equal number of on-beat and offbeat steps");

    for (const auto skill : {Skill::panels, Skill::firstSong, Skill::alternating, Skill::jumps, Skill::holds,
                            Skill::sideToSide, Skill::forwardAndBack}) {
        const auto exercise = syntheticLesson(lesson(skill));
        const auto& notes = exercise.chart.notes;
        const auto tight = std::ranges::adjacent_find(notes, [&](const Note& first, const Note& next) {
            return first.at != next.at && next.at - first.at < 2 * exercise.beatPeriod;
        });
        expect(tight == notes.end(), "isolated steps and jumps leave at least two beats before the next row");
    }
    for (const auto skill : {Skill::quarterCombos, Skill::eighths}) {
        const auto exercise = syntheticLesson(lesson(skill));
        int run = 1, longest = 1;
        for (std::size_t i = 1; i < exercise.chart.notes.size(); ++i) {
            const auto gap = exercise.chart.notes[i].at - exercise.chart.notes[i - 1].at;
            expect(gap <= exercise.beatPeriod || gap >= 2 * exercise.beatPeriod, "beginner combinations have a deliberate rest");
            run = gap <= exercise.beatPeriod ? run + 1 : 1;
            longest = std::max(longest, run);
        }
        expect(longest == 3, "quarter and eighth note practice tops out at three steps before a rest");
    }

    const auto& crossover = lesson(Skill::crossovers);
    const auto drill = syntheticLesson(crossover);
    expect(drill.chart.notes.front().at == drill.beatPeriod * 4 && drill.chart.notes.size() == drill.feet.size()
           && drill.feet[0] == Foot::left && drill.feet[2] == Foot::left
           && drill.chart.notes[2].lane == 3 && drill.feet[10] == Foot::right,
           "synthetic drills have a count-in and preserve their authored and mirrored feet");

    const auto gallop = syntheticLesson(lesson(Skill::gallops));
    const auto& gallopNotes = gallop.chart.notes;
    struct GallopPattern { Subdivision lead, follow; int firstSixteenth; };
    constexpr std::array patterns{
        GallopPattern{Subdivision::sixteenth, Subdivision::quarter, 3},
        GallopPattern{Subdivision::quarter, Subdivision::sixteenth, 0},
        GallopPattern{Subdivision::sixteenth, Subdivision::eighth, 1},
        GallopPattern{Subdivision::eighth, Subdivision::sixteenth, 2},
    };
    constexpr std::size_t pairsPerFoot = 4, notesPerPattern = 4 * pairsPerFoot;
    expect(gallopNotes.size() == patterns.size() * notesPerPattern && gallop.feet.size() == gallopNotes.size(),
           "Gallops practices each of the four patterns with both feet leading");
    for (std::size_t phase = 0; phase < patterns.size(); ++phase) {
        const auto [lead, follow, firstSixteenth] = patterns[phase];
        const auto start = phase * notesPerPattern;
        if (phase > 0)
            expect(gallopNotes[start].at - gallopNotes[start - 1].at >= 2 * gallop.beatPeriod,
                   "a rest separates each new gallop rhythm");
        for (std::size_t pair = 0; pair < 2 * pairsPerFoot; ++pair) {
            const auto i = start + 2 * pair;
            const auto& first = gallopNotes[i];
            const auto& second = gallopNotes[i + 1];
            expect(first.subdivision == lead && second.subdivision == follow
                   && first.at % gallop.beatPeriod == firstSixteenth * gallop.beatPeriod / 4
                   && second.at - first.at == gallop.beatPeriod / 4 && first.lane != second.lane,
                   "Gallops places each sixteenth-spaced pair in the expected part of the beat");
            expect(gallop.feet[i] == (pair < pairsPerFoot ? Foot::left : Foot::right)
                   && gallop.feet[i] != gallop.feet[i + 1],
                   "the mirrored phrase changes which foot leads each gallop");
        }
    }

    const auto syncopation = syntheticLesson(lesson(Skill::syncopation));
    const auto suggested = suggestFeet(syncopation.chart);
    expect(suggested.size() == syncopation.chart.notes.size(), "Syncopation has one suggestion per step");
    for (std::size_t i = 0; i < suggested.size(); ++i) {
        const auto foot = suggested[i];
        const auto lane = syncopation.chart.notes[i].lane;
        expect(foot != Foot::none && (lane != 0 || foot == Foot::left) && (lane != 3 || foot == Foot::right),
               "automatic foot cues avoid crossovers in both Syncopation phrases");
    }
    for (const auto& entry : lessons()) {
        if (!entry.bpm) continue;
        const auto exercise = syntheticLesson(entry);
        auto chart = exercise.chart;
        expect(!chart.notes.empty() && std::ranges::is_sorted(chart.notes, {}, &Note::at)
               && chart.notes.back().ends < exercise.beatPeriod * exercise.beats, "each drill fits its generated audio");
        Judge judge(chart);
        struct Edge { Microseconds at; int lane; bool down; };
        std::vector<Edge> edges;
        for (const auto& note : chart.notes) {
            edges.push_back({note.at, note.lane, true});
            edges.push_back({note.ends + 1'000, note.lane, false});
        }
        std::ranges::sort(edges, {}, &Edge::at);
        for (const auto& edge : edges) judge.input(edge.at, edge.lane, edge.down);
        judge.advance(exercise.beats * exercise.beatPeriod);
        const auto result = gradeLesson(entry, chart, judge);
        if (!result.passed || result.score != 1'000'000)
            throw std::runtime_error(std::string(entry.title) + " should be clearable with a perfect score");
    }

    const Chart panelChart{"Test", 0, {{0, 0, 0}, {10'000, 10'000, 1}, {20'000, 20'000, 2}, {30'000, 30'000, 3}}};
    Judge missedPanel(panelChart);
    for (const auto& note : std::span(panelChart.notes).first(3)) missedPanel.input(note.at, note.lane, true);
    missedPanel.advance(1'000'000);
    expect(gradeLesson(lesson(Skill::firstSong), panelChart, missedPanel).passed
           && !gradeLesson(lesson(Skill::panels), panelChart, missedPanel).passed,
           "a B-level score can clear a grade lesson but still fail a binary check");

    const auto& phrasing = lesson(Skill::phrasing);
    expect(!lessonRecording(phrasing, {}), "song excerpts are unavailable without the matching chart");
    Library library;
    Song song;
    song.title = "Deep In You";
    song.music = "fixture.ogg";
    song.musicDuration = 45'000'000;
    Chart chart{"Standard", 7, {}, ChartStyle::single, {}, {{0, 0, 120}}};
    for (int beat = 50; beat <= 76; ++beat) chart.notes.push_back({beat * 500'000LL, beat * 500'000LL, beat % 4});
    song.charts.push_back(chart);
    library.songs.push_back(song);
    const auto excerpt = lessonRecording(phrasing, library);
    expect(excerpt && excerpt->first == 28'000'000 && excerpt->chart.notes.size() == 16
           && excerpt->chart.notes.back().at == 35'500'000 && excerpt->end > excerpt->chart.notes.back().at,
           "excerpt selection matches title and difficulty aliases and cuts at the authored beats");
    Library bundled;
    song.title = phrasing.bundledSource.title;
    auto& bundledChart = song.charts.front();
    bundledChart.difficulty = phrasing.bundledSource.difficulty;
    bundledChart.notes.clear();
    for (int beat = 0; beat < 40; ++beat)
        bundledChart.notes.push_back({beat * 500'000LL, beat * 500'000LL, beat % 4});
    bundled.songs.push_back(std::move(song));
    const auto preferred = lessonRecording(phrasing, library, &bundled);
    expect(preferred && !preferred->bundled && preferred->song == &library.songs.front(),
           "the installed excerpt takes precedence when both recordings are available");
    library.songs.front().charts.front().style = ChartStyle::doubles;
    expect(!lessonRecording(phrasing, library), "a Double chart is not substituted for a Singles lesson");
    const auto fallback = lessonRecording(phrasing, library, &bundled);
    expect(fallback && fallback->bundled && fallback->first == 6'000'000 && fallback->chart.notes.size() == 24,
           "the bundled chart supplies its own slice when the installed Singles chart is unavailable");

    const auto& gallops = lesson(Skill::gallops);
    Library gallopLibrary;
    Chart gallopChart{"Expert", 8, {{6'000'000, 6'000'000, 1}}, ChartStyle::single, {}, {{0, 0, 120}}};
    for (int beat = 13; beat <= 28; ++beat) {
        const auto at = beat * 500'000LL;
        gallopChart.notes.push_back({at - 125'000, at - 125'000, 0, Subdivision::sixteenth});
        gallopChart.notes.push_back({at, at, 3});
    }
    gallopChart.notes.push_back({14'500'000, 14'500'000, 2});
    gallopLibrary.songs.push_back({});
    auto& cowGirl = gallopLibrary.songs.back();
    cowGirl.title = "Cowgirl";
    cowGirl.music = "fixture.ogg";
    cowGirl.musicDuration = 20'000'000;
    cowGirl.charts.push_back(std::move(gallopChart));
    const auto gallopExcerpt = lessonRecording(gallops, gallopLibrary);
    expect(gallopExcerpt && gallopExcerpt->first == 6'375'000 && gallopExcerpt->chart.notes.size() == 32
           && gallopExcerpt->chart.notes.back().at == 14'000'000,
           "the Gallops excerpt recognizes the alternate title and keeps its first pickup and final landing");
    cowGirl.music.clear();
    expect(!lessonRecording(gallops, gallopLibrary, &bundled) && !gallopNotes.empty(),
           "Gallops retains a generated drill when the optional recording is unavailable");

    Temp temp;
    const auto oldDb = temp.path / "old-records.sqlite3";
    {
        sqlite3* raw{};
        const auto opened = sqlite3_open(oldDb.string().c_str(), &raw);
        const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(raw, sqlite3_close);
        expect(opened == SQLITE_OK && sqlite3_exec(connection.get(),
                   "CREATE TABLE profile_lessons (profile TEXT NOT NULL, lesson TEXT NOT NULL, "
                   "score INTEGER NOT NULL, passed INTEGER NOT NULL, PRIMARY KEY (profile, lesson));"
                   "INSERT INTO profile_lessons VALUES "
                   "('old','first-song',750000,1),('old','side-to-side',750000,1),"
                   "('old','forward-and-back',750000,1),('old','quarter-combos',750000,1),"
                   "('old','eighths',750000,1),('partial','first-song',500000,0),"
                   "('partial','side-to-side',750000,1);", nullptr, nullptr, nullptr) == SQLITE_OK,
               "seed dancers from before the timing drills");
        SongRecords upgraded(oldDb);
        const auto old = upgraded.learningProgress("old");
        const auto unlocks = upgraded.learningUnlocks("old");
        expect(learningColumnUnlocked(2, old, unlocks) && learningColumnUnlocked(4, old, unlocks)
               && !lessonPassed(old, Skill::quarterTiming) && !lessonPassed(old, Skill::eighthTiming),
               "old dancers keep previously earned columns and can still play the new drills for credit");
        const auto partial = upgraded.learningProgress("partial");
        const auto partialUnlocks = upgraded.learningUnlocks("partial");
        expect(!learningColumnUnlocked(2, partial, partialUnlocks)
               && !learningColumnUnlocked(4, partial, partialUnlocks),
               "the upgrade preserves completed columns only");
        upgraded.recordLesson("new", "first-song", {750'000, true});
    }
    {
        SongRecords upgraded(oldDb);
        const auto progress = upgraded.learningProgress("new");
        expect(!learningColumnUnlocked(2, progress, upgraded.learningUnlocks("new")),
               "new dancers clear the timing lesson before the next column opens, even after reopening");
    }
    const auto db = temp.path / "records.sqlite3";
    {
        SongRecords records(db);
        records.recordLesson("left", "jacks", {750'000, true});
        records.recordLesson("left", "jacks", {500'000, false});
        records.recordLesson("right", "jacks", {650'000, false});
        const int advanced = lesson(Skill::bursts).column;
        records.unlockLearningColumn("right", advanced);
        records.unlockLearningColumn("right", advanced);
    }
    {
        sqlite3* raw{};
        const auto opened = sqlite3_open(db.string().c_str(), &raw);
        const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> connection(raw, sqlite3_close);
        expect(opened == SQLITE_OK && sqlite3_exec(connection.get(),
                   "INSERT INTO profile_lesson_unlocks VALUES ('legacy', 'gallops')", nullptr, nullptr, nullptr) == SQLITE_OK,
               "seed a saved individual unlock from the old schema");
    }
    SongRecords restored(db);
    const auto left = restored.learningProgress("left"), right = restored.learningProgress("right");
    expect(left.at("jacks").passed && left.at("jacks").score == 750'000
           && !right.at("jacks").passed && right.at("jacks").score == 650'000,
           "best lesson results survive database reopen independently and cannot be overwritten by lower attempts");
    const auto rightUnlocks = restored.learningUnlocks("right");
    const auto leftUnlocks = restored.learningUnlocks("left");
    const int advanced = lesson(Skill::bursts).column;
    expect(rightUnlocks.size() == 1 && leftUnlocks.empty()
           && learningColumnUnlocked(advanced, right, rightUnlocks)
           && !learningColumnUnlocked(advanced, left, leftUnlocks),
           "column unlocks persist per profile and repeated saves are idempotent");
    expect(!lessonPassed(right, Skill::bursts) && !learningColumnUnlocked(advanced + 1, right, rightUnlocks),
           "manual unlocks grant access while the next column still requires clears");
    const auto oldUnlocks = restored.learningUnlocks("legacy");
    expect(learningColumnUnlocked(intermediate, {}, oldUnlocks)
           && !learningColumnUnlocked(intermediate + 1, {}, oldUnlocks),
           "individual dojo unlocks from old profiles grant access to the corresponding column");

}

void replayTest()
{
    Temp temp;
    Song song;
    song.title = "Replay fixture";
    song.music = temp.path / "audio";
    write(song.music, "recording identity");
    Chart chart{"Hard", 7, {{0, 0, 0}, {250'000, 750'000, 1, Subdivision::eighth, {500'000}},
                           {1'000'000, 1'000'000, 3}}, ChartStyle::single,
                {{800'000, 900'000, 500'000, 2.125}}, {{0, 0, 120}}, {{750'000, 2}}};
    using enum ReplayAction;
    const std::array events{
        ReplayEvent{-25'000, input, 0, true, true, ReplaySource::pad, 1'000},
        ReplayEvent{0, input, 0, false, false, ReplaySource::pad, 26'000},
        ReplayEvent{250'000, input, 1, true, true, ReplaySource::pad, 276'000},
        ReplayEvent{500'000, pause, -1, false, false, ReplaySource::none, 526'000},
        ReplayEvent{500'000, resume, -1, false, false, ReplaySource::none, 826'000},
        ReplayEvent{725'000, input, 1, false, false, ReplaySource::pad, 1'051'000},
        ReplayEvent{760'000, input, 2, true, true, ReplaySource::keyboard, 1'086'000},
        ReplayEvent{700'000, ignoredInput, 3, true, true, ReplaySource::keyboard, 1'026'000},
        ReplayEvent{1'200'000, advance},
    };
    const auto run = [](Judge& judge, std::span<const ReplayEvent> log) {
        for (const auto& event : log) {
            if (event.action == input) judge.input(event.at, event.lane, event.down);
            else if (event.action == advance) judge.advance(event.at);
            else if (event.action == continueAfterFailure) judge.continueAfterFailure();
        }
    };
    Judge original(chart);
    run(original, events);
    const auto dbFile = temp.path / "replays.sqlite3";
    const std::array tracks{
        ReplayTrack{chart, original, events, "6c656674", 0, ChartStyle::single, &chart, true, 0, FailMode::atEnd, 150, true},
        ReplayTrack{chart, original, {}, "", 1, ChartStyle::single, &chart, false, 250'000, FailMode::atEnd, 100, false},
    };
    ReplayPlay play{song, tracks, 1000, ReplayMode::practice, ReplayEnd::complete,
                    false, 100, 41, -10, -30'000, 0, 1'200'000, 1'200'000, {}};
    {
        ReplayStore store(dbFile);
        store.save(play);
        const std::array duplicatePad{tracks[0], tracks[0]};
        play.tracks = duplicatePad;
        bool rejected = false;
        try { store.save(play); }
        catch (const std::runtime_error&) { rejected = true; }
        expect(rejected, "a failed track insert rejects the entire replay");
    }

    sqlite3* raw{};
    const auto opened = sqlite3_open(dbFile.string().c_str(), &raw);
    const std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    expect(opened == SQLITE_OK, "open saved replay");
    sqlite3_stmt* statement{};
    const auto query = sqlite3_prepare_v2(db.get(),
        "SELECT p.scoring_version, p.rate, t.events, t.score, t.judgments, c.snapshot,"
        " (SELECT count(*) FROM replay_plays), (SELECT count(*) FROM replay_charts)"
        " FROM replay_plays p JOIN replay_tracks t ON t.play=p.id JOIN replay_charts c ON c.id=t.chart ORDER BY t.pad",
        -1, &statement, nullptr);
    const std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> row(statement, sqlite3_finalize);
    expect(query == SQLITE_OK && sqlite3_step(row.get()) == SQLITE_ROW, "find replay and exact chart snapshot");
    const auto text = [&](int column) {
        return std::string(reinterpret_cast<const char*>(sqlite3_column_text(row.get(), column)));
    };
    expect(sqlite3_column_int(row.get(), 0) == Judge::scoringVersion && sqlite3_column_int(row.get(), 1) == 100
               && sqlite3_column_int(row.get(), 6) == 1 && sqlite3_column_int(row.get(), 7) == 1,
           "replays record versions, share chart snapshots, and roll back all rows on failure");
    const auto restoredChart = deserializeChart(text(5));
    const auto restoredEvents = deserializeReplayEvents(text(2));
    expect(serializeChart(restoredChart) == serializeChart(chart) && restoredEvents.size() == events.size()
               && restoredEvents[0].at == -25'000 && restoredEvents[4].elapsed == 826'000
               && restoredEvents[7].action == ignoredInput && restoredEvents[7].at < restoredEvents[6].at,
           "replays preserve normalized timing and event order");
    Judge restored(restoredChart);
    run(restored, restoredEvents);
    expect(restored.result().arcadeScore == sqlite3_column_int(row.get(), 3)
               && restored.result().judgments == original.result().judgments
               && restored.taps().front().error == -25'000 && restored.mineHit(0)
               && restored.state(1) == NoteState::hit && restored.state(2) == NoteState::miss
               && text(4).find("\"noteStates\":\"223\"") != std::string::npos,
           "replay rejudges the same taps, hold, mine, miss, and score");
    expect(sqlite3_step(row.get()) == SQLITE_ROW && deserializeReplayEvents(text(2)).empty()
               && sqlite3_step(row.get()) == SQLITE_DONE,
           "the second dancer's zero-input track is persisted");
}

}  // namespace

int main()
{
    try {
        importTest();
        itgCompatibilityTest();
        judgeTest();
        comboHistoryTest();
        perfectComboTest();
        playStyleTest();
        calibrationTest();
        frameTimingTest();
        subdivisionTest();
        sessionTest();
        menuMotionTest();
        menuPadPressTest();
        footworkTest();
        pointersAndGradesTest();
        chartPreviewStatsTest();
        displayTempoTest();
        scrollSpeedTest();
        introTempoTest();
        learningTest();
        replayTest();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

