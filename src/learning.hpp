#pragma once

#include "session.hpp"
#include "judge.hpp"

#include <array>
#include <map>
#include <set>
#include <string_view>

namespace dancing_ninja {

enum class Skill {
    panels, quarterTiming, firstSong,
    alternating, jumps, holds,
    sideToSide, forwardAndBack, quarterCombos, eighths, eighthTiming,
    crossovers, gallops, syncopation, jacks,
    footswitches, bursts, phrasing, triplets,
    crossoverFlow, fastDrills, stops, stamina,
    count
};

enum class LessonGoal { grade, panels, holds };

struct LessonSource {
    std::string_view title, difficulty, alternateDifficulty;
    double firstBeat{}, endBeat{};
    std::string_view instruction{}, alternateTitle{};

    std::string_view displayDifficulty() const
    {
        return alternateDifficulty.empty() ? difficulty : alternateDifficulty;
    }
};

struct Lesson {
    Skill skill;
    std::string_view id, title, instruction;
    int column{}, row{};
    LessonGoal goal{LessonGoal::grade};
    int bpm{};
    LessonSource source{};
    LessonSource bundledSource{};

    bool showsLiveTiming() const { return skill == Skill::quarterTiming || skill == Skill::eighthTiming; }
};

inline constexpr int lessonPassingScore = 700'000;
inline constexpr int lessonMasteryScore = 990'000;
inline constexpr int lessonCount = static_cast<int>(Skill::count);

struct LessonColumn {
    std::string_view id, title;
};

inline constexpr std::array learningColumns{
    LessonColumn{"column:first-steps", "First steps"},
    LessonColumn{"column:on-the-beat", "On the beat"},
    LessonColumn{"column:getting-started", "Getting started"},
    LessonColumn{"column:beginner", "Beginner"},
    LessonColumn{"column:intermediate", "Intermediate"},
    LessonColumn{"column:advanced", "Advanced"},
    LessonColumn{"column:expert", "Expert"},
};

struct LessonResult {
    int score{};
    bool passed{};
};

using LearningProgress = std::map<std::string, LessonResult, std::less<>>;
using LearningUnlocks = std::set<std::string, std::less<>>;

struct LessonRecording {
    const Song* song{};
    Chart chart;
    Microseconds first{}, end{};
    bool bundled{};
};

struct SyntheticLesson {
    Chart chart;
    std::vector<Foot> feet;
    Microseconds beatPeriod{};
    int beats{};
};

const std::array<Lesson, lessonCount>& lessons();
const Lesson& lesson(Skill skill);
bool learningColumnUnlocked(int column, const LearningProgress& progress, const LearningUnlocks& unlocks);
bool lessonPassed(const LearningProgress& progress, Skill skill);
int lessonRowsInColumn(int column);
Skill moveLessonFocus(Skill from, int lane);
std::optional<LessonRecording> lessonRecording(const Lesson& lesson, const Library& library, const Library* bundled = nullptr);
SyntheticLesson syntheticLesson(const Lesson& lesson);
LessonResult gradeLesson(const Lesson& lesson, const Chart& chart, const Judge& judge);

}  // namespace dancing_ninja
