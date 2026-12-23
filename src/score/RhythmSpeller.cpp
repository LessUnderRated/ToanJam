#include "score/RhythmSpeller.h"

#include <algorithm>

namespace toanjam
{

namespace
{

constexpr int kQuarter = kTicksPerQuarter;
constexpr int kDottedQuarter = kQuarter * 3 / 2;
constexpr int kEighth = kQuarter / 2;

struct Value
{
    int ticks = 0;
    Duration duration;
};

constexpr Value kValues[] {
    { 3840, { 1 } },    { 2880, { 2, 1 } }, { 1920, { 2 } },  { 1440, { 4, 1 } }, { 960, { 4 } }, { 720, { 8, 1 } },
    { 480, { 8 } },     { 360, { 16, 1 } }, { 240, { 16 } },  { 120, { 32 } },    { 60, { 64 } },
};

// Three in the time of two.
constexpr Value kTriplets[] {
    { 640, { 4, 0, 3, 2 } },  { 480, { 8, 1, 3, 2 } },  { 320, { 8, 0, 3, 2 } },
    { 240, { 16, 1, 3, 2 } }, { 160, { 16, 0, 3, 2 } }, { 80, { 32, 0, 3, 2 } },
};

// Whether a value may start here without hiding the beat. from and to are the ends of the whole
// stretch being written, counted from the start of the bar.
bool readsWell(const Value& value, int from, int to, int barTicks, bool compound, bool rest)
{
    const auto end = from + value.ticks;
    const auto dotted = value.duration.dots > 0;
    const auto group = compound ? kDottedQuarter : kQuarter;
    const auto offset = from % group;

    if (rest && value.ticks == barTicks)
        return true; // one rest for an empty bar

    if (from / group == (end - 1) / group)
    {
        if (rest)
            return value.ticks == group || (!dotted && offset % value.ticks == 0);
        const auto shortest = value.ticks / (dotted ? 3 : 1);
        return offset % kEighth == 0 || end % kEighth == 0 || offset % shortest == 0
            || (value.ticks == kEighth && offset % (kEighth / 2) == 0);
    }

    // Longer than one beat group: it has to start on one, or be a plain off-beat quarter.
    if (offset == 0)
    {
        if (compound)
            return value.ticks == 2 * group && from % value.ticks == 0;
        return !rest || (!dotted && from % value.ticks == 0);
    }
    return !rest && !compound && value.ticks == kQuarter && end == to && from % (2 * kQuarter) == kEighth;
}

} // namespace

std::vector<SpelledDuration> spell(const Bar& bar, const std::vector<Cell>& cells, int from, int to, bool rest)
{
    const auto compound = bar.isCompound();
    std::vector<SpelledDuration> spelled;
    auto cell = cells.begin() + (&cellAt(cells, from) - cells.data());
    while (from < to)
    {
        while (cell->end() <= from)
            ++cell;

        const Value* chosen = nullptr;
        if (cell->triplet)
        {
            const auto room = std::min(to, cell->end()) - from;
            const auto offset = from - cell->start;
            chosen = std::find_if(std::begin(kTriplets), std::end(kTriplets) - 1, [&](const Value& value)
            {
                return value.ticks <= room && (value.duration.dots == 0 || (!rest && offset % (value.ticks * 2 / 3) == 0));
            });
        }
        else
        {
            auto last = cell;
            while (last + 1 != cells.end() && !(last + 1)->triplet && (last + 1)->start < to)
                ++last;
            const auto room = std::min(to, last->end()) - from;
            chosen = std::find_if(std::begin(kValues), std::end(kValues) - 1, [&](const Value& value)
            {
                return value.ticks <= room
                    && readsWell(value, from - bar.startTick, to - bar.startTick, bar.endTick() - bar.startTick, compound, rest);
            });
        }

        spelled.push_back({ from, chosen->duration });
        from += chosen->ticks;
    }
    return spelled;
}

} // namespace toanjam
