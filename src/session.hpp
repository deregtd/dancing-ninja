#pragma once

#include "footwork.hpp"

#include <array>
#include <span>
#include <string>
#include <vector>

namespace dancing_ninja {

enum class Grouping { pack, artist, title };
enum class SongSpeedFilter { all, slow, medium, fast, insane };
enum class SongDifficultyFilter { all, oneToThree, fourToSix, sevenToNine, tenPlus };
enum class SongChartFilter { all, doubles, couples };

struct SongFilters {
    SongSpeedFilter speed{SongSpeedFilter::all};
    SongDifficultyFilter difficulty{SongDifficultyFilter::all};
    SongChartFilter type{SongChartFilter::all};
    bool favoritesOnly{};

    bool operator==(const SongFilters&) const = default;
    bool matches(const Chart& chart) const;
};

struct BrowseSelection {
    Grouping grouping{Grouping::pack};
    std::array<std::string, 3> groups;
};

struct SongGroup {
    std::string label;
    std::vector<std::size_t> songs;
};

class SongBrowser {
public:
    explicit SongBrowser(const Library& library, BrowseSelection selection = {});
    void horizontal(int delta);
    bool down();
    bool up();
    void reset();
    void reset(BrowseSelection selection);
    void setGrouping(Grouping grouping);
    bool setFilters(SongFilters filters, std::vector<bool> favoriteSongs = {});
    const BrowseSelection& selection() const { return selection_; }
    const SongFilters& filters() const { return filters_; }
    int depth() const { return depth_; }
    Grouping grouping() const { return selection_.grouping; }
    const std::vector<SongGroup>& groups() const
    {
        return (filters_ == SongFilters{} ? all_ : filtered_)[static_cast<int>(grouping())];
    }
    std::size_t groupIndex() const { return group_; }
    std::size_t songPosition() const { return song_; }
    std::size_t selectedSong() const;

private:
    void restoreGroup();
    void rememberGroup();
    using Catalog = std::array<std::vector<SongGroup>, 3>;
    const Library& library_;
    Catalog all_, filtered_;
    BrowseSelection selection_;
    SongFilters filters_;
    std::vector<bool> favoriteSongs_;
    int depth_{};
    std::size_t group_{}, song_{};
};

struct ChartStats {
    int taps{}, jumps{}, holds{}, gallops{}, stalls{}, speedChanges{};
};

ChartStats chartStats(const Chart& chart, int pad);

struct ChartIntensity {
    std::array<float, 80> samples{};
    int peak{};
    float peakDifficulty{};
};

ChartIntensity chartIntensity(const Chart& chart, int pad, Microseconds duration = 0);
std::size_t nearestChartIndex(std::span<const Chart* const> charts, std::optional<int> meter);

}  // namespace dancing_ninja
