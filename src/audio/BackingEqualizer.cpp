#include "audio/BackingEqualizer.h"

namespace toanjam
{

void BackingEqualizer::prepare(double sampleRate)
{
    sampleRate_ = sampleRate;
    bands_ = {};
}

void BackingEqualizer::process(const BackingEq& target, float* left, float* right, int frames)
{
    const auto maxStep = static_cast<float>(frames / sampleRate_ * 200.0); // dB
    for (std::size_t i = 0; i < bands_.size(); ++i)
    {
        auto& band = bands_[i];
        const auto wanted = std::clamp(target.gainDb[i], -15.0f, 15.0f);
        if (band.gainDb == 0.0f && wanted == 0.0f)
            continue;

        if (band.gainDb != wanted)
        {
            band.gainDb = band.gainDb < wanted ? std::min(wanted, band.gainDb + maxStep)
                                               : std::max(wanted, band.gainDb - maxStep);
            const auto hz = BackingEq::frequencies[i];
            const auto coefficients = i == 0 ? Biquad::lowShelf(sampleRate_, hz, band.gainDb)
                : i + 1 == bands_.size()     ? Biquad::highShelf(sampleRate_, hz, band.gainDb)
                                             : Biquad::peak(sampleRate_, hz, 0.8, band.gainDb);
            band.left.set(coefficients);
            band.right.set(coefficients);
        }
        band.left.process(left, frames);
        band.right.process(right, frames);
        if (band.gainDb == 0.0f)
        {
            band.left.reset();
            band.right.reset();
        }
    }
}

} // namespace toanjam
