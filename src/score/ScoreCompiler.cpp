#include "score/Score.h"

#include "score/ScoreClock.h"
#include "score/TempoFit.h"
#include "score/TrackCompiler.h"

#include <algorithm>

namespace toanjam
{

namespace
{

constexpr double kTempoToleranceSec = 0.002;

void addTiming(Song& song, const Score& score, const ScoreClock& clock)
{
    std::vector<double> quarters, times;
    auto quarter = 0.0;
    const auto& timeline = clock.timeline();
    for (std::size_t played = 0; played < timeline.size(); ++played)
    {
        const auto& header = score.measures[static_cast<std::size_t>(timeline[played].measureIndex)];
        const auto startSec = timeline[played].startSec;
        if (song.timeSignatures.empty() || song.timeSignatures.back().numerator != header.numerator
            || song.timeSignatures.back().denominator != header.denominator)
            song.timeSignatures.push_back({ startSec, header.numerator, header.denominator });

        // Every pass through a repeat counts as a new measure here, so measures never share an index.
        const auto beats = std::max(1, header.numerator);
        for (int beat = 0; beat < beats; ++beat)
        {
            const auto tick = static_cast<double>(header.ticks()) * beat / beats;
            song.beats.push_back({ clock.timeAt(played, tick), static_cast<int>(played), beat });
            quarters.push_back(quarter + tick / kTicksPerQuarter);
            times.push_back(song.beats.back().timeSec);
        }
        quarter += static_cast<double>(header.ticks()) / kTicksPerQuarter;
    }
    if (!timeline.empty())
    {
        quarters.push_back(quarter);
        times.push_back(timeline.back().endSec);
    }

    // With no recording to follow the marks are exact, so there is nothing to smooth.
    const auto tolerance = score.syncPoints.empty() ? 1.0e-7 : kTempoToleranceSec;
    for (const auto& step : fitTempo(quarters, times, tolerance))
        song.tempoMap.push_back({ times[step.index], step.bpm });
}

void addSections(Song& song, const Score& score, const std::vector<PlayedMeasure>& timeline)
{
    for (const auto& played : timeline)
    {
        const auto& label = score.measures[static_cast<std::size_t>(played.measureIndex)].label;
        if (!label.empty())
        {
            if (!song.sections.empty())
                song.sections.back().endSec = played.startSec;
            song.sections.push_back({ played.startSec, played.endSec, label });
        }
    }
    if (!song.sections.empty())
        song.sections.back().endSec = timeline.back().endSec;
}

} // namespace

CompiledScore compileScore(const Score& score)
{
    const ScoreClock clock(score);

    CompiledScore result;
    result.timeline = clock.timeline();
    auto& song = result.song;
    song.title = score.title;
    song.artist = score.artist;
    song.album = score.album;
    song.backingAudioPath = score.backingAudioPath;
    addTiming(song, score, clock);
    addSections(song, score, result.timeline);
    for (const auto& track : score.tracks)
        song.tracks.push_back(compileTrack(track, score.measures, clock));
    return result;
}

} // namespace toanjam
