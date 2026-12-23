#include "audio/synth/AmpModel.h"

#include <cmath>

namespace toanjam
{

template <int N>
float AmpModel::HalfBand<N>::path(float value, std::size_t start)
{
    for (auto i = start; i < N; i += 2)
    {
        const auto out = c_[i] * (value - y_[i]) + x_[i];
        x_[i] = value;
        y_[i] = out;
        value = out;
    }
    return value;
}

template <int N>
void AmpModel::HalfBand<N>::up(float in, float& first, float& second)
{
    first = path(in, 0);
    second = path(in, 1);
}

template <int N>
float AmpModel::HalfBand<N>::down(float first, float second)
{
    return 0.5f * (path(second, 0) + path(first, 1));
}

void AmpModel::prepare(double sampleRate, const AmpPatch& patch)
{
    patch_ = patch;
    clips_ = patch.drive > 0.0f;
    bias_ = patch.drive > 6.0f ? 0.18f : 0.05f;
    biasOut_ = std::tanh(bias_);
    tighten_.set(Biquad::highPass(sampleRate, patch.drive > 6.0f ? 160.0 : 40.0, 0.6));

    switch (patch.cabinet)
    {
        case AmpPatch::Cabinet::none:
            shape_[0].set(Biquad::highPass(sampleRate, 30.0));
            shape_[4].set(Biquad::lowPass(sampleRate, patch.highCutHz));
            break;
        case AmpPatch::Cabinet::body:
            shape_[0].set(Biquad::highPass(sampleRate, 70.0));
            shape_[1].set(Biquad::peak(sampleRate, 105.0, 2.5, 4.0));
            shape_[2].set(Biquad::peak(sampleRate, 205.0, 2.0, 4.0));
            shape_[3].set(Biquad::peak(sampleRate, 420.0, 1.2, -4.0));
            shape_[4].set(Biquad::lowPass(sampleRate, patch.highCutHz, 0.6));
            break;
        case AmpPatch::Cabinet::guitar:
            shape_[0].set(Biquad::highPass(sampleRate, 75.0));
            shape_[1].set(Biquad::peak(sampleRate, 125.0, 1.2, 2.5));
            shape_[2].set(Biquad::peak(sampleRate, 480.0, 0.8, -3.5));
            shape_[3].set(Biquad::peak(sampleRate, 2300.0, 0.9, 4.0));
            shape_[4].set(Biquad::lowPass(sampleRate, patch.highCutHz, 0.9));
            shape_[5].set(Biquad::lowPass(sampleRate, patch.highCutHz * 1.25, 0.6));
            break;
        case AmpPatch::Cabinet::bass:
            shape_[0].set(Biquad::highPass(sampleRate, 32.0));
            shape_[1].set(Biquad::peak(sampleRate, 85.0, 0.9, 3.0));
            shape_[2].set(Biquad::peak(sampleRate, 450.0, 0.9, -3.0));
            shape_[4].set(Biquad::lowPass(sampleRate, patch.highCutHz, 0.7));
            break;
    }
    reset();
}

void AmpModel::reset()
{
    tighten_.reset();
    for (auto& filter : shape_)
        filter.reset();
    outerUp_.reset();
    outerDown_.reset();
    innerUp_.reset();
    innerDown_.reset();
}

// Close to tanh, but cheap: exact slope at zero, flat from 3 on.
float AmpModel::clip(float x) const
{
    const auto y = std::clamp(x + bias_, -3.0f, 3.0f);
    return y * (27.0f + y * y) / (27.0f + 9.0f * y * y) - biasOut_;
}

void AmpModel::process(float* samples, int count)
{
    if (clips_)
    {
        for (int i = 0; i < count; ++i)
        {
            float a, b;
            outerUp_.up(tighten_.process(samples[i]) * patch_.drive, a, b);
            float halves[2] { a, b };
            for (auto& half : halves)
            {
                innerUp_.up(half, a, b);
                half = innerDown_.down(clip(a), clip(b));
            }
            samples[i] = outerDown_.down(halves[0], halves[1]);
        }
    }
    for (auto& filter : shape_)
        filter.process(samples, count);
    for (int i = 0; i < count; ++i)
        samples[i] *= patch_.level;
}

} // namespace toanjam
