#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace dancing_ninja {

struct FrameWork {
    std::uint64_t audio{}, input{}, update{}, video{}, draw{}, present{};
    bool presentFailed{};
};

class FrameTiming {
public:
    void restartInterval()
    {
        last_ = 0;
    }

    void record(std::uint64_t stamp, const FrameWork& work, int uploads, bool duringMusic)
    {
        if (!last_) {
            last_ = stamp;
            lastUploads_ = uploads;
            return;
        }
        const auto interval = stamp - last_;
        const auto newUploads = uploads - lastUploads_;
        lastUploads_ = uploads;
        last_ = stamp;
        if (!duringMusic) return;
        if (window.count == 0) window.begin = stamp - interval;
        window.end = stamp;
        ++window.count;
        window.uploads += newUploads;
        window.presentErrors += work.presentFailed;
        const double ms = interval / 1e6;
        intervals.push_back(ms);
        window.worstMs = std::max(window.worstMs, ms);
        if (ms > 33.4) ++window.slow;
        const std::array stages{work.audio, work.input, work.update, work.video, work.draw, work.present};
        for (std::size_t i = 0; i < stages.size(); ++i) {
            window.total[i] += stages[i];
            window.peak[i] = std::max(window.peak[i], stages[i]);
        }
    }

    struct Window {
        std::uint64_t begin{}, end{};
        int count{}, slow{}, presentErrors{}, uploads{};
        double worstMs{};
        std::array<std::uint64_t, 6> total{}, peak{};
        double seconds() const { return (end - begin) / 1e9; }
    } window;

    std::vector<double> intervals;

private:
    std::uint64_t last_{};
    int lastUploads_{};
};

}  // namespace dancing_ninja
