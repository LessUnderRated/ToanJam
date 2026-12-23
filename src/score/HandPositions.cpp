#include "score/HandPositions.h"

#include <algorithm>

namespace toanjam
{

namespace
{

constexpr int kHandWidth = 4;
constexpr double kTogetherSec = 0.05; // a strum, however it is spread

struct Reach
{
    double timeSec = 0.0;
    int low = 0;
    int high = 0;
};

std::vector<Reach> fretsOverTime(const std::vector<Note>& notes)
{
    std::vector<Reach> frets;
    for (const auto& note : notes)
    {
        if (note.fret > 0)
            frets.push_back({ note.timeSec, note.fret, note.fret });
        if (note.slideTo > 0)
            frets.push_back({ note.timeSec + note.durationSec, note.slideTo, note.slideTo });
    }
    std::stable_sort(frets.begin(), frets.end(), [](const Reach& a, const Reach& b) { return a.timeSec < b.timeSec; });

    std::vector<Reach> reaches;
    for (const auto& fret : frets)
    {
        if (reaches.empty() || fret.timeSec - reaches.back().timeSec > kTogetherSec)
        {
            reaches.push_back(fret);
            continue;
        }
        reaches.back().low = std::min(reaches.back().low, fret.low);
        reaches.back().high = std::max(reaches.back().high, fret.high);
    }
    return reaches;
}

} // namespace

std::vector<HandPosition> inferHandPositions(const std::vector<Note>& notes, double startSec, double endSec)
{
    std::vector<HandPosition> positions;
    const auto reaches = fretsOverTime(notes);
    for (std::size_t i = 0; i < reaches.size();)
    {
        // Stay put for as long as one hand can cover everything.
        auto low = reaches[i].low;
        auto high = reaches[i].high;
        const auto width = std::max(kHandWidth, high - low + 1);
        auto next = i + 1;
        for (; next < reaches.size(); ++next)
        {
            const auto newLow = std::min(low, reaches[next].low);
            const auto newHigh = std::max(high, reaches[next].high);
            if (newHigh - newLow + 1 > width)
                break;
            low = newLow;
            high = newHigh;
        }

        const auto start = positions.empty() ? std::min(startSec, reaches[i].timeSec) : reaches[i].timeSec;
        if (!positions.empty())
            positions.back().endSec = start;
        // The index finger takes the lowest fret unless the hand is already somewhere that works.
        auto fret = low;
        if (!positions.empty() && positions.back().width == width)
            fret = std::clamp(positions.back().fret, std::max(1, high - width + 1), low);
        if (!positions.empty() && positions.back().fret == fret && positions.back().width == width)
            positions.back().endSec = endSec;
        else
            positions.push_back({ start, std::max(start, endSec), fret, width });
        i = next;
    }
    if (positions.empty())
        positions.push_back({ startSec, endSec, 1, kHandWidth });
    return positions;
}

} // namespace toanjam
