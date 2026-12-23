#include "scoreview/PlaybackMap.h"

#include <cmath>

namespace toanjam
{

double nearestTimeOf(const SongDocument& document, ScorePosition position, double nowSec)
{
    const auto& timeline = document.timeline();
    const auto score = document.score();
    auto best = timeAtScorePosition(*score, timeline, position);
    for (const auto& played : timeline)
    {
        if (played.measureIndex != position.measureIndex)
            continue;
        const auto time = timeAtScorePosition(*score, timeline, position, played.startSec);
        if (std::abs(time - nowSec) < std::abs(best - nowSec))
            best = time;
    }
    return best;
}

std::vector<TickRange> ticksBetween(const SongDocument& document, double startSec, double endSec)
{
    std::vector<TickRange> ranges;
    const auto score = document.score();
    for (const auto& played : document.timeline())
    {
        if (played.endSec <= startSec + 1.0e-3 || played.startSec >= endSec - 1.0e-3
            || static_cast<std::size_t>(played.measureIndex) >= score->measures.size())
            continue;
        const auto ticks = score->measures[static_cast<std::size_t>(played.measureIndex)].ticks();
        const auto perSecond = ticks / juce::jmax(1.0e-6, played.endSec - played.startSec);
        ranges.push_back({ played.measureIndex,
                           juce::roundToInt(juce::jmax(0.0, startSec - played.startSec) * perSecond),
                           juce::jmin(ticks, juce::roundToInt((endSec - played.startSec) * perSecond)) });
    }
    return ranges;
}

juce::Range<double> timesOf(const SongDocument& document, const MusicSpan& span, double nowSec)
{
    const auto start = nearestTimeOf(document, span.from, nowSec);
    return { start, juce::jmax(start, timeAtScorePosition(*document.score(), document.timeline(), span.to, start)) };
}

} // namespace toanjam
