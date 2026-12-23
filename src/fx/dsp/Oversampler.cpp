#include "fx/dsp/Oversampler.h"

namespace toanjam::fx
{

namespace
{
constexpr double kPassBandHz = 19000.0;
constexpr double kStopBandDb = -90.0;
} // namespace

void RateDoubler::prepare(double highRate, double passBandHz)
{
    const auto transition = juce::jlimit(0.05, 0.45, 2.0 * (0.25 - passBandHz / highRate));
    const auto design = juce::dsp::FilterDesign<double>::designIIRLowpassHalfBandPolyphaseAllpassMethod(transition, kStopBandDb);
    jassert(design.alpha.size() <= 2 * kMaxStages);

    up_ = {};
    std::array delays { 0.0, 1.0 }; // the odd branch sits one sample later
    for (int i = 0; i < design.alpha.size(); ++i)
    {
        const auto a = design.alpha[i];
        auto& branch = up_[static_cast<std::size_t>(i % 2)];
        branch.coefficients[static_cast<std::size_t>(branch.stages++)] = a;
        delays[static_cast<std::size_t>(i % 2)] += 2.0 * (1.0 - a) / (1.0 + a);
    }
    down_ = up_;
    delay_ = 0.5 * (delays[0] + delays[1]);
}

void RateDoubler::reset()
{
    for (auto* branches : { &up_, &down_ })
        for (auto& branch : *branches)
            branch.x = branch.y = {};
}

void RateDoubler::up(const Pair* low, Pair* high, int lowCount)
{
    for (int i = 0; i < lowCount; ++i)
    {
        high[2 * i] = up_[0].process(low[i]);
        high[2 * i + 1] = up_[1].process(low[i]);
    }
}

void RateDoubler::down(const Pair* high, Pair* low, int lowCount)
{
    for (int i = 0; i < lowCount; ++i)
        low[i] = 0.5 * (down_[0].process(high[2 * i + 1]) + down_[1].process(high[2 * i]));
}

void Oversampler::prepare(const Clock& clock)
{
    stages_ = clock.sampleRate < 60000.0 ? 3 : clock.sampleRate < 120000.0 ? 2 : 1;
    auto rate = clock.sampleRate;
    for (int i = 0; i < stages_; ++i)
    {
        rate *= 2.0;
        bands_[static_cast<std::size_t>(i)].prepare(rate, std::min(kPassBandHz, clock.sampleRate * 0.42));
        buffers_[static_cast<std::size_t>(i)].assign(static_cast<std::size_t>(Clock::kMaxFrames << (i + 1)), {});
    }
    highRate_ = rate;
}

void Oversampler::reset()
{
    for (auto& band : bands_)
        band.reset();
}

double Oversampler::delay() const
{
    auto total = 0.0;
    for (int i = 0; i < stages_; ++i)
        // Decimation hands out the later of each two samples, which takes one off.
        total += (2.0 * bands_[static_cast<std::size_t>(i)].delay() - 1.0) / static_cast<double>(2 << i);
    return total;
}

} // namespace toanjam::fx
