#pragma once

#include <cstdint>
#include <utility>

namespace dancing_ninja {

inline constexpr std::uint64_t scrollRepeatDelay = 300'000'000;

class MenuPadPress {
public:
    bool press(std::uint64_t timestamp)
    {
        if (debouncing(timestamp)) return false;
        debounceUntil_ = timestamp + scrollRepeatDelay;
        moveOnRelease_ = true;
        return true;
    }

    bool debouncing(std::uint64_t timestamp) const { return timestamp < debounceUntil_; }
    void consumeRelease() { moveOnRelease_ = false; }
    bool release() { return std::exchange(moveOnRelease_, false); }

private:
    std::uint64_t debounceUntil_{};
    bool moveOnRelease_{};
};

}  // namespace dancing_ninja
