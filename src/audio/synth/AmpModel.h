#pragma once

#include <array>

#include "audio/Biquad.h"
#include "audio/synth/GmProgram.h"

namespace toanjam
{

// Turns the bare string signal into an instrument: a wooden body, or a clipping
// amplifier stage run at four times the sample rate followed by a speaker cabinet.
class AmpModel
{
public:
    void prepare(double sampleRate, const AmpPatch& patch);
    void reset();
    void process(float* samples, int count);

private:
    // Two-path allpass half-band filter; coefficients from the elliptic design of
    // Valenzuela and Constantinides (1983).
    template <int N>
    class HalfBand
    {
    public:
        explicit constexpr HalfBand(const std::array<float, N>& coefficients) : c_(coefficients) {}
        void reset() { x_.fill(0.0f); y_.fill(0.0f); }
        void up(float in, float& first, float& second);
        float down(float first, float second);

    private:
        float path(float value, std::size_t start);
        std::array<float, N> c_;
        std::array<float, N> x_ {};
        std::array<float, N> y_ {};
    };

    float clip(float x) const;

    AmpPatch patch_ {};
    bool clips_ = false;
    Biquad tighten_;
    std::array<Biquad, 6> shape_;
    float bias_ = 0.0f;
    float biasOut_ = 0.0f;

    static constexpr std::array<float, 6> kOuter { 0.06029739f, 0.21597144f, 0.41259072f, 0.60435863f, 0.77271565f, 0.92388614f };
    static constexpr std::array<float, 3> kInner { 0.09886189f, 0.36036368f, 0.74375464f };
    HalfBand<6> outerUp_ { kOuter }, outerDown_ { kOuter };
    HalfBand<3> innerUp_ { kInner }, innerDown_ { kInner };
};

} // namespace toanjam
