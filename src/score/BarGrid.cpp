#include "score/BarGrid.h"

#include "score/Score.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{

constexpr double kAlmostOnBeat = 1.0 / 16.0; // of a beat
constexpr double kDefaultBeatSec = 0.5;
constexpr std::size_t kMaxBars = 20000;

double lastBeatLength(const Bar& bar)
{
    return bar.beatTimes[bar.beatTimes.size() - 1] - bar.beatTimes[bar.beatTimes.size() - 2];
}

std::vector<Bar> authoredBars(const Song& song)
{
    std::vector<Bar> bars;
    const auto& beats = song.beats;
    for (std::size_t begin = 0; begin < beats.size();)
    {
        auto end = begin + 1;
        while (end < beats.size() && beats[end].beatInMeasure != 0)
            ++end;

        Bar bar;
        for (auto i = begin; i < end; ++i)
            bar.beatTimes.push_back(beats[i].timeSec);
        bar.numerator = static_cast<int>(end - begin);

        const auto signature = song.timeSignatureAt(beats[begin].timeSec);
        bar.denominator = std::max(1, signature.denominator);
        if (end < beats.size())
        {
            bar.beatTimes.push_back(beats[end].timeSec);
        }
        else
        {
            // Nothing marks the end of the last beat, and the grid may stop inside the last bar.
            const auto length = end >= 2 ? beats[end - 1].timeSec - beats[end - 2].timeSec : kDefaultBeatSec;
            bar.numerator = std::max(bar.numerator, signature.numerator);
            while (static_cast<int>(bar.beatTimes.size()) <= bar.numerator)
                bar.beatTimes.push_back(bar.beatTimes.back() + length);
        }
        bars.push_back(std::move(bar));
        begin = end;
    }
    return bars;
}

} // namespace

int Bar::beatTicks() const
{
    return kTicksPerQuarter * 4 / denominator;
}

std::vector<Bar> barsOf(const Song& song)
{
    auto bars = authoredBars(song);
    if (bars.empty())
        return bars;

    auto firstNote = bars.front().beatTimes.front();
    auto lastSound = 0.0;
    for (const auto& track : song.tracks)
        for (const auto& note : track.notes)
        {
            firstNote = std::min(firstNote, note.timeSec);
            lastSound = std::max(lastSound, note.timeSec + note.durationSec);
        }

    // Notes ahead of the first beat get a short pickup bar.
    const auto start = bars.front().beatTimes.front();
    const auto beat = bars.front().beatTimes[1] - start;
    if (start - firstNote > beat * kAlmostOnBeat)
    {
        Bar pickup;
        pickup.denominator = bars.front().denominator;
        pickup.numerator = static_cast<int>(std::ceil((start - firstNote) / beat - kAlmostOnBeat));
        const auto from = std::max(0.0, start - pickup.numerator * beat);
        for (int i = 0; i <= pickup.numerator; ++i)
            pickup.beatTimes.push_back(from + (start - from) * i / pickup.numerator);
        bars.insert(bars.begin(), std::move(pickup));
    }

    while (bars.back().beatTimes.back() < lastSound && bars.size() < kMaxBars)
    {
        auto next = bars.back();
        const auto length = lastBeatLength(next);
        for (std::size_t i = 0; i < next.beatTimes.size(); ++i)
            next.beatTimes[i] = bars.back().beatTimes.back() + length * static_cast<double>(i);
        bars.push_back(std::move(next));
    }

    auto tick = 0;
    for (auto& bar : bars)
    {
        bar.startTick = tick;
        tick = bar.endTick();
    }
    return bars;
}

} // namespace toanjam
