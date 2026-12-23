#include "score/Quantiser.h"

#include "score/Score.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>

namespace toanjam
{

namespace
{

constexpr double kTogetherSec = 0.02; // notes this close are one strum
constexpr int kThirtySecond = kTicksPerQuarter / 8;
constexpr int kPullForwardTicks = kThirtySecond / 2; // closer than this to the next cell belongs to it
constexpr double kExactSec = 0.004; // spread of notes that were placed on a grid by software
constexpr double kLooseSec = 0.015; // and of notes placed by ear
constexpr double kMostGraceDriftSec = 0.02;

struct Onset
{
    double tick = 0.0;
    double timeSec = 0.0;
    std::uint64_t strings = 0;
    std::size_t firstNote = 0;
    std::size_t noteCount = 0;
};

// One way to divide a cell. The penalty is how much worse the timing of a simpler grid must
// be, in squared deviations, before this one is believed.
struct Division
{
    int step = 0;
    bool triplet = false;
    double penalty = 0.0;
};

struct Fit
{
    double cost = std::numeric_limits<double>::infinity();
    bool triplet = false;
    std::vector<int> ticks; // one per onset, from the start of the cell; the length means the next cell
};

std::vector<Division> divisionsOf(int cellTicks)
{
    switch (cellTicks)
    {
        case 960: return { { 320, true, 2.0 }, { 160, true, 5.0 }, { 80, true, 11.0 } };
        case 480: return { { 480, false, 0.0 }, { 240, false, 1.0 }, { 120, false, 4.0 }, { 160, true, 3.5 }, { 80, true, 9.0 } };
        case 240: return { { 240, false, 0.0 }, { 120, false, 1.0 }, { 80, true, 4.0 } };
        default: return { { cellTicks, false, 0.0 } };
    }
}

// A lone note on the finest positions of a grid is a mistimed simple rhythm far more often
// than a real one.
double lonelyPenalty(const Division& division, int cellTicks, const std::vector<int>& ticks)
{
    const auto has = [&](int tick) { return std::find(ticks.begin(), ticks.end(), tick) != ticks.end(); };
    auto penalty = 0.0;
    if (division.triplet)
    {
        const auto inside = std::count_if(ticks.begin(), ticks.end(), [&](int tick) { return tick % cellTicks != 0; });
        if (inside == 1 && !(cellTicks == 960 && has(640)))
            penalty += cellTicks == 960 ? 1.0 : 3.0;
    }
    else if (division.step == 120)
    {
        for (const auto tick : ticks)
            if (tick % 240 != 0 && !has(tick - 120) && !has(tick + 120))
                penalty += 5.0;
    }
    return penalty;
}

Fit fitCell(const Onset* begin, const Onset* end, int cellStart, int cellTicks, double secPerTick, double deviation)
{
    Fit best;
    for (const auto& division : divisionsOf(cellTicks))
    {
        Fit fit;
        fit.triplet = division.triplet;
        fit.cost = division.penalty;
        for (const auto* onset = begin; onset != end; ++onset)
        {
            const auto offset = onset->tick - cellStart;
            const auto slot = std::clamp(static_cast<int>(std::lround(offset / division.step)), 0, cellTicks / division.step);
            const auto error = (offset - slot * division.step) * secPerTick / deviation;
            fit.cost += error * error;
            if (!fit.ticks.empty() && fit.ticks.back() == slot * division.step)
            {
                // Squeezing two moments into one hides a rhythm, and one string cannot play both.
                const auto apart = (onset->timeSec - (onset - 1)->timeSec) / deviation;
                fit.cost += 4.0 + 0.5 * apart * apart + ((onset->strings & (onset - 1)->strings) != 0 ? 25.0 : 0.0);
            }
            fit.ticks.push_back(slot * division.step);
        }
        fit.cost += lonelyPenalty(division, cellTicks, fit.ticks);
        if (fit.cost < best.cost)
            best = std::move(fit);
    }
    return best;
}

std::vector<Onset> onsetsOf(const std::vector<Bar>& bars, const std::vector<Note>& notes)
{
    std::vector<Onset> onsets;
    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        const auto string = 1ull << std::clamp(notes[i].stringIndex, 0, 63);
        if (!onsets.empty() && notes[i].timeSec - onsets.back().timeSec < kTogetherSec && (onsets.back().strings & string) == 0)
        {
            onsets.back().strings |= string;
            ++onsets.back().noteCount;
            continue;
        }
        onsets.push_back({ tickAt(bars, notes[i].timeSec), notes[i].timeSec, string, i, 1 });
    }
    return onsets;
}

// How far notes typically sit from the nearest position any grid offers. Charts made on a grid
// are off by rounding only, and then every odd position is meant; charts made by ear are not.
double deviationOf(const std::vector<Bar>& bars, const std::vector<Onset>& onsets)
{
    std::vector<double> misses;
    for (const auto& onset : onsets)
    {
        const auto inBeat = std::fmod(onset.tick, kTicksPerQuarter);
        auto miss = 1.0e9;
        for (const auto step : { kThirtySecond, kTicksPerQuarter / 6 })
            miss = std::min(miss, std::abs(inBeat - std::round(inBeat / step) * step));
        misses.push_back(miss);
    }
    if (misses.empty())
        return kLooseSec;

    const auto middle = misses.begin() + static_cast<std::ptrdiff_t>(misses.size() / 2);
    std::nth_element(misses.begin(), middle, misses.end());
    const auto secPerTick = (bars.back().beatTimes.back() - bars.front().beatTimes.front()) / bars.back().endTick();
    return std::clamp(*middle * secPerTick * 3.0, kExactSec, kLooseSec);
}

class Quantiser
{
public:
    Quantiser(const std::vector<Bar>& bars, const std::vector<Note>& notes)
        : bars_(bars), notes_(notes), onsets_(onsetsOf(bars, notes)), deviation_(deviationOf(bars, onsets_))
    {
        result_.placements.resize(notes.size());
    }

