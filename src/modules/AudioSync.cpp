#include "modules/AudioSync.h"

#include <algorithm>
#include <tuple>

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

bool isBar(const SyncPoint& pin)
{
    return pin.tick == 0;
}
} // namespace

bool pinMeasure(Score& score, const std::vector<PlayedMeasure>& timeline, int measureIndex, double audioSec, bool moveLater)
{
    if (measureIndex < 0 || measureIndex >= static_cast<int>(score.measures.size()))
        return false;

    auto& pins = score.syncPoints;
    if (pins.empty() && measureIndex > 0)
        pins.push_back({ 0, startOf(timeline, 0) });
    std::sort(pins.begin(), pins.end(), [](const SyncPoint& a, const SyncPoint& b)
    { return std::tie(a.measureIndex, a.tick) < std::tie(b.measureIndex, b.tick); });

    // The pinned bars on each side, and how close the moved one may come to them.
    const SyncPoint* before = nullptr;
    const SyncPoint* after = nullptr;
    for (const auto& pin : pins)
    {
        if (isBar(pin) && pin.measureIndex < measureIndex)
            before = &pin;
        if (isBar(pin) && pin.measureIndex > measureIndex && after == nullptr)
            after = &pin;
    }
    auto target = std::max(0.0, audioSec);
    if (after != nullptr && !moveLater)
        target = std::min(target, after->audioSec - kShortestMeasureSec * (after->measureIndex - measureIndex));
    if (before != nullptr)
        target = std::max(target, before->audioSec + kShortestMeasureSec * (measureIndex - before->measureIndex));

    const auto pinned = pinnedTime(score, measureIndex);
    const auto from = pinned.value_or(startOf(timeline, measureIndex));
    const auto moved = target - from;
    const auto low = before != nullptr ? before->audioSec : 0.0;
    const auto high = after != nullptr ? after->audioSec : 0.0;
    const auto firstLater = after != nullptr ? after->measureIndex : static_cast<int>(score.measures.size());
    const auto lastEarlier = before != nullptr ? before->measureIndex : -1;
    for (auto& pin : pins)
    {
        if (pin.measureIndex >= firstLater)
            pin.audioSec += moveLater ? moved : 0.0;
        else if (pin.measureIndex >= measureIndex)
            pin.audioSec = moveLater || after == nullptr || high <= from
                               ? pin.audioSec + moved
                               : target + (pin.audioSec - from) * (high - target) / (high - from);
        else if (pin.measureIndex >= lastEarlier && from > low)
            pin.audioSec = low + (pin.audioSec - low) * (target - low) / (from - low);
    }
    if (!pinned)
        pins.push_back({ measureIndex, target });
    return true;
}

bool unpinMeasure(Score& score, int measureIndex)
{
    return std::erase_if(score.syncPoints, [=](const SyncPoint& p) { return p.measureIndex == measureIndex; }) > 0;
}

std::optional<double> pinnedTime(const Score& score, int measureIndex)
{
    for (const auto& pin : score.syncPoints)
        if (isBar(pin) && pin.measureIndex == measureIndex)
            return pin.audioSec;
    return std::nullopt;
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
    return Result { 60.0 / period, (sumTime - period * sumIndex) / n, count() };
}

bool applyTapTempo(Score& score, const std::vector<PlayedMeasure>& timeline, int measureIndex,
                   const TapTempo::Result& tapped)
{
    if (measureIndex < 0 || measureIndex >= static_cast<int>(score.measures.size()))
        return false;

    auto& header = score.measures[static_cast<std::size_t>(measureIndex)];
    const auto beatsPerBar = std::max(1, header.ticks() / beatTicks(header));
    const auto last = std::min(measureIndex + std::max(1, tapped.beats / beatsPerBar), static_cast<int>(score.measures.size()) - 1);

    // What was pinned in the tapped bars gives way to the taps. Pinning the bar after them
    // too carries the tapped tempo on from there.
    std::erase_if(score.syncPoints, [=](const SyncPoint& p) { return p.measureIndex >= measureIndex && p.measureIndex <= last; });
    pinMeasure(score, timeline, measureIndex, tapped.firstBeatSec);
    if (last > measureIndex)
        pinMeasure(score, timeline, last, tapped.firstBeatSec + (last - measureIndex) * beatsPerBar * 60.0 / tapped.beatsPerMinute);

    const auto quarters = tapped.beatsPerMinute * beatTicks(header) / kTicksPerQuarter;
    header.tempoBpm = quarters;
    if (measureIndex == 0)
        score.initialTempoBpm = quarters;
    return true;
}

} // namespace toanjam
