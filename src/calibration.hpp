#pragma once

#include "judge.hpp"

#include <array>
#include <deque>
#include <map>
#include <optional>
#include <span>

namespace dancing_ninja {

struct OffsetEstimate {
    int milliseconds{};
    int taps{};
    int deviationMs{};
};

std::optional<int> songTimingCorrection(std::span<const std::span<const JudgedTap>> players);

class TapCalibration {
public:
    static constexpr Microseconds beatPeriod = 500'000;
    static constexpr Microseconds tapWindow = 350'000;
    static constexpr int countInBeats = 4;
    static constexpr int measuredBeats = 40;
    static constexpr int totalBeats = countInBeats + measuredBeats;
    static constexpr int minimumTaps = 24;
    static constexpr Microseconds finishAt = (totalBeats - 1) * beatPeriod + tapWindow + 20'000;

    static constexpr int laneForBeat(int beat) { return beat % 2 ? 3 : 0; }
    bool tap(Microseconds audioPosition, int lane);
    int count() const { return count_; }
    std::optional<OffsetEstimate> estimate() const;

private:
    std::array<std::optional<Microseconds>, measuredBeats> errors_{};
    int count_{};
};

class SongCalibration {
public:
    static constexpr Microseconds duration = 30'000'000;
    static constexpr int minimumTaps = 12;
    static constexpr std::size_t historySize = 10;

    explicit SongCalibration(int initialOffsetMs = 0);
    void tap(Microseconds noteTime, Microseconds error, Microseconds audioTime);
    Microseconds offsetAt(Microseconds audioTime) const;
    const std::deque<Microseconds>& recentErrors() const { return recentErrors_; }
    int count() const { return static_cast<int>(errors_.size()); }
    std::optional<OffsetEstimate> estimate() const;

private:
    static constexpr std::size_t liveSamples = 5;
    std::map<Microseconds, Microseconds> errors_;
    std::deque<Microseconds> recentErrors_, recentOffsets_;
    Microseconds anchorTime_{}, anchorOffset_{}, targetOffset_{};
};

}  // namespace dancing_ninja
