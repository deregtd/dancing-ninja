#include "footwork.hpp"

#include "judge.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>

namespace dancing_ninja {
namespace {

constexpr Microseconds resetGap = 850'000;
constexpr Microseconds exitGap = 350'000;

struct ParityRow {
    Microseconds at{};
    std::array<std::uint8_t, 8> panels{};
};

struct ParityAnnotation {
    std::array<std::uint8_t, 8> feet{};
    std::uint8_t techniques{};
};

extern "C" bool dancing_ninja_annotate_steps(const ParityRow* rows, ParityAnnotation* output,
                                           std::size_t count, std::uint32_t lanes);

struct PanelEvents {
    std::array<std::uint8_t, 8> panels{};
    unsigned tails{};
};

std::vector<ParityAnnotation> chartAnnotations(const Chart& chart, std::span<const StepPhraseRow> steps)
{
    std::map<Microseconds, PanelEvents> eventRows;
    for (const auto& mine : chart.mines) eventRows[mine.at].panels[mine.lane] = 'M';
    for (const auto& note : chart.notes) {
        const bool hold = note.ends > note.at;
        eventRows[note.at].panels[note.lane] = hold ? (note.roll ? '4' : '2') : '1';
        if (hold) eventRows[note.ends].tails |= 1U << note.lane;
    }

    std::vector<ParityRow> input;
    std::vector<std::size_t> indices;
    input.reserve(eventRows.size());
    indices.reserve(steps.size());
    for (auto& [at, row] : eventRows) {
        ParityRow tails{at};
        while (row.tails) {
            const auto lane = std::countr_zero(row.tails);
            row.tails &= row.tails - 1;
            if (row.panels[lane]) tails.panels[lane] = '3';
            else row.panels[lane] = '3';
        }
        // A hold tail and a new head on the same panel need separate rows in RSSP.
        if (std::ranges::any_of(tails.panels, [](auto panel) { return panel == '3'; }))
            input.push_back(tails);
        if (indices.size() < steps.size() && steps[indices.size()].at == at)
            indices.push_back(input.size());
        input.push_back({at, row.panels});
    }
    std::vector<ParityAnnotation> output(input.size());
    std::vector<ParityAnnotation> result(steps.size());
    if (dancing_ninja_annotate_steps(input.data(), output.data(), input.size(), lanesFor(chart.style))) {
        for (std::size_t i = 0; i < indices.size(); ++i)
            result[i] = output[indices[i]];
    }
    return result;
}

float panelX(int lane)
{
    constexpr std::array x{0.0f, 1.0f, 1.0f, 2.0f};
    return x[lane % 4] + 3.0f * (lane / 4);
}

float panelDistance(int a, int b)
{
    constexpr std::array y{0.0f, -1.0f, 1.0f, 0.0f};
    return std::hypot(panelX(a) - panelX(b), y[a % 4] - y[b % 4]);
}

float footCenter(const std::array<int, 2>& contact)
{
    return contact[1] < 0 ? panelX(contact[0]) : (panelX(contact[0]) + panelX(contact[1])) * 0.5f;
}

}  // namespace

const char* stepPatternName(StepPattern pattern)
{
    constexpr std::array names{"crossovers", "footswitches", "jacks", "brackets", "doublesteps",
                               "crossover exits", "hold exits", "gallops", "jumps", "holds"};
    return names[static_cast<unsigned>(pattern)];
}

FootworkPlan planFootwork(const Chart& chart)
{
    FootworkPlan plan;
    plan.feet.resize(chart.notes.size());
    for (std::size_t first = 0; first < chart.notes.size();) {
        const auto at = chart.notes[first].at;
        auto end = first + 1;
        while (end < chart.notes.size() && chart.notes[end].at == at) ++end;
        plan.rows.push_back({at, at, first, end});
        first = end;
    }
    const auto annotations = chartAnnotations(chart, plan.rows);
    std::array<std::array<int, 2>, 2> previousContacts{{{-1, -1}, {-1, -1}}};
    std::array<std::optional<Microseconds>, 8> releases;
    std::array<Microseconds, 8> holdHeads{};
    float body{};
    bool hasBody = false;
    for (std::size_t i = 0; i < plan.rows.size(); ++i) {
        auto& row = plan.rows[i];
        const auto* previous = i ? &plan.rows[i - 1] : nullptr;
        const auto gap = previous ? row.at - previous->at : resetGap;
        const auto& annotation = annotations[i];
        row.patterns = annotation.techniques;
        if (previous && gap <= exitGap && (previous->patterns & stepPattern(StepPattern::crossover))
            && !(row.patterns & stepPattern(StepPattern::crossover))) {
            row.patterns |= stepPattern(StepPattern::crossoverExit);
            row.setup = previous->setup;
        }
        auto contacts = previousContacts;
        if (gap >= resetGap) {
            contacts = {{{-1, -1}, {-1, -1}}};
            hasBody = false;
        }
        std::array<unsigned, 2> placements{};
        for (auto n = row.first; n < row.end; ++n) {
            const auto& note = chart.notes[n];
            const auto foot = annotation.feet[note.lane];
            if (!foot) continue;
            const auto side = (foot - 1) / 2;
            if (!placements[side]) contacts[side] = {-1, -1};
            if (placements[side] < contacts[side].size()) contacts[side][placements[side]++] = note.lane;
            plan.feet[n] = side ? Foot::right : Foot::left;
            if (foot == 2 || foot == 4) row.patterns |= stepPattern(StepPattern::bracket);
        }
        if (row.end - row.first > 1 && (placements[0] && placements[1]))
            row.patterns |= stepPattern(StepPattern::jump);
        else if (row.end - row.first == 2 && !(row.patterns & stepPattern(StepPattern::bracket)))
            row.patterns |= stepPattern(StepPattern::jump);

        for (int lane = 0; lane < lanesFor(chart.style); ++lane) {
            if (!releases[lane]) continue;
            if (*releases[lane] > row.at) {
                row.holdConstrained = true;
                for (auto n = row.first; n < row.end; ++n)
                    row.holdReach = std::max(row.holdReach, panelDistance(lane, chart.notes[n].lane));
            } else {
                if (row.at - *releases[lane] <= exitGap) {
                    row.patterns |= stepPattern(StepPattern::holdExit);
                    row.setup = std::min(row.setup, std::max(holdHeads[lane], *releases[lane] - 650'000));
                }
                releases[lane].reset();
            }
        }
        for (auto n = row.first; n < row.end; ++n) {
            const auto& note = chart.notes[n];
            if (note.ends <= note.at) continue;
            releases[note.lane] = note.ends;
            holdHeads[note.lane] = note.at;
            row.patterns |= stepPattern(StepPattern::hold);
        }
        if (previous && row.end - row.first == 1 && previous->end - previous->first == 1
            && chart.notes[row.first].ends == row.at && chart.notes[previous->first].ends == previous->at) {
            const auto beat = beatAtSongTime(chart, row.at);
            const auto previousBeat = beatAtSongTime(chart, previous->at);
            const bool roomBefore = i < 2 || previousBeat - beatAtSongTime(chart, plan.rows[i - 2].at) >= .4999;
            const bool roomAfter = i + 1 == plan.rows.size() || beatAtSongTime(chart, plan.rows[i + 1].at) - beat >= .4999;
            if (std::abs(beat - previousBeat - .25) < .0001 && roomBefore && roomAfter) {
                row.patterns |= stepPattern(StepPattern::gallop);
                row.setup = std::min(row.setup, previous->at);
            }
        }
        if (previous && gap <= exitGap && (row.patterns & (stepPattern(StepPattern::crossover) |
            stepPattern(StepPattern::jack) | stepPattern(StepPattern::footswitch) | stepPattern(StepPattern::doublestep))))
            row.setup = std::min(row.setup, previous->at);

        if (gap < resetGap) {
            for (int side = 0; side < 2; ++side) {
                if (placements[side] && previousContacts[side][0] >= 0)
                    row.footTravel += panelDistance(previousContacts[side][0], contacts[side][0]);
            }
        }
        if (contacts[0][0] >= 0 && contacts[1][0] >= 0) {
            const auto midpoint = (footCenter(contacts[0]) + footCenter(contacts[1])) * 0.5f;
            if (hasBody) {
                const auto follow = 1.0f - std::exp(-gap / 400'000.0f);
                row.bodyTravel = std::abs((midpoint - body) * follow);
                body += (midpoint - body) * follow;
            } else {
                body = midpoint;
                hasBody = true;
            }
        }
        previousContacts = contacts;
    }
    return plan;
}

std::vector<Foot> suggestFeet(const Chart& chart) { return planFootwork(chart).feet; }

std::optional<StepAdvice> repeatedStepMistake(const FootworkPlan& plan, const Judge& judge)
{
    using enum StepPattern;
    // Prefer a specific transition if it explains the same failures as a broad pattern.
    constexpr std::array priority{crossoverExit, holdExit, gallop, crossover, footswitch, jack,
                                  bracket, doublestep, jump, hold};
    std::array<StepAdvice, priority.size()> totals{};
    for (std::size_t rowIndex = 0; rowIndex < plan.rows.size(); ++rowIndex) {
        const auto& row = plan.rows[rowIndex];
        if (!row.patterns) continue;
        bool headsJudged = true, holdsJudged = true, missedHead = false, droppedHold = false;
        for (auto n = row.first; n < row.end; ++n) {
            const auto state = judge.state(n);
            headsJudged &= state != NoteState::pending;
            holdsJudged &= state != NoteState::holding;
            missedHead |= state == NoteState::miss;
            droppedHold |= state == NoteState::dropped;
        }
        if (!headsJudged) continue;
        for (std::size_t i = 0; i < priority.size(); ++i) {
            const auto pattern = priority[i];
            if (!(row.patterns & stepPattern(pattern))) continue;
            if (pattern == hold && !holdsJudged) continue;
            bool patternMissed = missedHead || (pattern == hold && droppedHold);
            auto missedAt = row.at;
            if (pattern == gallop && rowIndex) {
                const auto& first = plan.rows[rowIndex - 1];
                const auto firstTap = judge.state(first.first);
                if (firstTap == NoteState::pending || firstTap == NoteState::holding) continue;
                if (firstTap == NoteState::miss) {
                    patternMissed = true;
                    missedAt = first.at;
                }
            }
            auto& total = totals[i];
            total.pattern = pattern;
            ++total.opportunities;
            if (patternMissed) {
                if (!total.mistakes) {
                    total.at = missedAt;
                    total.setup = row.setup;
                }
                ++total.mistakes;
            }
        }
    }
    std::optional<StepAdvice> best;
    for (const auto& total : totals) {
        if (total.mistakes < 2 || total.opportunities < 3 || total.mistakes * 3 < total.opportunities) continue;
        if (!best || total.mistakes > best->mistakes ||
            (total.mistakes == best->mistakes && total.opportunities < best->opportunities))
            best = total;
    }
    return best;
}

}  // namespace dancing_ninja
