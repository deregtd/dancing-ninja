#include "session.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <map>
#include <utility>

namespace dancing_ninja {
namespace {

char fold(char ch) { return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch; }

std::string folded(std::string text)
{
    std::ranges::transform(text, text.begin(), fold);
    return text;
}

std::string firstLetter(const std::string& text)
{
    const char first = text.empty() ? '\0' : fold(text.front());
    return std::string(1, first >= 'a' && first <= 'z' ? first - ('a' - 'A') : '#');
}

std::size_t moveIndex(std::size_t index, std::size_t count, int delta)
{
    if (!count) return 0;
    if (delta < 0) return index ? index - 1 : count - 1;
    return (index + 1) % count;
}

SongSpeedFilter speedBand(double bpm)
{
    if (bpm <= 0) return SongSpeedFilter::all;
    if (bpm < 110) return SongSpeedFilter::slow;
    if (bpm < 150) return SongSpeedFilter::medium;
    if (bpm <= 200) return SongSpeedFilter::fast;
    return SongSpeedFilter::insane;
}

}  // namespace

bool SongFilters::matches(const Chart& chart) const
{
    if (type == SongChartFilter::doubles && chart.style != ChartStyle::doubles) return false;
    if (type == SongChartFilter::couples && chart.style != ChartStyle::couples) return false;
    switch (difficulty) {
    case SongDifficultyFilter::all: return true;
    case SongDifficultyFilter::oneToThree: return chart.meter >= 1 && chart.meter <= 3;
    case SongDifficultyFilter::fourToSix: return chart.meter >= 4 && chart.meter <= 6;
    case SongDifficultyFilter::sevenToNine: return chart.meter >= 7 && chart.meter <= 9;
    case SongDifficultyFilter::tenPlus: return chart.meter >= 10;
    }
    return false;
}

SongBrowser::SongBrowser(const Library& library, BrowseSelection selection)
    : library_(library), selection_(std::move(selection))
{
    std::array<std::map<std::string, SongGroup>, 3> groupsByKey;
    std::vector<std::pair<std::string, std::string>> names;
    for (std::size_t i = 0; i < library.songs.size(); ++i) {
        const auto& song = library.songs[i];
        names.emplace_back(folded(song.artist), folded(song.title));
        const auto addMembership = [&](Grouping kind, const std::string& label) {
            auto& group = groupsByKey[static_cast<int>(kind)][folded(label)];
            if (group.label.empty()) group.label = label;
            if (group.songs.empty() || group.songs.back() != i) group.songs.push_back(i);
        };
        addMembership(Grouping::pack, song.pack.empty() ? "Ungrouped" : song.pack);
        for (const auto& pack : song.otherPacks) addMembership(Grouping::pack, pack);
        addMembership(Grouping::artist, firstLetter(song.artist));
        addMembership(Grouping::title, firstLetter(song.title));
    }
    for (std::size_t kind = 0; kind < all_.size(); ++kind) {
        for (auto& [key, group] : groupsByKey[kind]) {
            std::ranges::stable_sort(group.songs, [&](std::size_t a, std::size_t b) {
                if (kind == static_cast<int>(Grouping::artist)) return names[a] < names[b];
                return names[a].second < names[b].second;
            });
            all_[kind].push_back(std::move(group));
        }
    }
    restoreGroup();
}

void SongBrowser::reset()
{
    depth_ = 0;
    restoreGroup();
}

void SongBrowser::reset(BrowseSelection selection)
{
    selection_ = std::move(selection);
    reset();
}

void SongBrowser::setGrouping(Grouping grouping)
{
    if (selection_.grouping == grouping) return;
    selection_.grouping = grouping;
    reset();
}

bool SongBrowser::setFilters(SongFilters filters, std::vector<bool> favoriteSongs)
{
    if (filters_ == filters && favoriteSongs_ == favoriteSongs) return false;
    const bool sameFilters = filters_ == filters;
    const int previousDepth = depth_;
    const auto previousSong = selectedSong();
    Catalog next;
    if (filters != SongFilters{}) {
        const bool hasChartFilter = filters.difficulty != SongDifficultyFilter::all || filters.type != SongChartFilter::all;
        std::vector<bool> matches(library_.songs.size());
        for (std::size_t i = 0; i < matches.size(); ++i) {
            const auto& song = library_.songs[i];
            matches[i] = (!filters.favoritesOnly || (i < favoriteSongs.size() && favoriteSongs[i]))
                && (filters.speed == SongSpeedFilter::all || speedBand(song.bpmRange.back()) == filters.speed)
                && (!hasChartFilter || std::ranges::any_of(song.charts, [&](const Chart& chart) { return filters.matches(chart); }));
        }
        for (std::size_t kind = 0; kind < all_.size(); ++kind) {
            for (const auto& group : all_[kind]) {
                SongGroup result{group.label, {}};
                std::ranges::copy_if(group.songs, std::back_inserter(result.songs), [&](auto index) { return matches[index]; });
                if (!result.songs.empty()) next[kind].push_back(std::move(result));
            }
        }
    }
    filtered_ = std::move(next);
    filters_ = filters;
    favoriteSongs_ = std::move(favoriteSongs);
    reset();
    if (sameFilters && !groups().empty()) {
        depth_ = previousDepth;
        const auto& songs = groups()[group_].songs;
        const auto previous = std::ranges::find(songs, previousSong);
        if (previous != songs.end()) song_ = static_cast<std::size_t>(previous - songs.begin());
    }
    return true;
}

void SongBrowser::restoreGroup()
{
    group_ = song_ = 0;
    const auto& label = selection_.groups[static_cast<int>(grouping())];
    if (label.empty()) return;
    const auto match = std::ranges::find(groups(), folded(label), [](const SongGroup& group) {
        return folded(group.label);
    });
    if (match != groups().end()) group_ = static_cast<std::size_t>(match - groups().begin());
}

void SongBrowser::rememberGroup()
{
    selection_.groups[static_cast<int>(grouping())] = groups()[group_].label;
}

void SongBrowser::horizontal(int delta)
{
    if (depth_ == 0) {
        setGrouping(static_cast<Grouping>(moveIndex(static_cast<int>(grouping()), selection_.groups.size(), delta)));
    } else if (depth_ == 1) {
        const auto next = moveIndex(group_, groups().size(), delta);
        if (next != group_) {
            group_ = next;
            song_ = 0;
            rememberGroup();
        }
    } else {
        song_ = moveIndex(song_, groups()[group_].songs.size(), delta);
    }
}

bool SongBrowser::down()
{
    if (depth_ == 2 || groups().empty()) return false;
    if (depth_ == 1) rememberGroup();
    ++depth_;
    return true;
}

bool SongBrowser::up()
{
    if (!depth_) return false;
    --depth_;
    return true;
}

std::size_t SongBrowser::selectedSong() const
{
    return groups().empty() ? 0 : groups()[group_].songs[song_];
}

ChartStats chartStats(const Chart& chart, int pad)
{
    struct Row {
        double beat{};
        int panels{}, taps{};
    };
    ChartStats stats;
    stats.stalls = static_cast<int>(chart.freezes.size());
    const auto tempos = displayTempos(chart, pad);
    std::optional<Microseconds> lastChange;
    for (std::size_t i = 1; i < tempos.size(); ++i) {
        const auto& tempo = tempos[i];
        // Count a rapid run of tempo changes as one sequence.
        if (!lastChange || tempo.scrollAt - *lastChange > 4'000'000) ++stats.speedChanges;
        lastChange = tempo.scrollAt;
    }
    std::vector<Row> rows;
    for (std::size_t begin = 0; begin < chart.notes.size();) {
        const auto at = chart.notes[begin].at;
        Row row;
        do {
            const auto& note = chart.notes[begin++];
            if (chart.style == ChartStyle::couples && note.lane / 4 != pad) continue;
            ++row.panels;
            if (note.ends > note.at) ++stats.holds;
            else ++row.taps;
        } while (begin < chart.notes.size() && chart.notes[begin].at == at);
        if (!row.panels) continue;
        stats.taps += row.taps;
        if (row.panels > 1) ++stats.jumps;
        row.beat = beatAtSongTime(chart, at);
        rows.push_back(row);
    }
    constexpr double tolerance = 0.0001;
    for (std::size_t i = 1; i < rows.size(); ++i) {
        const auto& left = rows[i - 1];
        const auto& right = rows[i];
        if (left.panels != 1 || left.taps != 1 || right.panels != 1 || right.taps != 1
            || std::abs(right.beat - left.beat - .25) > tolerance) continue;
        const bool roomBefore = i == 1 || left.beat - rows[i - 2].beat >= .5 - tolerance;
        const bool roomAfter = i + 1 == rows.size() || rows[i + 1].beat - right.beat >= .5 - tolerance;
        if (roomBefore && roomAfter) ++stats.gallops;
    }
    return stats;
}

ChartIntensity chartIntensity(const Chart& chart, int pad, Microseconds duration)
{
    ChartIntensity intensity;
    if (chart.notes.empty()) return intensity;
    const auto part = chart.style == ChartStyle::couples ? std::optional{couplePart(chart, pad)} : std::nullopt;
    const auto& playable = part ? *part : chart;
    const auto first = std::min<Microseconds>(0, chart.notes.front().at);
    auto last = std::max(first + 1, duration);
    for (const auto& note : chart.notes) last = std::max(last, note.ends + 1);
    constexpr Microseconds second = 1'000'000;
    auto end = playable.notes.begin();
    for (auto begin = playable.notes.begin(); begin != playable.notes.end(); ++begin) {
        while (end != playable.notes.end() && end->at - begin->at < second) ++end;
        intensity.peak = std::max(intensity.peak, static_cast<int>(end - begin));
    }

    const auto plan = planFootwork(playable);
    std::vector<float> demands{0.0f};
    demands.reserve(plan.rows.size() + 1);
    using enum StepPattern;
    for (const auto& row : plan.rows) {
        const auto has = [&](StepPattern kind) { return (row.patterns & stepPattern(kind)) != 0; };
        // Use StepML's local travel, crossover and hold-reach features with
        // inspectable weights. Its published forest predicts whole-chart meters.
        const auto tech = 0.75f * has(crossover) + 0.65f * has(crossoverExit) + 0.45f * has(footswitch)
            + 0.35f * (has(jack) || has(gallop)) + 0.50f * has(bracket) + 0.35f * has(holdExit);
        const auto load = static_cast<float>(row.end - row.first) + tech + 0.32f * row.footTravel
            + 0.75f * row.bodyTravel + (row.holdConstrained ? 0.2f + 0.22f * row.holdReach : 0.0f);
        demands.push_back(demands.back() + load);
    }
    const auto between = [&](Microseconds from, Microseconds to) {
        const auto low = std::ranges::lower_bound(plan.rows, from, {}, &StepPhraseRow::at) - plan.rows.begin();
        const auto high = std::ranges::lower_bound(plan.rows, to, {}, &StepPhraseRow::at) - plan.rows.begin();
        return demands[high] - demands[low];
    };
    const auto count = static_cast<Microseconds>(intensity.samples.size());
    const auto window = std::max(second, (last - first + count - 1) / count);
    for (Microseconds sample = 0; sample < count; ++sample) {
        const auto center = first + (2 * sample + 1) * (last - first) / (2 * count);
        const auto local = between(center - window / 2, center + (window + 1) / 2);
        if (local == 0) continue;
        constexpr Microseconds burst = 4 * second, sustained = 30 * second;
        const auto effort = 0.62f * local * (static_cast<float>(second) / window)
            + 0.28f * between(center - burst / 2, center + burst / 2) / 4
            + 0.10f * between(center - sustained, center + window / 2) / 30;
        intensity.samples[sample] = effort;
        intensity.peakDifficulty = std::max(intensity.peakDifficulty, effort);
    }
    return intensity;
}

std::size_t nearestChartIndex(std::span<const Chart* const> charts, std::optional<int> meter)
{
    if (!meter || charts.empty()) return 0;
    const auto closest = std::ranges::min_element(charts, {}, [&](const Chart* chart) {
        return std::pair{std::abs(chart->meter - *meter), chart->meter};
    });
    return static_cast<std::size_t>(closest - charts.begin());
}

}  // namespace dancing_ninja
