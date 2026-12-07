#pragma once

#include <cmath>
#include <cstdint>

namespace dancing_ninja {

class MenuSpring {
public:
    void snap(double target)
    {
        target_ = start_ = target;
        velocity_ = 0;
    }

    void move(double target, std::uint64_t now)
    {
        if (target == target_) return;
        const auto current = sample(now);
        start_ = current.position;
        velocity_ = current.velocity;
        target_ = target;
        at_ = now;
    }

    double position(std::uint64_t now) const { return sample(now).position; }
    double target() const { return target_; }

private:
    struct Sample { double position{}, velocity{}; };

    Sample sample(std::uint64_t now) const
    {
        const double seconds = now > at_ ? (now - at_) / 1e9 : 0;
        if (seconds >= 0.46) return {target_, 0};
        // Critically damped motion. Retargeting carries over the current velocity.
        constexpr double stiffness = 21;
        const double distance = start_ - target_;
        const double slope = velocity_ + stiffness * distance;
        const double remaining = distance + slope * seconds;
        const double decay = std::exp(-stiffness * seconds);
        return {target_ + remaining * decay, (slope - stiffness * remaining) * decay};
    }

    double start_{}, target_{}, velocity_{};
    std::uint64_t at_{};
};

inline int wrappedOption(std::int64_t index, int count)
{
    const auto wrapped = index % count;
    return static_cast<int>(wrapped < 0 ? wrapped + count : wrapped);
}

}  // namespace dancing_ninja
