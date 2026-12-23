#include "score/ScoreClock.h"

#include "score/PlayOrder.h"

#include <algorithm>

namespace toanjam
{

ScoreClock::ScoreClock(const Score& score)
{
    std::vector<double> bpm;
    for (const auto& measure : score.measures)
        bpm.push_back(std::clamp(measure.tempoBpm.value_or(bpm.empty() ? score.initialTempoBpm : bpm.back()), 1.0, 2000.0));

    const auto order = playOrder(score.measures);
    auto time = 0.0;
    std::vector<int> ticks;
    for (const auto index : order)
    {
        const auto m = static_cast<std::size_t>(index);
        ticks.push_back(std::max(1, score.measures[m].ticks()));
        starts_.push_back(time);
        secPerTick_.push_back(60.0 / bpm[m] / kTicksPerQuarter);
        time += ticks.back() * secPerTick_.back();
    }
    pin(score.syncPoints, order);

    for (std::size_t i = 0; i < order.size(); ++i)
        timeline_.push_back({ order[i], timeAt(i, 0), timeAt(i, ticks[i]) });
    for (std::size_t i = 1; i < timeline_.size(); ++i)
        timeline_[i - 1].endSec = timeline_[i].startSec;
}

void ScoreClock::pin(const std::vector<SyncPoint>& points, const std::vector<int>& order)
{
    auto sorted = points;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const SyncPoint& a, const SyncPoint& b) { return a.audioSec < b.audioSec; });

    std::size_t from = 0;
    for (const auto& point : sorted)
    {
        // A point that cannot follow the ones before it in playing order is ignored.
        for (auto i = from; i < order.size(); ++i)
        {
            if (order[i] != point.measureIndex)
                continue;
            const Knot knot { starts_[i] + point.tick * secPerTick_[i], point.audioSec };
            if (!knots_.empty() && (knot.tempoSec <= knots_.back().tempoSec || knot.audioSec <= knots_.back().audioSec))
                continue;
            knots_.push_back(knot);
            from = i;
            break;
        }
    }

    if (knots_.empty())
        return;

    const auto speed = [](const Knot& a, const Knot& b) { return (b.audioSec - a.audioSec) / (b.tempoSec - a.tempoSec); };
    if (knots_.size() > 1)
    {
        speedBefore_ = speed(knots_[0], knots_[1]);
        speedAfter_ = speed(knots_[knots_.size() - 2], knots_.back());
    }
    // Playback cannot start before the recording does.
    if (const auto& first = knots_.front(); first.tempoSec > 0.0 && first.audioSec > 0.0)
        speedBefore_ = std::min(speedBefore_, first.audioSec / first.tempoSec);
}

double ScoreClock::toAudio(double tempoSec) const
{
    if (knots_.empty())
        return tempoSec;
    if (tempoSec <= knots_.front().tempoSec)
        return knots_.front().audioSec + (tempoSec - knots_.front().tempoSec) * speedBefore_;
    if (tempoSec >= knots_.back().tempoSec)
        return knots_.back().audioSec + (tempoSec - knots_.back().tempoSec) * speedAfter_;

    const auto after = std::upper_bound(knots_.begin(), knots_.end(), tempoSec,
                                        [](double t, const Knot& knot) { return t < knot.tempoSec; });
    const auto& a = *(after - 1);
    const auto& b = *after;
    return a.audioSec + (tempoSec - a.tempoSec) * (b.audioSec - a.audioSec) / (b.tempoSec - a.tempoSec);
}

double ScoreClock::timeAt(std::size_t played, double tick) const
{
    return toAudio(starts_[played] + tick * secPerTick_[played]);
}

} // namespace toanjam
