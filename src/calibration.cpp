#include "calibration.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace dancing_ninja {
namespace {

Microseconds median(std::span<Microseconds> values)
{
    std::ranges::sort(values);
    const auto middle = values.size() / 2;
    return values.size() % 2 ? values[middle] : (values[middle - 1] + values[middle]) / 2;
}

std::optional<OffsetEstimate> estimate(std::vector<Microseconds> errors, int minimum,
                                       Microseconds tolerance, Microseconds maxDeviation)
{
    const auto count = static_cast<int>(errors.size());
    if (count < minimum) return std::nullopt;
    const auto center = median(errors);
    std::erase_if(errors, [=](Microseconds error) { return std::abs(error - center) > tolerance; });
    const auto used = static_cast<int>(errors.size());
    if (used < minimum || used * 3 < count * 2) return std::nullopt;
    const auto offset = median(errors);
    for (auto& error : errors) error = std::abs(error - offset);
    const auto deviation = median(errors);
    if (deviation > maxDeviation) return std::nullopt;
    return OffsetEstimate{static_cast<int>(std::lround(offset / 1000.0)), used,
                          static_cast<int>(std::lround(deviation / 1000.0))};
}

}  // namespace

std::optional<int> songTimingCorrection(std::span<const std::span<const JudgedTap>> players)
{
    std::vector<Microseconds> centers;
    centers.reserve(players.size());
    for (const auto taps : players) {
        if (taps.empty()) continue;
        std::vector<Microseconds> errors;
        errors.reserve(taps.size());
        std::ranges::transform(taps, std::back_inserter(errors), &JudgedTap::error);
        centers.push_back(median(errors));
    }
    if (centers.empty()) return std::nullopt;
    return static_cast<int>(std::lround(median(centers) / 1000.0));
}

bool TapCalibration::tap(Microseconds audioPosition, int lane)
{
    if ((lane != 0 && lane != 3) || audioPosition < countInBeats * beatPeriod - tapWindow
        || audioPosition > finishAt) return false;
    // Each foot recurs at 1 s even though the combined pattern is 120 BPM.
    // Matching the lane gives a wider unambiguous window than nearest click.
    const int parity = lane == 3 ? 1 : 0;
    const auto beat = 2 * ((audioPosition - parity * beatPeriod + beatPeriod) / (2 * beatPeriod)) + parity;
    if (beat < countInBeats || beat >= totalBeats) return false;

    const auto error = audioPosition - beat * beatPeriod;
    auto& recorded = errors_[beat - countInBeats];
    if (recorded || std::abs(error) > tapWindow) return false;
    recorded = error;
    ++count_;
    return true;
}

std::optional<OffsetEstimate> TapCalibration::estimate() const
{
    std::vector<Microseconds> errors;
    for (const auto& error : errors_) {
        if (error) errors.push_back(*error);
    }

    return dancing_ninja::estimate(std::move(errors), minimumTaps, 70'000, 38'000);
}

SongCalibration::SongCalibration(int initialOffsetMs)
    : anchorOffset_(initialOffsetMs * 1000LL), targetOffset_(anchorOffset_)
{
}

Microseconds SongCalibration::offsetAt(Microseconds audioTime) const
{
    constexpr Microseconds slewMsPerSecond = 80;
    const auto travel = std::max<Microseconds>(0, audioTime - anchorTime_) * slewMsPerSecond / 1000;
    return anchorOffset_ + std::clamp(targetOffset_ - anchorOffset_, -travel, travel);
}

void SongCalibration::tap(Microseconds noteTime, Microseconds error, Microseconds audioTime)
{
    const auto applied = offsetAt(audioTime);
    // Recover the absolute offset for each hit before mixing samples judged with different offsets.
    const auto offset = applied + error;
    if (noteTime >= 0 && noteTime < duration) errors_.try_emplace(noteTime, offset);

    if (recentErrors_.size() == historySize) recentErrors_.pop_front();
    recentErrors_.push_back(error);
    anchorTime_ = recentOffsets_.empty() ? audioTime : std::max(anchorTime_, audioTime);
    if (recentOffsets_.size() == liveSamples) recentOffsets_.pop_front();
    recentOffsets_.push_back(offset);

    std::array<Microseconds, liveSamples> samples{};
    std::ranges::copy(recentOffsets_, samples.begin());
    anchorOffset_ = applied;
    targetOffset_ = std::clamp<Microseconds>(median(std::span(samples).first(recentOffsets_.size())), -500'000, 500'000);
}

std::optional<OffsetEstimate> SongCalibration::estimate() const
{
    std::vector<Microseconds> errors;
    for (const auto& row : errors_) errors.push_back(row.second);
    return dancing_ninja::estimate(std::move(errors), minimumTaps, 50'000, 28'000);
}

}  // namespace dancing_ninja
