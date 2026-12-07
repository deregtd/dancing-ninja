#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>

namespace dancing_ninja {

struct AutoScrollPreset {
    std::string_view setting, label;
    int targetBpm;
};

inline constexpr std::array autoScrollPresets{
    AutoScrollPreset{"auto-slow", "Auto Slow", 180},
    AutoScrollPreset{"auto-medium", "Auto Medium", 225},
    AutoScrollPreset{"auto-fast", "Auto Fast", 270},
};

class ScrollSpeed {
public:
    static constexpr int minPercent = 50, maxPercent = 400, step = 25;
    static constexpr int autoCount = static_cast<int>(autoScrollPresets.size());
    static constexpr int choiceCount = autoCount + (maxPercent - minPercent) / step + 1;

    ScrollSpeed() = default;

    static ScrollSpeed fromSetting(std::string_view value)
    {
        for (int index = 0; index < autoCount; ++index)
            if (value == autoScrollPresets[index].setting) return {100, index};
        int percent{};
        if (value.empty()) return {};
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), percent);
        if (error != std::errc{} || end != value.data() + value.size()) return {};
        return {std::clamp(percent, minPercent, maxPercent), -1};
    }

    const AutoScrollPreset* preset() const
    {
        return presetIndex < 0 ? nullptr : &autoScrollPresets[presetIndex];
    }

    std::string setting() const
    {
        if (const auto* automatic = preset()) return std::string(automatic->setting);
        return std::to_string(fixedPercent);
    }

    int resolve(double peakBpm) const
    {
        const auto* automatic = preset();
        if (!automatic) return fixedPercent;
        if (peakBpm <= 0 || !std::isfinite(peakBpm)) return 100;
        const auto percent = 100.0 * automatic->targetBpm / peakBpm;
        return static_cast<int>(std::lround(std::clamp(percent, double(minPercent), double(maxPercent))));
    }

    int slot() const
    {
        return presetIndex >= 0 ? presetIndex : autoCount + (fixedPercent - minPercent + step / 2) / step;
    }

    ScrollSpeed atSlot(int choice) const
    {
        if (choice == slot()) return *this;
        if (choice < autoCount) return {100, choice};
        return {minPercent + (choice - autoCount) * step, -1};
    }

    ScrollSpeed stepped(int direction) const
    {
        if (preset()) return atSlot(std::clamp(slot() + direction, 0, autoCount));
        if (fixedPercent == minPercent && direction < 0) return atSlot(autoCount - 1);
        return {std::clamp(fixedPercent + direction * step, minPercent, maxPercent), -1};
    }

    bool operator==(const ScrollSpeed&) const = default;

private:
    ScrollSpeed(int percent, int index) : fixedPercent(percent), presetIndex(index) {}

    int fixedPercent{100}, presetIndex{-1};
};

}  // namespace dancing_ninja
