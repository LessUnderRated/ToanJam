#include "fx/dsp/Tone.h"

#include <complex>

#include "fx/dsp/CabinetImpulse.h"

namespace toanjam::fx
{

namespace
{
constexpr std::array<double, Equaliser::kBands> kBandHz { 80.0, 250.0, 750.0, 2200.0, 6000.0 };
constexpr double kBandQ = 0.85;

void setBand(Svf& filter, double sampleRate, std::size_t band, double db)
{
    if (band == 0)
        filter.lowShelf(sampleRate, kBandHz[band] * 1.4, db);
    else if (band + 1 == kBandHz.size())
        filter.highShelf(sampleRate, kBandHz[band] * 0.75, db);
    else
        filter.bell(sampleRate, kBandHz[band], kBandQ, db);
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
    if (mic_.step(values[FxParam::cabMic], jump) || jump)
        micShelf_.highShelf(clock_.sampleRate, 2400.0, micDb(mic_.value()));
    if (lowCut_.step(values[FxParam::cabLowCut], jump) || jump)
        lowCutFilter_.highPass(clock_.sampleRate, lowCut_.value());
    if (highCut_.step(values[FxParam::cabHighCut], jump) || jump)
        highCutFilter_.lowPass(clock_.sampleRate, highCut_.value());
}

void Cabinet::process(Pair* samples, int count)
{
    convolver_.process(samples, count);
    micShelf_.process(samples, count);
    lowCutFilter_.process(samples, count);
    highCutFilter_.process(samples, count);
}

double Equaliser::gainDbAt(const FxValues& values, double hz)
{
    // The response of the analogue filters the digital ones follow.
    const std::complex<double> s(0.0, hz);
    std::complex<double> total = 1.0;
    for (std::size_t band = 0; band < kBandHz.size(); ++band)
    {
        const auto a = std::pow(10.0, values[bandParam(band)] / 40.0);
        const auto shelf = band == 0 || band + 1 == kBandHz.size();
        const auto corner = kBandHz[band] * (band == 0 ? 1.4 : shelf ? 0.75 : 1.0);
        const auto w = s / corner;
        const auto root = std::sqrt(a) * w / 0.7071;
        if (band == 0)
            total *= a * (w * w + root + a) / (a * w * w + root + 1.0);
        else if (shelf)
            total *= a * (a * w * w + root + 1.0) / (w * w + root + a);
        else
            total *= (w * w + w * a / kBandQ + 1.0) / (w * w + w / (a * kBandQ) + 1.0);
    }
    return 20.0 * std::log10(std::abs(total));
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
            setBand(filters_[band], clock_.sampleRate, band, gains_[band].value());
}

void Equaliser::process(Pair* samples, int count)
{
    for (auto& filter : filters_)
        filter.process(samples, count);
}

} // namespace toanjam::fx
