#include "tools/TunerReading.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{
constexpr double kSameNoteCents = 60.0;
constexpr int kStraysForNewNote = 2;

double centsBetween(double a, double b)
{
    return 1200.0 * std::log2(a / b);
}
} // namespace

double pitchToHz(double midi, double referenceHz)
{
    return referenceHz * std::pow(2.0, (midi - 69.0) / 12.0);
}

TunerReading readChromatic(double frequencyHz, double referenceHz)
{
    TunerReading reading;
    reading.midi = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(frequencyHz / referenceHz)));
    reading.targetHz = pitchToHz(reading.midi, referenceHz);
    reading.cents = centsBetween(frequencyHz, reading.targetHz);
    return reading;
}

TunerReading readString(double frequencyHz, double referenceHz, const std::vector<int>& openPitches,
                        std::optional<int> chosenString)
{
    if (openPitches.empty())
        return readChromatic(frequencyHz, referenceHz);

    TunerReading best;
    for (int s = 0; s < static_cast<int>(openPitches.size()); ++s)
    {
        if (chosenString && *chosenString != s)
            continue;
        const auto midi = openPitches[static_cast<std::size_t>(s)];
        const auto target = pitchToHz(midi, referenceHz);
        const auto cents = centsBetween(frequencyHz, target);
        if (best.stringIndex < 0 || std::abs(cents) < std::abs(best.cents))
            best = { midi, target, cents, s };
    }
    return best;
}

double PitchSmoother::add(double frequencyHz)
{
    const auto size = static_cast<int>(recent_.size());
    if (count_ > 0)
    {
        const auto latest = recent_[static_cast<std::size_t>((next_ + size - 1) % size)];
        if (std::abs(centsBetween(frequencyHz, latest)) > kSameNoteCents)
        {
            if (++strays_ < kStraysForNewNote)
                return latest;
            reset();
        }
    }
    strays_ = 0;
    recent_[static_cast<std::size_t>(next_)] = frequencyHz;
    next_ = (next_ + 1) % size;
    count_ = std::min(count_ + 1, size);

    std::array<double, 7> sorted {};
    for (int i = 0; i < count_; ++i)
        sorted[static_cast<std::size_t>(i)] = recent_[static_cast<std::size_t>((next_ + size - 1 - i) % size)];
    std::sort(sorted.begin(), sorted.begin() + count_);
    return sorted[static_cast<std::size_t>(count_ / 2)];
}

} // namespace toanjam
