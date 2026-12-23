#include "modules/AudioSync.h"

#include <algorithm>

#include "modules/NoteEntry.h"

namespace toanjam
{

namespace
{
constexpr double kLongestTapGap = 2.5; // 24 beats per minute

double startOf(const std::vector<PlayedMeasure>& timeline, int measureIndex)
{
    const auto it = std::find_if(timeline.begin(), timeline.end(),
                                 [=](const PlayedMeasure& m) { return m.measureIndex == measureIndex; });
    return it != timeline.end() ? it->startSec : 0.0;
}
} // namespace

bool pinMeasure(Score& score, const std::vector<PlayedMeasure>& timeline, int measureIndex, double audioSec, bool moveLater)
{
    if (measureIndex < 0 || measureIndex >= static_cast<int>(score.measures.size()))
        return false;

    auto& pins = score.syncPoints;
    if (pins.empty() && measureIndex > 0)
        pins.push_back({ 0, startOf(timeline, 0) });
    std::sort(pins.begin(), pins.end(), [](const SyncPoint& a, const SyncPoint& b) { return a.measureIndex < b.measureIndex; });

    auto pin = std::lower_bound(pins.begin(), pins.end(), measureIndex,
                                [](const SyncPoint& p, int index) { return p.measureIndex < index; });
    auto earliest = 0.0;
    if (pin != pins.begin())
    {
        const auto& before = *std::prev(pin);
        earliest = before.audioSec + kShortestMeasureSec * (measureIndex - before.measureIndex);
    }
    const auto isNew = pin == pins.end() || pin->measureIndex != measureIndex;
    const auto next = isNew ? pin : std::next(pin);
    auto target = std::max(earliest, audioSec);
    if (!moveLater && next != pins.end())
        target = std::max(earliest, std::min(target, next->audioSec - kShortestMeasureSec * (next->measureIndex - measureIndex)));

    const auto moved = target - (isNew ? startOf(timeline, measureIndex) : pin->audioSec);
    if (moveLater)
        for (auto later = next; later != pins.end(); ++later)
            later->audioSec += moved;
    if (isNew)
        pins.insert(pin, { measureIndex, target });
    else
        pin->audioSec = target;
    return true;
}

bool unpinMeasure(Score& score, int measureIndex)
{
    return std::erase_if(score.syncPoints, [=](const SyncPoint& p) { return p.measureIndex == measureIndex; }) > 0;
}

bool isPinned(const Score& score, int measureIndex)
{
    return std::any_of(score.syncPoints.begin(), score.syncPoints.end(),
                       [=](const SyncPoint& p) { return p.measureIndex == measureIndex; });
}

void TapTempo::tap(double timeSec)
{
    if (!taps_.empty() && (timeSec <= taps_.back() || timeSec - taps_.back() > kLongestTapGap))
        taps_.clear();
    taps_.push_back(timeSec);
}

std::optional<TapTempo::Result> TapTempo::result() const
{
    if (taps_.size() < 3)
        return std::nullopt;

    const auto n = static_cast<double>(taps_.size());
    auto sumTime = 0.0;
    auto sumProduct = 0.0;
    for (std::size_t i = 0; i < taps_.size(); ++i)
    {
        sumTime += taps_[i];
        sumProduct += static_cast<double>(i) * taps_[i];
    }
    const auto sumIndex = n * (n - 1.0) / 2.0;
    const auto sumSquares = n * (n - 1.0) * (2.0 * n - 1.0) / 6.0;
    const auto period = (n * sumProduct - sumIndex * sumTime) / (n * sumSquares - sumIndex * sumIndex);
    return Result { 60.0 / period, (sumTime - period * sumIndex) / n };
}

bool applyTapTempo(Score& score, const std::vector<PlayedMeasure>& timeline, int measureIndex,
                   const TapTempo::Result& tapped)
{
    if (!pinMeasure(score, timeline, measureIndex, tapped.firstBeatSec))
        return false;

    auto& header = score.measures[static_cast<std::size_t>(measureIndex)];
    const auto quarters = tapped.beatsPerMinute * beatTicks(header) / kTicksPerQuarter;
    header.tempoBpm = quarters;
    if (measureIndex == 0)
        score.initialTempoBpm = quarters;
    return true;
}

} // namespace toanjam
