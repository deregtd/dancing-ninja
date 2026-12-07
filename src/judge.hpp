#pragma once

#include "chart.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace dancing_ninja {

enum class NoteState { pending, holding, hit, miss, dropped };
enum class Judgment { marvelous, perfect, great, good, miss, ok, ng, mine };
enum class FailMode { immediate, immediateContinue, atEnd };

inline constexpr std::array<Microseconds, 4> tapWindows{16'667, 33'333, 91'667, 141'667};
const char* judgmentName(Judgment judgment);

struct Result {
    static constexpr int maxLife = 1000;
    static constexpr int initialLife = maxLife / 2;

    int hits{}, misses{}, holds{}, dropped{}, minesHit{};
    int combo{}, bestCombo{};
    int points{}, possible{}, arcadeScore{};
    int life{initialLife};
    bool failed{};
    std::array<int, 7> judgments{};
    double percent() const { return possible ? 100.0 * points / possible : 0; }
    const char* grade() const;
};

struct LifeChange {
    Microseconds at{};
    int level{};
};

struct ComboSpan {
    Microseconds start{}, end{};
    int count{};
};

struct JudgedTap {
    Microseconds at{}, error{};
    int lane{};
    Judgment judgment{};
};

class Judge {
public:
    static constexpr int scoringVersion = 1;
    static constexpr Microseconds hitWindow = tapWindows.back();
    static constexpr Microseconds holdGrace = 60'000;
    static constexpr Microseconds rollWindow = 500'000;
    static constexpr Microseconds mineWindow = 90'000;

    explicit Judge(const Chart& chart, FailMode failMode = FailMode::atEnd);
    std::optional<JudgedTap> input(Microseconds at, int lane, bool down);
    void advance(Microseconds at);
    NoteState state(std::size_t note) const { return states_[note]; }
    bool mineHit(std::size_t mine) const { return minesHit_[mine]; }
    const Result& result() const { return result_; }
    bool perfectCombo() const;
    bool eliminated() const { return failMode_ == FailMode::immediate && result_.failed; }
    void continueAfterFailure() { if (failMode_ == FailMode::immediate) failMode_ = FailMode::immediateContinue; }
    std::optional<Microseconds> failedAt() const { return failedAt_; }
    const std::vector<JudgedTap>& taps() const { return taps_; }
    const std::vector<LifeChange>& lifeChanges() const { return lifeChanges_; }
    const std::vector<ComboSpan>& comboSpans() const { return comboSpans_; }
    std::optional<Microseconds> holdCompletedAt(int lane) const { return holdCompletedAt_[lane]; }
    bool lastJudgmentWasMiss() const { return hasFeedback_ && feedback_ == Judgment::miss; }
    const char* feedback() const { return hasFeedback_ ? judgmentName(feedback_) : ""; }
    Microseconds feedbackTime() const { return feedbackAt_; }

private:
    struct Row {
        Microseconds at{};
        int pending{}, base{};
        Judgment worst{Judgment::marvelous};
    };

    void advanceLane(int lane, Microseconds at);
    void advanceMines(int lane, Microseconds at);
    void changeLife(int delta, Microseconds at);
    void closeTap(std::size_t index, Judgment judgment, Microseconds at);
    void score(Judgment judgment, int base, Microseconds at, bool missedHead = false);

    const Chart& chart_;
    FailMode failMode_;
    std::vector<NoteState> states_;
    std::array<std::vector<std::size_t>, 8> lanes_;
    std::array<std::size_t, 8> next_{};
    std::array<bool, 8> down_{};
    std::array<Microseconds, 8> pressedAt_{};
    std::array<std::vector<std::size_t>, 8> mines_;
    std::array<std::size_t, 8> nextMine_{};
    std::vector<bool> minesHit_;
    std::array<std::optional<Microseconds>, 8> holdCompletedAt_{};
    std::vector<Row> rows_;
    std::vector<std::size_t> rowByNote_;
    std::vector<int> holdBase_;
    std::vector<std::size_t> missedHolds_;
    std::vector<JudgedTap> taps_;
    std::vector<LifeChange> lifeChanges_;
    ComboSpan currentCombo_;
    std::vector<ComboSpan> comboSpans_;
    std::optional<Microseconds> failedAt_;
    Result result_;
    Judgment feedback_{};
    Microseconds feedbackAt_{};
    bool hasFeedback_{};
};

}  // namespace dancing_ninja
