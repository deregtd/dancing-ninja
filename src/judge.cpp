#include "judge.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace dancing_ninja {

const char* judgmentName(Judgment judgment)
{
    constexpr std::array names{"Marvelous", "Perfect", "Great", "Good", "Miss", "O.K.", "N.G.", "Mine"};
    return names[static_cast<int>(judgment)];
}

const char* Result::grade() const
{
    if (failed) return "F";
    constexpr std::pair<int, const char*> grades[]{
        {990'000, "AAA"}, {950'000, "AA+"}, {900'000, "AA"}, {890'000, "AA-"},
        {850'000, "A+"}, {800'000, "A"}, {790'000, "A-"}, {750'000, "B+"},
        {700'000, "B"}, {690'000, "B-"}, {650'000, "C+"}, {600'000, "C"},
        {590'000, "C-"}, {550'000, "D+"},
    };
    for (const auto& [minimum, name] : grades) {
        if (arcadeScore >= minimum) return name;
    }
    return "D";
}

Judge::Judge(const Chart& chart, FailMode failMode)
    : chart_(chart), failMode_(failMode), states_(chart.notes.size(), NoteState::pending),
      minesHit_(chart.mines.size()), rowByNote_(chart.notes.size()), holdBase_(chart.notes.size())
{
    for (std::size_t i = 0; i < chart.mines.size(); ++i) mines_[chart.mines[i].lane].push_back(i);
    struct Event { Microseconds at; std::size_t index; bool hold; };
    std::vector<Event> events;
    for (std::size_t i = 0; i < chart.notes.size(); ++i) {
        const auto& note = chart.notes[i];
        lanes_[note.lane].push_back(i);
        if (rows_.empty() || rows_.back().at != note.at) {
            events.push_back({note.at, rows_.size(), false});
            rows_.push_back({note.at});
        }
        ++rows_.back().pending;
        rowByNote_[i] = rows_.size() - 1;
        if (note.ends > note.at) events.push_back({note.ends, i, true});
    }
    std::ranges::stable_sort(events, {}, &Event::at);
    // Allocate the one-million-point score in ten-point units. The
    // running quotient distributes the remainder over scheduled judgments.
    for (std::size_t i = 0; i < events.size(); ++i) {
        const auto& event = events[i];
        const int units = static_cast<int>((100'000ULL * (i + 1)) / events.size()
                                           - (100'000ULL * i) / events.size());
        (event.hold ? holdBase_[event.index] : rows_[event.index].base) = units;
    }
}

bool Judge::perfectCombo() const
{
    return !result_.failed && !result_.minesHit && !states_.empty() && std::ranges::all_of(states_, [](NoteState state) {
        return state == NoteState::hit;
    });
}

void Judge::score(Judgment judgment, int base, Microseconds at, bool missedHead)
{
    constexpr std::array ex{3, 2, 1, 0, 0, 3, 0};
    constexpr std::array arcade{100, 100, 60, 20, 0, 100, 0};
    // StepMania's published normal bar deltas, expressed per thousand.
    constexpr std::array lifeDelta{8, 8, 4, 0, -80, 8, -80};
    const int index = static_cast<int>(judgment);
    ++result_.judgments[index];
    result_.points += ex[index];
    result_.possible += 3;
    const bool deduct = judgment == Judgment::perfect || judgment == Judgment::great || judgment == Judgment::good;
    result_.arcadeScore += 10 * std::max(0, base * arcade[index] / 100 - deduct);
    if (!missedHead) changeLife(lifeDelta[index], at);
    if (judgment <= Judgment::good) {
        constexpr int minimumTimelineCombo = 21;
        const int count = ++result_.combo;
        result_.bestCombo = std::max(result_.bestCombo, count);
        if (count == 1) currentCombo_ = {at, at, count};
        else currentCombo_ = {std::min(currentCombo_.start, at), std::max(currentCombo_.end, at), count};
        if (count == minimumTimelineCombo) comboSpans_.push_back(currentCombo_);
        else if (count > minimumTimelineCombo) comboSpans_.back() = currentCombo_;
    } else if (judgment != Judgment::ok) {
        result_.combo = 0;
    }
    if (!missedHead) {
        feedback_ = judgment;
        feedbackAt_ = at;
        hasFeedback_ = true;
    }
}

void Judge::changeLife(int delta, Microseconds at)
{
    if (result_.failed && failMode_ != FailMode::atEnd) return;
    const int life = std::clamp(result_.life + delta, 0, Result::maxLife);
    if (life == result_.life) return;
    // Input timestamps can precede the most recent frame that advanced the judge.
    if (!lifeChanges_.empty() && at <= lifeChanges_.back().at) lifeChanges_.back().level = life;
    else lifeChanges_.push_back({at, life});
    result_.life = life;
    if (!life && !result_.failed) {
        result_.failed = true;
        failedAt_ = lifeChanges_.back().at;
    }
}

void Judge::advanceMines(int lane, Microseconds at)
{
    auto& next = nextMine_[lane];
    const auto& mines = mines_[lane];
    while (next < mines.size() && !eliminated()) {
        const auto index = mines[next];
        const auto time = chart_.mines[index].at;
        const auto press = pressedAt_[lane];
        if (at < time - mineWindow) break;
        const bool heldAcross = at >= time && press < time;
        const auto distance = std::abs(press - time);
        bool steppedOn = down_[lane] && distance <= mineWindow;
        if (steppedOn && !heldAcross) {
            // Give a press aimed at a closer arrow to the arrow. Keeping that
            // panel down until the mine itself reaches the receptor still hits it.
            const auto& arrows = lanes_[lane];
            const auto noteTime = [&](std::size_t note) { return chart_.notes[note].at; };
            const auto after = std::ranges::lower_bound(arrows, press, {}, noteTime);
            const auto closer = [&](auto note) { return std::abs(noteTime(*note) - press) <= distance; };
            steppedOn = (after == arrows.end() || !closer(after))
                     && (after == arrows.begin() || !closer(std::prev(after)));
        }
        if (down_[lane] && (heldAcross || steppedOn)) {
            const auto hit = heldAcross ? time : press;
            minesHit_[index] = true;
            ++result_.minesHit;
            result_.combo = 0;
            changeLife(-80, hit);
            feedback_ = Judgment::mine;
            feedbackAt_ = hit;
            hasFeedback_ = true;
        } else if (at <= time + mineWindow) {
            break;
        }
        ++next;
    }
}

void Judge::closeTap(std::size_t index, Judgment judgment, Microseconds at)
{
    auto& row = rows_[rowByNote_[index]];
    row.worst = std::max(row.worst, judgment);
    if (--row.pending == 0) score(row.worst, row.base, at);
}

void Judge::advanceLane(int lane, Microseconds at)
{
    auto& next = next_[lane];
    const auto& notes = lanes_[lane];
    while (next < notes.size() && !eliminated()) {
        const auto index = notes[next];
        const auto& note = chart_.notes[index];
        auto& state = states_[index];
        const auto deadline = pressedAt_[lane] + rollWindow;
        if (state == NoteState::holding && note.roll && at > deadline && note.ends > deadline) {
            state = NoteState::dropped;
            ++result_.dropped;
            score(Judgment::ng, holdBase_[index], deadline);
        } else if (state == NoteState::holding && at >= note.ends) {
            state = NoteState::hit;
            ++result_.holds;
            holdCompletedAt_[lane] = note.ends;
            score(Judgment::ok, holdBase_[index], at);
        } else if (state == NoteState::pending && at > note.at + hitWindow) {
            state = NoteState::miss;
            ++result_.misses;
            closeTap(index, Judgment::miss, at);
            if (note.ends > note.at) missedHolds_.push_back(index);
        } else {
            break;
        }
        ++next;
    }
}

void Judge::advance(Microseconds at)
{
    for (int lane = 0; lane < lanesFor(chart_.style); ++lane) {
        advanceMines(lane, at);
        advanceLane(lane, at);
    }
    if (eliminated()) return;
    std::erase_if(missedHolds_, [&](std::size_t index) {
        if (chart_.notes[index].ends > at) return false;
        score(Judgment::ng, holdBase_[index], at, true);
        return true;
    });
}

std::optional<JudgedTap> Judge::input(Microseconds at, int lane, bool down)
{
    if (eliminated() || lane < 0 || lane >= lanesFor(chart_.style) || down_[lane] == down) return std::nullopt;
    advanceMines(lane, at);
    if (down && next_[lane] < lanes_[lane].size()) {
        const auto index = lanes_[lane][next_[lane]];
        if (states_[index] == NoteState::holding && chart_.notes[index].roll) advanceLane(lane, at);
    }
    if (eliminated()) return std::nullopt;
    down_[lane] = down;
    if (down) pressedAt_[lane] = at;
    const auto minesHit = result_.minesHit;
    if (down) advanceMines(lane, at);
    const bool hitMine = result_.minesHit != minesHit;
    advance(at);
    if (eliminated() || hitMine) return std::nullopt;
    auto& next = next_[lane];
    const auto& laneNotes = lanes_[lane];
    if (next == laneNotes.size()) return std::nullopt;

    // Choose the closest unjudged arrow on this lane when timing windows overlap.
    while (down && next + 1 < laneNotes.size() && states_[laneNotes[next]] == NoteState::pending) {
        const auto index = laneNotes[next];
        const auto& note = chart_.notes[index];
        if (std::abs(at - chart_.notes[laneNotes[next + 1]].at) >= std::abs(at - note.at)) break;
        states_[index] = NoteState::miss;
        ++result_.misses;
        closeTap(index, Judgment::miss, at);
        if (note.ends > note.at) missedHolds_.push_back(index);
        ++next;
        if (eliminated()) return std::nullopt;
    }
    const auto index = laneNotes[next];
    const auto& note = chart_.notes[index];
    auto& state = states_[index];
    if (!down && state == NoteState::holding && !note.roll) {
        if (at >= note.ends - holdGrace) {
            state = NoteState::hit;
            ++result_.holds;
            holdCompletedAt_[lane] = at;
            score(Judgment::ok, holdBase_[index], at);
        } else {
            state = NoteState::dropped;
            ++result_.dropped;
            score(Judgment::ng, holdBase_[index], at);
        }
        ++next;
    }
    if (!down || state != NoteState::pending) return std::nullopt;
    const auto error = at - note.at;
    const auto it = std::ranges::lower_bound(tapWindows, std::abs(error));
    if (it == tapWindows.end()) return std::nullopt;
    const auto judgment = static_cast<Judgment>(it - tapWindows.begin());
    ++result_.hits;
    taps_.push_back({note.at, error, lane, judgment});
    closeTap(index, judgment, at);
    if (note.ends > note.at) {
        state = NoteState::holding;
        advanceLane(lane, at);
    } else {
        state = NoteState::hit;
        ++next;
    }
    return taps_.back();
}

}  // namespace dancing_ninja
