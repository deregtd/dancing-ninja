#pragma once

#include "chart.hpp"

namespace dancing_ninja {

class Judge;

enum class Foot { none, left, right };
enum class StepPattern {
    crossover, footswitch, jack, bracket, doublestep,
    crossoverExit, holdExit, gallop, jump, hold
};

using StepPatterns = unsigned;
constexpr StepPatterns stepPattern(StepPattern pattern) { return 1U << static_cast<unsigned>(pattern); }
const char* stepPatternName(StepPattern pattern);

struct StepPhraseRow {
    Microseconds at{}, setup{};
    std::size_t first{}, end{};
    StepPatterns patterns{};
    float footTravel{}, bodyTravel{}, holdReach{};
    bool holdConstrained{};
};

struct FootworkPlan {
    std::vector<Foot> feet;
    std::vector<StepPhraseRow> rows;
};

FootworkPlan planFootwork(const Chart& chart);
std::vector<Foot> suggestFeet(const Chart& chart);

struct StepAdvice {
    StepPattern pattern{};
    int mistakes{}, opportunities{};
    Microseconds at{}, setup{};
};

std::optional<StepAdvice> repeatedStepMistake(const FootworkPlan& plan, const Judge& judge);

}  // namespace dancing_ninja
