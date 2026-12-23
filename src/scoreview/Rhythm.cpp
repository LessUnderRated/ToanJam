#include "scoreview/Rhythm.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{
constexpr int kWhole = kTicksPerQuarter * 4;

int writtenTicks(const Duration& duration)
{
    auto plain = duration;
    plain.tupletNotes = plain.tupletSpace = 1;
    return plain.ticks();
}

bool isTuplet(const Duration& duration)
{
    return duration.tupletNotes != duration.tupletSpace && duration.tupletNotes > 1;
}

// Lengths of the groups notes are beamed in, repeated to fill the measure.
std::vector<int> groupLengths(const MeasureHeader& header)
{
    const auto unit = kWhole / std::max(1, header.denominator);
    const auto n = header.numerator;
    if (header.denominator <= 4)
        return { kTicksPerQuarter };
    if (n % 3 == 0)
        return { unit * 3 };
    if (n % 4 == 0 && header.denominator > 8)
        return { unit * 4 };
    if (n == 8)
        return { unit * 3, unit * 3, unit * 2 };
    if (n == 5)
        return { unit * 3, unit * 2 };

    std::vector<int> groups(static_cast<std::size_t>(std::max(1, n / 2)), unit * 2);
    if (n % 2 != 0)
        groups.back() += unit;
    return groups;
}

struct Grouping
{
    explicit Grouping(const MeasureHeader& header) : lengths(groupLengths(header))
    {
        for (const auto length : lengths)
            cycle += length;
    }

    int indexAt(int tick) const
    {
        auto index = tick / cycle * static_cast<int>(lengths.size());
        auto rest = tick % cycle;
        for (const auto length : lengths)
        {
            if (rest < length)
                break;
            rest -= length;
            ++index;
        }
        return index;
    }

    std::vector<int> lengths;
    int cycle = 0;
};
} // namespace

std::vector<BeatSpan> beatSpans(const Voice& voice)
{
    std::vector<BeatSpan> spans;
    spans.reserve(voice.beats.size());
    auto exact = 0.0;
    for (const auto& beat : voice.beats)
    {
        const auto& d = beat.duration;
        const auto start = static_cast<int>(std::lround(exact));
        exact += static_cast<double>(writtenTicks(d)) * std::max(1, d.tupletSpace) / std::max(1, d.tupletNotes);
        spans.push_back({ start, static_cast<int>(std::lround(exact)) - start });
    }
    return spans;
}

MeasureFill measureFill(const Voice& voice, const MeasureHeader& header)
{
    if (voice.beats.empty())
        return MeasureFill::empty;
    // A lone whole rest stands for a silent measure in any time signature.
    if (voice.beats.size() == 1 && voice.beats[0].isRest() && voice.beats[0].duration == Duration { 1 })
        return MeasureFill::exact;

    const auto difference = beatSpans(voice).back().end() - header.ticks();
    if (std::abs(difference) <= 2)
        return MeasureFill::exact;
    return difference < 0 ? MeasureFill::underfull : MeasureFill::overfull;
}

int beamCount(const Duration& duration)
{
    auto count = 0;
    for (auto d = duration.denominator; d > 4; d /= 2)
        ++count;
    return count;
}

std::vector<TupletGroup> tupletGroups(const Voice& voice)
{
    std::vector<TupletGroup> groups;
    const auto count = static_cast<int>(voice.beats.size());
    for (int i = 0; i < count;)
    {
        const auto& first = voice.beats[static_cast<std::size_t>(i)].duration;
        if (!isTuplet(first))
        {
            ++i;
            continue;
        }

        // The group is complete once its written length is a whole number of tuplets
        // counted in the shortest value used so far.
        TupletGroup group;
        group.first = group.last = i;
        group.notes = first.tupletNotes;
        group.space = first.tupletSpace;
        auto total = 0;
        auto shortest = kWhole;
        for (; i < count; ++i)
        {
            const auto& d = voice.beats[static_cast<std::size_t>(i)].duration;
            if (d.tupletNotes != group.notes || d.tupletSpace != group.space)
                break;
            group.last = i;
            total += writtenTicks(d);
            shortest = std::min(shortest, kWhole / std::max(1, d.denominator));
            if (total % (group.notes * shortest) == 0)
            {
                ++i;
                break;
            }
        }
        groups.push_back(group);
    }
    return groups;
}

std::vector<BeatGroup> beamGroups(const Voice& voice, const MeasureHeader& header)
{
    const auto count = static_cast<int>(voice.beats.size());
    const auto spans = beatSpans(voice);
    const Grouping grouping(header);

    std::vector<int> group(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
        group[static_cast<std::size_t>(i)] = grouping.indexAt(spans[static_cast<std::size_t>(i)].start);

    // In simple time, two quarters that hold nothing but plain eighths share one beam.
    if (header.denominator <= 4)
        for (int half = 0; half * 2 * kTicksPerQuarter < header.ticks(); ++half)
        {
            const auto from = half * 2 * kTicksPerQuarter;
            const auto to = from + 2 * kTicksPerQuarter;
            auto eighths = 0;
            for (int i = 0; i < count; ++i)
            {
                const auto& span = spans[static_cast<std::size_t>(i)];
                const auto& beat = voice.beats[static_cast<std::size_t>(i)];
                if (span.start >= from && span.start < to && beat.duration == Duration { 8 } && !beat.isRest()
                    && span.start % (kTicksPerQuarter / 2) == 0)
                    ++eighths;
            }
            if (eighths == 4 && (header.numerator % 2 == 0 || header.numerator > 3))
                for (int i = 0; i < count; ++i)
                    if (spans[static_cast<std::size_t>(i)].start >= from && spans[static_cast<std::size_t>(i)].start < to)
                        group[static_cast<std::size_t>(i)] = half * 2;
        }

    // A tuplet stays in one piece even where it runs across a beat.
    std::vector<int> tuplet(static_cast<std::size_t>(count), -1);
    std::vector<bool> crossesBeat;
    for (const auto& t : tupletGroups(voice))
    {
        for (int i = t.first; i <= t.last; ++i)
            tuplet[static_cast<std::size_t>(i)] = static_cast<int>(crossesBeat.size());
        crossesBeat.push_back(group[static_cast<std::size_t>(t.first)] != group[static_cast<std::size_t>(t.last)]);
    }
    const auto crosses = [&](int id) { return id >= 0 && crossesBeat[static_cast<std::size_t>(id)]; };

    std::vector<BeatGroup> result;
    auto start = -1;
    const auto close = [&](int last)
    {
        if (start >= 0 && last > start)
            result.push_back({ start, last });
        start = -1;
    };
    for (int i = 0; i < count; ++i)
    {
        const auto at = static_cast<std::size_t>(i);
        if (voice.beats[at].isRest() || beamCount(voice.beats[at].duration) == 0)
        {
            close(i - 1);
            continue;
        }
        if (start >= 0)
        {
            const auto sameTuplet = tuplet[at] >= 0 && tuplet[at] == tuplet[at - 1];
            const auto split = tuplet[at] != tuplet[at - 1] && (crosses(tuplet[at]) || crosses(tuplet[at - 1]));
            if (!sameTuplet && (group[at] != group[at - 1] || split))
                close(i - 1);
        }
        if (start < 0)
            start = i;
    }
    close(count - 1);
    return result;
}

} // namespace toanjam
