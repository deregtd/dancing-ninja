#include "learning.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <tuple>
#include <utility>

namespace dancing_ninja {
namespace {

using enum Skill;

constexpr std::array<Lesson, lessonCount> catalog{{
    {panels, "panels", "Find the panels", "Match one arrow at a time. Use the gap to find your balance for the next step.",
     0, 0, LessonGoal::panels, 72},
    {quarterTiming, "quarter-timing", "Quarter-note timing", "Step on the kick. Use the live timing mark to adjust your next step.",
     1, 0, LessonGoal::grade, 80},
    {firstSong, "first-song", "First song", "Take one step when the arrow reaches the target. Count along during the rests.",
     1, 1, LessonGoal::grade, 80, {"AFTER THE GAME OF LOVE", "Beginner", {}, 60, 108}},
    {alternating, "alternate", "Alternate feet", "Switch feet on each arrow. Take your time reading the next panel.",
     2, 0, LessonGoal::grade, 84, {"Playa (Original Mix)", "Beginner", {}, 76, 108}},
    {jumps, "jumps", "Jumps", "Land both arrows together. Find your balance before the next step.",
     2, 1, LessonGoal::grade, 82, {"CUTIE CHASER(MORNING MIX)", "Beginner", {}, 144, 168}},
    {holds, "holds", "Holds", "Keep the hold down to its tail. Use your free foot for the other taps.",
     2, 2, LessonGoal::holds, 80, {"SO IN LOVE", "Easy", "Basic", 44, 76}},
    {sideToSide, "side-to-side", "Side-to-side walk", "Shift from Left to Right, then rest before the next pair.",
     3, 0, LessonGoal::grade, 84, {"DO ME (H.I.G.E.O. MIX)", "Beginner", {}, 37, 68,
     "Shift your weight from Left to Right. Give each panel its own foot."}},
    {forwardAndBack, "forward-and-back", "Forward and back", "Give each foot its own panel. Walk between Up and Down in short pairs.",
     3, 1, LessonGoal::grade, 84, {"Let the beat hit em!(CLASSIC R&B STYLE)", "Beginner", {}, 102, 118,
     "Give each foot its own panel. Walk between Up and Down every other beat."}},
    {quarterCombos, "quarter-combos", "Quarter-note combos", "Step once per beat for two or three steps, then take a breath.",
     3, 2, LessonGoal::grade, 86, {"That's The Way (I Like It)", "Easy", "Basic", 56, 88}},
    {eighths, "eighths", "Eighth notes", "Count one-and-two. Try three steps in that rhythm, then rest before the next group.",
     3, 3, LessonGoal::grade, 86, {"DREAM A DREAM", "Medium", "Standard", 100, 120}},
    {eighthTiming, "eighth-timing", "Eighth-note timing", "Count one-and-two-and. Match the kick and the offbeat, and aim for the center of the graph.",
     3, 4, LessonGoal::grade, 88},
    {crossovers, "crossovers", "Crossovers", "Turn at the hips so one foot can reach across. Then unwind.",
     4, 0, LessonGoal::grade, 92, {"STRICTLY BUSINESS", "Easy", "Basic", 84, 116}},
    {gallops, "gallops", "Gallops", "Step twice a sixteenth apart. Finish on the beat, then start on it. Repeat both halfway between beats.",
     4, 1, LessonGoal::grade, 100, {"COW GIRL", "Hard", "Expert", 12.75, 29,
     "Step twice a sixteenth apart. Land the second step on the beat.", "Cowgirl"}},
    {syncopation, "syncopation", "Syncopation", "Keep counting the quarter-note pulse when the steps shift offbeat.",
     4, 2, LessonGoal::grade, 103, {"jane jana", "Medium", "Standard", 128, 160}},
    {jacks, "jacks", "Jacks", "Lift and re-tap the same panel with the same foot.",
     4, 3, LessonGoal::grade, 107, {"SEXY PLANET", "Medium", "Standard", 100, 116}},
    {footswitches, "footswitches", "Footswitches", "Trade feet on the repeated arrow to set up the next step.",
     5, 0, LessonGoal::grade, 98, {"Reach Up", "Medium", "Standard", 156, 172,
     "Trade feet when an Up or Down repeat shows a different foot cue."}},
    {bursts, "bursts", "Sixteenth bursts", "Fit four evenly spaced steps into a beat, then settle back into the pulse.",
     5, 1, LessonGoal::grade, 110, {"Get me in your sight (AMD CANCUN MIX)", "Hard", "Expert", 36, 68}},
    {phrasing, "song-phrasing", "Song phrasing", "Listen for the chorus rhythm. Match the offbeat notes to the music.",
     5, 2, LessonGoal::grade, 0, {"DEEP IN YOU", "Medium", "Standard", 56, 72},
     {"Melodic EDM (Phrasing)", "Medium", {}, 12, 36}},
    {triplets, "triplets", "Triplets", "Fit three evenly spaced steps into one beat, then return to the pulse.",
     5, 3, LessonGoal::grade, 110, {"iFUTURELIST(DDR VERSION)", "Hard", "Expert", 108, 124}},
    {crossoverFlow, "crossover-flow", "Crossover flow", "Read the turn early and keep alternating as you exit into new steps.",
     6, 0, LessonGoal::grade, 0, {"exotic ethnic", "Hard", "Expert", 136, 160},
     {"Melodic EDM (Crossover Flow)", "Hard", {}, 12, 36}},
    {fastDrills, "fast-drills", "Fast drills", "Alternate across the two panels in each run. Read the next pair before it starts.",
     6, 1, LessonGoal::grade, 0, {"Horatio", "Hard", "Expert", 16, 40},
     {"Melodic EDM (Fast Drills)", "Hard", {}, 12, 36}},
    {stops, "stops-and-tempo", "Stops and tempo", "Read the slowdown, wait through the stop, and rejoin at full speed.",
     6, 2, LessonGoal::grade, 0, {"MAX 300", "Hard", "Expert", 284, 324},
     {"Melodic EDM (Stops and Tempo)", "Hard", {}, 12, 38}},
    {stamina, "stamina", "Stamina", "Find the pulse on eighths, then keep your steps compact through the sixteenth-note stream.",
     6, 3, LessonGoal::grade, 126, {"DROP OUT(FROM NONSTOP MEGAMIX)", "Challenge", {}, 140, 180}},
}};

static_assert([] {
    std::array<int, learningColumns.size()> rows{};
    for (int index = 0; index < lessonCount; ++index) {
        const auto& entry = catalog[index];
        if (static_cast<int>(entry.skill) != index || entry.column < 0
            || entry.column >= static_cast<int>(rows.size()) || entry.row != rows[entry.column]) return false;
        ++rows[entry.column];
    }
    return std::ranges::all_of(rows, [](int count) { return count > 0; });
}(), "Each Learning column needs at least one lesson and consecutive rows");

bool equalFolded(std::string_view first, std::string_view second)
{
    return std::ranges::equal(first, second, [](unsigned char a, unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    });
}

enum Lane { L, D, U, R };

struct DrillStep {
    int tick;
    Lane lane;
    int hold{};
    Foot foot{Foot::none};
};

// Twelve ticks per quarter note gives exact grid positions for eighths,
// triplets and sixteenths.
constexpr int ticksPerBeat = 12;
constexpr int countIn = 4;

class Drill {
public:
    explicit Drill(const Lesson& definition)
        : exercise{{"Lesson", 0, {}}, {}, 60'000'000 / definition.bpm, countIn}
    {
        exercise.chart.tempo.push_back({0, 0, static_cast<double>(definition.bpm)});
    }