    QuantisedRhythm run()
    {
        for (const auto& bar : bars_)
            for (int beat = 0; beat < bar.numerator; ++beat)
            {
                const auto b = static_cast<std::size_t>(beat);
                const auto secPerTick = (bar.beatTimes[b + 1] - bar.beatTimes[b]) / bar.beatTicks();
                // Longer beats are read a quarter at a time.
                const auto unit = std::min(bar.beatTicks(), kTicksPerQuarter);
                for (int tick = 0; tick < bar.beatTicks(); tick += unit)
                    readUnit(bar.startTick + beat * bar.beatTicks() + tick, unit, secPerTick);
            }
        separateStrings();
        findOrnaments();
        return std::move(result_);
    }

private:
    const Onset* takeUntil(int tick)
    {
        const auto isLast = tick >= bars_.back().endTick();
        while (next_ < onsets_.size() && (isLast || onsets_[next_].tick < tick - kPullForwardTicks))
            ++next_;
        return onsets_.data() + next_;
    }

    void readUnit(int start, int length, double secPerTick)
    {
        const auto* begin = onsets_.data() + next_;
        if (length != kTicksPerQuarter)
        {
            accept(begin, fitCell(begin, takeUntil(start + length), start, length, secPerTick, deviation_), start, length);
            return;
        }

        // A quarter is one triplet, or two halves that each choose for themselves.
        const auto half = length / 2;
        const auto* middle = takeUntil(start + half);
        const auto* end = takeUntil(start + length);
        auto first = fitCell(begin, middle, start, half, secPerTick, deviation_);
        auto second = fitCell(middle, end, start + half, half, secPerTick, deviation_);
        auto whole = begin == end ? Fit {} : fitCell(begin, end, start, length, secPerTick, deviation_);
        if (whole.cost < first.cost + second.cost)
        {
            accept(begin, whole, start, length);
            return;
        }
        accept(begin, first, start, half);
        accept(middle, second, start + half, half);
    }

    void accept(const Onset* onset, const Fit& fit, int start, int length)
    {
        result_.cells.push_back({ start, length, fit.triplet });
        const auto lastTick = bars_.back().endTick() - result_.cells.back().smallestStep();
        for (const auto tick : fit.ticks)
        {
            for (std::size_t i = 0; i < onset->noteCount; ++i)
                result_.placements[onset->firstNote + i].tick = std::min(start + tick, lastTick);
            ++onset;
        }
    }

    // Notes too quick for the grid can land on the same tick and string.
    void separateStrings()
    {
        std::map<int, std::size_t> last;
        for (std::size_t i = 0; i < notes_.size(); ++i)
        {
            if (const auto found = last.find(notes_[i].stringIndex); found != last.end())
            {
                auto& earlier = result_.placements[found->second];
                auto& tick = result_.placements[i].tick;
                if (tick == earlier.tick && !hasGrace(found->second))
                    earlier.graceOf = static_cast<int>(i);
                else if (tick <= earlier.tick)
                    tick = nextSlot(earlier.tick);
            }
            last[notes_[i].stringIndex] = i;
        }
    }

