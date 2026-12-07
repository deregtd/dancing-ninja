#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace dancing_ninja {

using Microseconds = std::int64_t;

enum class Subdivision { quarter, eighth, twelfth, sixteenth, twentyFourth, thirtySecond, fortyEighth, sixtyFourth, other };
enum class ChartStyle { single, doubles, couples };

constexpr int lanesFor(ChartStyle style) { return style == ChartStyle::single ? 4 : 8; }
const char* chartStyleName(ChartStyle style);

struct TimingFreeze {
    Microseconds at{}, ends{}, quarter{};
    std::optional<double> warpBeat{};
};

struct TempoSegment {
    Microseconds scrollAt{};
    double beat{}, bpm{};
};

Microseconds scrollingTime(const std::vector<TimingFreeze>& freezes, Microseconds at);

struct Note {
    Microseconds at{};
    Microseconds ends{};  // Equal to at for a tap.
    int lane{};
    Subdivision subdivision{Subdivision::quarter};
    std::vector<Microseconds> holdTicks{};
    bool roll{};
};

struct Mine {
    Microseconds at{};
    int lane{};
};

struct Chart {
    std::string difficulty;
    int meter{};
    std::vector<Note> notes;
    ChartStyle style{ChartStyle::single};
    std::vector<TimingFreeze> freezes{};
    std::vector<TempoSegment> tempo{};
    std::vector<Mine> mines{};
};

// Version 1 normalized chart snapshot, also used in the song import cache.
std::string serializeChart(const Chart& chart);
Chart deserializeChart(const std::string& snapshot);

enum class DifficultyTier { unrated, novice, beginner, medium, hard, insane };
DifficultyTier difficultyTier(int meter);
const char* difficultyTierName(DifficultyTier tier);

struct TimelineSpan {
    Microseconds start{}, end{};
    double bpm{};  // Zero during a stop or delay.
    std::optional<double> rampTo{};
};

struct TempoCue {
    Microseconds at{};
    double changePercent{};
};

struct StallCountdown {
    bool resuming{};
    Microseconds beats{};
};

double beatAtScrollTime(const Chart& chart, Microseconds scrollTime);
double beatAtSongTime(const Chart& chart, Microseconds at);
bool noticeableTempoChange(double first, double second);
std::array<double, 2> chartBpmRange(const Chart& chart);
std::vector<TempoSegment> displayTempos(const Chart& chart, std::optional<int> pad = {});
std::vector<TimelineSpan> chartTimeline(const Chart& chart, Microseconds from, Microseconds to);
std::vector<TimelineSpan> displayTimeline(const Chart& chart, Microseconds from, Microseconds to);
std::vector<TempoCue> tempoCues(const Chart& chart, std::span<const TimelineSpan> timeline);
Microseconds stallBeatsRemaining(const TimingFreeze& stop, Microseconds at);
std::optional<StallCountdown> stallCountdown(const Chart& chart, Microseconds at, Microseconds to);
Chart couplePart(const Chart& chart, int player);

struct Song {
    std::filesystem::path source;
    std::filesystem::path music;
    std::filesystem::path video;
    Microseconds videoStart{};
    double videoRate{1};
    std::string pack;
    std::string title;
    std::string artist;
    std::vector<Chart> charts;
    std::vector<std::string> warnings;
    Microseconds sampleStart{}, sampleLength{12'000'000};
    std::array<std::filesystem::path, 3> previewArtwork;  // Jacket, banner, background.
    std::vector<std::string> otherPacks{};
    std::array<double, 2> bpmRange{};
    Microseconds musicDuration{};
};

struct Library {
    std::vector<Song> songs;
    std::vector<std::string> warnings;
    int parsed{};
    int reused{};
};

using AudioDurationProbe = Microseconds (*)(const std::filesystem::path&);
Library loadLibrary(const std::filesystem::path& input, const std::filesystem::path& cache,
                    AudioDurationProbe probeDuration = nullptr);

}  // namespace dancing_ninja
