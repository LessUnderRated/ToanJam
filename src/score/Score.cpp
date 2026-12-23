#include "score/Score.h"

#include <algorithm>

namespace toanjam
{

int Duration::ticks() const
{
    const auto base = kTicksPerQuarter * 4 / std::max(1, denominator);
    auto total = base;
    for (int i = 0, extra = base / 2; i < dots; ++i, extra /= 2)
        total += extra;
    return total * std::max(1, tupletSpace) / std::max(1, tupletNotes);
}

double Score::tempoAt(int measureIndex) const
{
    const auto last = std::min(measureIndex, static_cast<int>(measures.size()) - 1);
    for (int i = last; i >= 0; --i)
        if (const auto& tempo = measures[static_cast<std::size_t>(i)].tempoBpm)
            return *tempo;
    return initialTempoBpm;
}

Score makeEmptyScore(int measureCount)
{
    Score score;
    score.title = "Untitled";
    score.measures.resize(static_cast<std::size_t>(std::max(1, measureCount)));
    ScoreTrack track;
    track.name = "Guitar";
    track.role = TrackRole::lead;
    track.measures.resize(score.measures.size());
    score.tracks.push_back(std::move(track));
    return score;
}

ScorePosition scorePositionAt(const Score& score, const std::vector<PlayedMeasure>& timeline, double timeSec)
{
    if (timeline.empty() || score.measures.empty())
        return {};

    auto it = std::upper_bound(timeline.begin(), timeline.end(), timeSec,
                               [](double t, const PlayedMeasure& m) { return t < m.startSec; });
    const auto& played = it == timeline.begin() ? *it : *(it - 1);
    const auto index = std::clamp(played.measureIndex, 0, static_cast<int>(score.measures.size()) - 1);
    const auto length = std::max(1.0e-6, played.endSec - played.startSec);
    const auto fraction = std::clamp((timeSec - played.startSec) / length, 0.0, 1.0);
    return { index, static_cast<int>(fraction * score.measures[static_cast<std::size_t>(index)].ticks()) };
}

double timeAtScorePosition(const Score& score, const std::vector<PlayedMeasure>& timeline,
                           ScorePosition position, double notBeforeSec)
{
    if (position.measureIndex < 0 || position.measureIndex >= static_cast<int>(score.measures.size()))
        return 0.0;

    const auto ticks = std::max(1, score.measures[static_cast<std::size_t>(position.measureIndex)].ticks());
    std::optional<double> first;
    for (const auto& played : timeline)
    {
        if (played.measureIndex != position.measureIndex)
            continue;
        const auto time = played.startSec + (played.endSec - played.startSec) * position.tick / ticks;
        if (time >= notBeforeSec - 1.0e-6)
            return time;
        if (!first)
            first = time;
    }
    return first.value_or(0.0);
}

} // namespace toanjam