    // A lone, very short note that slides, hammers or pulls into the next is a grace note to a reader.
    void findOrnaments()
    {
        std::map<int, std::vector<std::size_t>> slots;
        for (std::size_t i = 0; i < notes_.size(); ++i)
            slots[result_.placements[i].tick].push_back(i);
        if (slots.size() < 2)
            return;

        constexpr auto kLongestGrace = kTicksPerQuarter / 6;
        constexpr auto kFree = kThirtySecond * 2; // room around the pair, so runs stay runs
        auto lastTick = -kFree;
        for (auto slot = slots.begin(); std::next(slot) != slots.end(); lastTick = slot->first, ++slot)
        {
            const auto main = std::next(slot);
            const auto after = std::next(main);
            if (main->first - slot->first > kLongestGrace || slot->second.size() != 1 || slot->first - lastTick < kFree)
                continue;

            const auto i = slot->second.front();
            const auto target = std::find_if(main->second.begin(), main->second.end(), [&](std::size_t j)
            {
                return notes_[j].stringIndex == notes_[i].stringIndex && leadsInto(notes_[i], notes_[j]);
            });
            if (target == main->second.end() || hasGrace(*target) || hasGrace(i) || result_.placements[i].graceOf >= 0)
                continue;

            auto& ornament = result_.placements[i];
            auto& cell = cellAt(result_.cells, slot->first);
            const auto onBeat = cell.triplet ? slot->first == cell.start : slot->first % kFree == 0;
            const auto room = (after == slots.end() ? bars_.back().endTick() : after->first) - main->first;
            if (room < kFree || (onBeat && main->second.size() > 1))
                continue;
            // Grace notes are written as 32nds, which must not move the main note audibly.
            const auto gap = main->first - slot->first;
            const auto drift = std::abs(gap - kThirtySecond) * (notes_[*target].timeSec - notes_[i].timeSec) / gap;
            if (drift > kMostGraceDriftSec || (cell.triplet && !onBeat && main->first < cell.end()))
                continue;
            if (cell.triplet)
            {
                // Without the pair there must be nothing left to count in triplets.
                const auto inside = std::count_if(slots.upper_bound(cell.start), slots.lower_bound(cell.end()),
                                                  [&](const auto& other) { return other.first != slot->first && other.first != main->first; });
                if (inside > 0)
                    continue;
                cell.triplet = false;
            }
            ornament.graceOf = static_cast<int>(*target);
            ornament.onBeat = onBeat;
            if (onBeat)
                result_.placements[*target].tick = slot->first;
        }
    }

    static bool leadsInto(const Note& a, const Note& b)
    {
        // Grace notes have no room for any other technique.
        constexpr auto kCarried = Technique::slide | Technique::linkNext | Technique::legato | Technique::mute;
        if ((a.techniques & ~kCarried) != 0)
            return false;
        return (a.slideTo == b.fret && a.slideUnpitchTo < 0 && hasTechnique(a.techniques, Technique::linkNext))
            || (b.techniques & (Technique::hammerOn | Technique::pullOff)) != 0;
    }

    bool hasGrace(std::size_t note) const
    {
        // The grace note is the previous note on the same string.
        for (auto i = note; i-- > 0;)
            if (notes_[i].stringIndex == notes_[note].stringIndex)
                return result_.placements[i].graceOf == static_cast<int>(note);
        return false;
    }

    int nextSlot(int tick) const
    {
        const auto& cell = cellAt(result_.cells, tick);
        return std::min(tick + cell.smallestStep(), cell.end());
    }

    const std::vector<Bar>& bars_;
    const std::vector<Note>& notes_;
    std::vector<Onset> onsets_;
    double deviation_;
    std::size_t next_ = 0;
    QuantisedRhythm result_;
};

} // namespace

QuantisedRhythm quantise(const std::vector<Bar>& bars, const std::vector<Note>& notes)
{
    return Quantiser(bars, notes).run();
}

double tickAt(const std::vector<Bar>& bars, double timeSec)
{
    auto after = std::upper_bound(bars.begin(), bars.end(), timeSec,
                                  [](double t, const Bar& bar) { return t < bar.beatTimes.front(); });
    const auto& bar = after == bars.begin() ? *after : *(after - 1);
    auto beat = std::upper_bound(bar.beatTimes.begin(), bar.beatTimes.end(), timeSec);
    beat = std::clamp(beat, bar.beatTimes.begin() + 1, bar.beatTimes.end() - 1);
    const auto fraction = (timeSec - *(beat - 1)) / (*beat - *(beat - 1));
    return bar.startTick + (static_cast<double>(beat - bar.beatTimes.begin() - 1) + fraction) * bar.beatTicks();
}

const Cell& cellAt(const std::vector<Cell>& cells, int tick)
{
    const auto after = std::upper_bound(cells.begin(), cells.end(), tick, [](int t, const Cell& cell) { return t < cell.start; });
    return after == cells.begin() ? *after : *(after - 1);
}

Cell& cellAt(std::vector<Cell>& cells, int tick)
{
    return const_cast<Cell&>(cellAt(std::as_const(cells), tick));
}

} // namespace toanjam