    void phrase(std::initializer_list<DrillStep> steps, int beats, bool mirror = false)
    {
        for (auto [tick, lane, hold, foot] : steps) {
            const auto time = exercise.beats * exercise.beatPeriod + exercise.beatPeriod * tick / ticksPerBeat;
            const auto end = time + exercise.beatPeriod * hold / ticksPerBeat;
            const auto subdivision = tick % 12 == 0 ? Subdivision::quarter
                : tick % 6 == 0 ? Subdivision::eighth
                : tick % 3 == 0 ? Subdivision::sixteenth : Subdivision::twelfth;
            if (mirror) {
                if (lane == L || lane == R) lane = lane == L ? R : L;
                if (foot != Foot::none) foot = foot == Foot::left ? Foot::right : Foot::left;
            }
            exercise.chart.notes.push_back({time, end, lane, subdivision});
            exercise.feet.push_back(foot);
        }
        exercise.beats += beats;
    }

    void both(std::initializer_list<DrillStep> steps, int beats)
    {
        phrase(steps, beats);
        phrase(steps, beats, true);
    }

    SyntheticLesson finish()
    {
        exercise.beats += 2;
        return std::move(exercise);
    }

private:
    SyntheticLesson exercise;
};

}  // namespace

const std::array<Lesson, lessonCount>& lessons() { return catalog; }

const Lesson& lesson(Skill skill) { return catalog[static_cast<int>(skill)]; }

bool lessonPassed(const LearningProgress& progress, Skill skill)
{
    const auto found = progress.find(lesson(skill).id);
    return found != progress.end() && found->second.passed;
}

bool learningColumnUnlocked(int column, const LearningProgress& progress, const LearningUnlocks& unlocks)
{
    if (column == 0 || unlocks.contains(learningColumns[column].id)) return true;
    // Preserve access from profiles that used the previous lesson-based gates.
    if (std::ranges::any_of(catalog, [&](const Lesson& entry) {
        return entry.column == column && (unlocks.contains(entry.id) || progress.contains(entry.id));
    })) return true;
    return std::ranges::all_of(catalog, [&](const Lesson& entry) {
        return entry.column != column - 1 || lessonPassed(progress, entry.skill);
    });
}

int lessonRowsInColumn(int column)
{
    int rows = 0;
    for (const auto& entry : catalog)
        if (entry.column == column) rows = std::max(rows, entry.row + 1);
    return rows;
}

Skill moveLessonFocus(Skill from, int lane)
{
    const auto& start = lesson(from);
    const bool horizontal = lane == L || lane == R;
    const int direction = lane == L || lane == U ? -1 : 1;
    constexpr int farthest = std::numeric_limits<int>::max();
    auto best = std::tuple{farthest, farthest};
    for (const auto& target : catalog) {
        const int forward = direction * (horizontal ? target.column - start.column : target.row - start.row);
        const int sideways = std::abs(horizontal ? target.row - start.row : target.column - start.column);
        if (forward <= 0 || (!horizontal && sideways != 0)) continue;
        const auto distance = std::tuple{forward, sideways};
        if (distance < best) {
            best = distance;
            from = target.skill;
        }
    }
    return from;
}

namespace {

std::optional<LessonRecording> findLessonRecording(const LessonSource& source, const Library& library)
{
    if (source.title.empty()) return {};
    constexpr double beatTolerance = .001;
    for (const auto& song : library.songs) {
        const bool titleMatches = equalFolded(song.title, source.title)
            || (!source.alternateTitle.empty() && equalFolded(song.title, source.alternateTitle));
        if (!titleMatches || song.music.empty()) continue;
        for (const auto& chart : song.charts) {
            const bool difficultyMatches = equalFolded(chart.difficulty, source.difficulty)
                || (!source.alternateDifficulty.empty() && equalFolded(chart.difficulty, source.alternateDifficulty));
            if (chart.style != ChartStyle::single || !difficultyMatches) continue;
            const auto atBeat = [&](double beat) {
                return std::ranges::lower_bound(chart.notes, beat - beatTolerance, {}, [&](const Note& note) {
                    return beatAtSongTime(chart, note.at);
                });
            };
            const auto first = atBeat(source.firstBeat);
            const auto end = atBeat(source.endBeat);
            if (first == end || (end - first) < 8
                || beatAtSongTime(chart, first->at) >= source.firstBeat + 4
                || beatAtSongTime(chart, chart.notes.back().at) < source.endBeat - beatTolerance) continue;
            const auto tail = std::max_element(first, end, [](const Note& a, const Note& b) {
                return a.ends < b.ends;
            })->ends;
            const auto endTime = tail + 450'000;
            if (song.musicDuration > 0 && endTime > song.musicDuration) continue;
            return LessonRecording{&song,
                {"Lesson", chart.meter, {first, end}, chart.style, chart.freezes, chart.tempo},
                first->at, endTime};
        }
    }
    return {};
}

}  // namespace

std::optional<LessonRecording> lessonRecording(const Lesson& definition, const Library& library, const Library* bundled)
{
    if (const auto installed = findLessonRecording(definition.source, library)) return installed;
    if (bundled) {
        auto fallback = findLessonRecording(definition.bundledSource, *bundled);
        if (fallback) fallback->bundled = true;
        return fallback;
    }
    return {};
}

SyntheticLesson syntheticLesson(const Lesson& definition)
{
    if (definition.bpm == 0) return {};
    Drill drill(definition);
    constexpr auto left = Foot::left, right = Foot::right;
    switch (definition.skill) {
    case panels:
        drill.phrase({{0, L, 0, left}, {48, R, 0, right}, {96, U, 0, left}, {144, D, 0, right},
                      {180, L, 0, left}, {216, D, 0, right}, {252, U, 0, left}, {288, R, 0, right}}, 26);
        break;
    case quarterTiming:
        drill.both({{0, L, 0, left}, {12, R, 0, right}, {24, L, 0, left}, {36, R, 0, right},
                    {60, L, 0, left}, {72, R, 0, right}, {84, L, 0, left}, {96, R, 0, right},
                    {108, L, 0, left}, {120, R, 0, right}}, 12);
        break;
    case firstSong:
        drill.both({{0, L}, {36, R}, {72, L}, {96, R}, {120, U}, {144, D}}, 16);
        break;
    case alternating:
        drill.both({{0, L, 0, left}, {36, R, 0, right}, {60, U, 0, left},
                    {84, R, 0, right}, {120, L, 0, left}, {144, D, 0, right}}, 16);
        break;
    case jumps:
        drill.both({{0, L}, {36, R}, {72, L}, {72, R}, {120, D}, {120, U}}, 14);
        break;
    case holds:
        drill.both({{0, L, 24, left}, {60, R, 36, right}, {84, L, 0, left}}, 12);
        break;
    case sideToSide:
        drill.both({{0, L, 0, left}, {24, R, 0, right}, {60, L, 0, left},
                    {84, R, 0, right}, {120, L, 0, left}, {144, R, 0, right}}, 16);
        break;
    case forwardAndBack:
        drill.both({{0, U, 0, left}, {24, D, 0, right}, {60, U, 0, left},
                    {84, D, 0, right}, {120, U, 0, left}, {144, D, 0, right}}, 16);
        break;
    case quarterCombos:
        drill.both({{0, L, 0, left}, {12, R, 0, right}, {48, L, 0, left}, {60, U, 0, right}, {72, L, 0, left},
                    {108, D, 0, left}, {120, R, 0, right}, {132, L, 0, left}, {156, U, 0, left}, {168, R, 0, right}}, 16);
        break;
    case eighths:
        drill.both({{0, L}, {12, R}, {48, L}, {54, R}, {60, L}, {96, L}, {102, U}, {108, D},
                    {144, L}, {150, R}, {156, L}}, 16);
        break;
    case eighthTiming:
        drill.both({{0, L, 0, left}, {6, R, 0, right}, {12, L, 0, left}, {18, R, 0, right},
                    {36, L, 0, left}, {42, R, 0, right}, {48, L, 0, left}, {54, R, 0, right},
                    {60, L, 0, left}, {66, R, 0, right}, {72, L, 0, left}, {78, R, 0, right}}, 9);
        break;
    case crossovers:
        drill.both({{0, L, 0, left}, {12, D, 0, right}, {24, R, 0, left}, {36, D, 0, right},
                    {48, L, 0, left}, {66, L, 0, left}, {72, D, 0, right}, {78, R, 0, left},
                    {84, D, 0, right}, {90, L, 0, left}}, 10);
        break;
    case gallops: {
        const auto pairs = [&](int leadTick) {
            drill.both({{leadTick, L, 0, left}, {leadTick + 3, R, 0, right},
                        {leadTick + 12, L, 0, left}, {leadTick + 15, U, 0, right},
                        {leadTick + 24, D, 0, left}, {leadTick + 27, R, 0, right},
                        {leadTick + 48, L, 0, left}, {leadTick + 51, D, 0, right}}, 6);
        };
        pairs(9);  // Yellow into the beat.
        drill.phrase({}, 2);
        pairs(0);  // Red leads on the beat.
        drill.phrase({}, 2);
        pairs(3);  // Yellow into the eighth note.
        drill.phrase({}, 2);
        pairs(6);  // Blue leads halfway through the beat.
        break;
    }
    case syncopation:
        drill.both({{0, L}, {18, R}, {30, D}, {36, U}, {48, L}, {66, R},
                    {78, U}, {84, D}}, 8);
        break;
    case jacks:
        drill.both({{0, L, 0, left}, {6, L, 0, left}, {12, R, 0, right}, {24, U, 0, left},
                    {30, U, 0, left}, {36, R, 0, right}, {48, L, 0, left}, {54, L, 0, left},
                    {60, L, 0, left}, {72, R, 0, right}}, 8);
        break;
    case footswitches:
        drill.both({{0, L, 0, left}, {12, D, 0, right}, {24, D, 0, left}, {36, R, 0, right},
                    {48, L, 0, left}, {54, U, 0, right}, {60, U, 0, left}, {66, R, 0, right}}, 8);
        break;
    case bursts:
        drill.both({{0, L}, {3, R}, {6, L}, {9, R}, {12, L}, {24, R}, {36, L}, {39, U},
                    {42, D}, {45, R}, {48, L}, {60, R}, {72, L}, {75, R}, {78, U}, {81, R}, {84, L}}, 8);
        break;
    case triplets:
        drill.both({{0, L}, {4, R}, {8, L}, {12, R}, {24, L}, {28, U}, {32, D}, {36, R},
                    {48, L}, {52, R}, {56, L}, {60, R}, {64, U}, {68, R}, {72, L}}, 8);
        break;
    case stamina:
        drill.phrase({{0, L}, {6, R}, {12, L}, {18, U}, {24, D}, {30, R}, {36, L}, {42, U},
                      {48, D}, {54, R}, {60, L}, {66, R}, {72, U}, {78, R}, {84, D}, {90, R}}, 8);
        for (int phrase = 0; phrase < 6; ++phrase) {
            drill.phrase({{0, L}, {3, R}, {6, L}, {9, U}, {12, D}, {15, R}, {18, L}, {21, U},
                          {24, D}, {27, R}, {30, L}, {33, R}, {36, U}, {39, R}, {42, D}, {45, R}}, 4);
            drill.phrase({{0, L}, {3, U}, {6, D}, {9, R}, {12, L}, {15, R}, {18, U}, {21, R},
                          {24, D}, {27, U}, {30, L}, {33, R}, {36, D}, {39, R}, {42, L}, {45, R}}, 4);
        }
        break;
    default: break;
    }
    return drill.finish();
}

LessonResult gradeLesson(const Lesson& definition, const Chart& chart, const Judge& judge)
{
    const auto& score = judge.result();
    bool passed = score.arcadeScore >= lessonPassingScore;
    if (definition.goal == LessonGoal::panels) {
        unsigned panels{};
        for (const auto& hit : judge.taps()) panels |= 1u << hit.lane;
        passed = panels == 0b1111;
    } else if (definition.goal == LessonGoal::holds) {
        const auto holds = std::ranges::count_if(chart.notes, [](const Note& note) { return note.ends > note.at; });
        passed = holds > 0 && score.holds == holds && score.misses == 0;
    }
    return {score.arcadeScore, passed};
}

}  // namespace dancing_ninja
