#pragma once

#include "judge.hpp"

#include <memory>
#include <string_view>

struct sqlite3;

namespace dancing_ninja {

enum class ReplayMode { arcade, practice, excerpt, test, lesson, songSync };
enum class ReplayEnd { complete, failed, stopped, restarted, seeked, quit, interrupted };
enum class ReplayAction { advance, input, ignoredInput, continueAfterFailure, pause, resume };
enum class ReplaySource { none, pad, keyboard, autoplay, system };

struct ReplayEvent {
    Microseconds at{};
    ReplayAction action{};
    int lane{-1};
    bool down{}, rawDown{};
    ReplaySource source{};
    Microseconds elapsed{}; // Time since playback started for inputs, pauses, and resumes.
};

std::vector<ReplayEvent> deserializeReplayEvents(std::string_view log);

struct ReplayTrack {
    const Chart& chart;
    const Judge& judge;
    std::span<const ReplayEvent> events;
    std::string profile;
    int pad{};
    ChartStyle sourceStyle{};
    const Chart* sourceChart{};
    bool fullChart{};
    Microseconds joinedAt{};
    FailMode initialFailMode{};
    int scrollSpeed{};
    bool footGuide{};
};

struct ReplayPlay {
    const Song& song;
    std::span<const ReplayTrack> tracks;
    std::int64_t startedMs{}; // Unix time in UTC.
    ReplayMode mode{};
    ReplayEnd end{};
    bool autoplay{};
    int rate{}, audioOffsetMs{}, songOffsetMs{};
    Microseconds start{}, target{}, endAt{}, plannedEnd{};
    std::string_view lesson;
};

class ReplayStore {
public:
    explicit ReplayStore(const std::filesystem::path& file);
    void save(const ReplayPlay& play);

private:
    std::unique_ptr<sqlite3, int(*)(sqlite3*)> db_;
};

}  // namespace dancing_ninja
