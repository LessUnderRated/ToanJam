#include "fx/dsp/Tone.h"

#include "fx/dsp/CabinetImpulse.h"

namespace toanjam::fx
{

namespace
{
constexpr std::array<double, Equaliser::kBands> kBandHz { 80.0, 250.0, 750.0, 2200.0, 6000.0 };
constexpr double kLowShelfHz = 112.0; // half way up; the full gain is reached at the band's own frequency
constexpr double kHighShelfHz = 4500.0;
constexpr double kBandQ = 0.85;
constexpr double kMicHz = 2400.0;

void setBand(Svf& filter, double sampleRate, std::size_t band, double db, int frames)
{
    if (band == 0)
        filter.lowShelf(sampleRate, kLowShelfHz, db, frames);
    else if (band + 1 == kBandHz.size())
        filter.highShelf(sampleRate, kHighShelfHz, db, frames);
    else
        filter.bell(sampleRate, kBandHz[band], kBandQ, db, frames);
}

FxParam bandParam(std::size_t band) { return static_cast<FxParam>(static_cast<std::size_t>(FxParam::eqLow) + band); }

// From the bright centre of the cone (0) to its edge (1).
double micDb(double percent) { return 3.0 - 0.14 * percent; }
} // namespace

void Cabinet::prepare(const Clock& clock)
{
    clock_ = clock;
    convolver_.prepare(static_cast<int>(kLongestImpulseSec * clock.sampleRate) / Impulse::kPart + 1);
    for (auto* glide : { &mic_, &lowCut_, &highCut_ })
        glide->prepare(clock);
    reset();
}

void Cabinet::reset()
{
    convolver_.reset();
    for (auto* filter : { &micShelf_, &lowCutFilter_, &highCutFilter_ })
        filter->reset();
}

void Cabinet::control(const FxValues& values, bool jump)
{
    const auto frames = jump ? 0 : clock_.frames;
    if (mic_.step(values[FxParam::cabMic], jump) || jump)
        micShelf_.highShelf(clock_.sampleRate, kMicHz, micDb(mic_.value()), frames);
    if (lowCut_.step(values[FxParam::cabLowCut], jump) || jump)
        lowCutFilter_.highPass(clock_.sampleRate, lowCut_.value(), frames);
    if (highCut_.step(values[FxParam::cabHighCut], jump) || jump)
        highCutFilter_.lowPass(clock_.sampleRate, highCut_.value(), frames);
}

void Cabinet::process(Pair* samples, int count)
{
    convolver_.process(samples, count);
    micShelf_.process(samples, count);
    lowCutFilter_.process(samples, count);
    highCutFilter_.process(samples, count);
}

double Cabinet::shapeDbAt(const FxValues& values, double hz)
{
    return highShelfDbAt(hz, kMicHz, micDb(values[FxParam::cabMic])) + lowPassDbAt(hz, values[FxParam::cabHighCut])
           + lowPassDbAt(values[FxParam::cabLowCut], hz);
}

double Equaliser::gainDbAt(const FxValues& values, double hz)
{
    auto total = 0.0;
    for (std::size_t band = 0; band < kBandHz.size(); ++band)
    {
        const auto db = values[bandParam(band)];
        if (band == 0)
            total += lowShelfDbAt(hz, kLowShelfHz, db);
        else if (band + 1 == kBandHz.size())
            total += highShelfDbAt(hz, kHighShelfHz, db);
        else
            total += bellDbAt(hz, kBandHz[band], kBandQ, db);
    }
    return total;
}

void Equaliser::prepare(const Clock& clock)
{
    clock_ = clock;
    for (auto& gain : gains_)
        gain.prepare(clock);
    reset();
}

void Equaliser::reset()
{
    for (auto& filter : filters_)
        filter.reset();
}

void Equaliser::control(const FxValues& values, bool jump)
{
    for (std::size_t band = 0; band < filters_.size(); ++band)
        if (gains_[band].step(values[bandParam(band)], jump) || jump)
            setBand(filters_[band], clock_.sampleRate, band, gains_[band].value(), jump ? 0 : clock_.frames);
}

void Equaliser::process(Pair* samples, int count)
{
    for (auto& filter : filters_)
        filter.process(samples, count);
}

} // namespace toanjam::fx
