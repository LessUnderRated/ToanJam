#include "audio/synth/DrumKit.h"

#include <cmath>
#include <iterator>

namespace toanjam
{

namespace
{
constexpr float kTwoPi = 6.2831853f;

// Square wave pitches of the classic analogue cymbal circuit.
constexpr std::array<float, 6> kMetalHz { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };

// key, hz, bend, bendSec, toneSec, tone, ratio2, level2, noise, noiseSec, noiseHz, noiseQ, metal, metalSec, metalHz, click, pan, level, choke
constexpr DrumPatch kKit[] = {
    { 35, 48.0f, 1.6f, 0.030f, 0.42f, 1.00f, 1.6f, 0.10f, 0.05f, 0.03f, 1800.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.35f, 0.0f, 0.52f, 0 },
    { 36, 54.0f, 1.7f, 0.028f, 0.34f, 1.00f, 1.6f, 0.12f, 0.06f, 0.03f, 2600.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.50f, 0.0f, 0.52f, 0 },
    { 37, 860.0f, 0.1f, 0.005f, 0.11f, 0.35f, 2.12f, 0.60f, 0.12f, 0.05f, 3000.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.60f, 0.1f, 0.42f, 0 },
    { 38, 182.0f, 0.5f, 0.012f, 0.24f, 0.85f, 1.79f, 0.45f, 0.42f, 0.34f, 850.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.28f, 0.0f, 0.46f, 0 },
    { 39, 900.0f, 0.0f, 0.010f, 0.02f, 0.05f, 1.5f, 0.00f, 1.30f, 0.32f, 1300.0f, 1.8f, 0.0f, 0.0f, 0.0f, 0.60f, -0.1f, 0.80f, 0 },
    { 40, 205.0f, 0.5f, 0.012f, 0.20f, 0.80f, 1.83f, 0.50f, 0.46f, 0.28f, 1100.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.35f, 0.0f, 0.46f, 0 },
    { 41, 78.0f, 0.6f, 0.060f, 1.25f, 0.90f, 1.5f, 0.20f, 0.10f, 0.10f, 900.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.30f, 0.45f, 0.42f, 0 },
    { 42, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.35f, 0.13f, 8000.0f, 0.0f, 0.30f, 0.14f, 7500.0f, 0.15f, 0.30f, 0.55f, 1 },
    { 43, 92.0f, 0.6f, 0.055f, 1.15f, 0.90f, 1.5f, 0.20f, 0.10f, 0.10f, 1000.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.30f, 0.35f, 0.42f, 0 },
    { 44, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.22f, 0.09f, 7000.0f, 0.0f, 0.20f, 0.11f, 6500.0f, 0.05f, 0.30f, 0.50f, 1 },
    { 45, 112.0f, 0.6f, 0.050f, 1.05f, 0.90f, 1.5f, 0.20f, 0.10f, 0.09f, 1100.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.30f, 0.15f, 0.42f, 0 },
    { 46, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.32f, 1.20f, 7500.0f, 0.0f, 0.28f, 1.60f, 7000.0f, 0.15f, 0.30f, 0.50f, 1 },
    { 47, 135.0f, 0.6f, 0.045f, 0.98f, 0.90f, 1.5f, 0.20f, 0.10f, 0.09f, 1200.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.30f, 0.0f, 0.42f, 0 },
    { 48, 162.0f, 0.6f, 0.040f, 0.90f, 0.90f, 1.5f, 0.20f, 0.10f, 0.08f, 1300.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.30f, -0.15f, 0.42f, 0 },
    { 49, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.50f, 2.70f, 1700.0f, 0.0f, 0.22f, 3.40f, 2000.0f, 0.10f, -0.40f, 0.36f, 0 },
    { 50, 195.0f, 0.6f, 0.035f, 0.80f, 0.90f, 1.5f, 0.20f, 0.10f, 0.08f, 1400.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.30f, -0.30f, 0.42f, 0 },
    { 51, 3100.0f, 0.0f, 0.0f, 0.50f, 0.05f, 1.48f, 0.05f, 0.10f, 1.20f, 7000.0f, 0.0f, 0.22f, 2.60f, 5500.0f, 0.25f, 0.40f, 0.42f, 0 },
    { 52, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.60f, 1.80f, 1300.0f, 0.0f, 0.35f, 2.20f, 1500.0f, 0.10f, 0.45f, 0.34f, 0 },
    { 53, 2450.0f, 0.0f, 0.0f, 1.30f, 0.16f, 1.52f, 0.12f, 0.04f, 0.30f, 7000.0f, 0.0f, 0.10f, 1.20f, 5500.0f, 0.30f, 0.40f, 0.55f, 0 },
    { 54, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.30f, 0.36f, 7500.0f, 2.0f, 0.25f, 0.40f, 8500.0f, 0.10f, 0.10f, 0.75f, 0 },
    { 55, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.55f, 1.10f, 2600.0f, 0.0f, 0.22f, 1.40f, 2800.0f, 0.10f, -0.20f, 0.38f, 0 },
    { 56, 562.0f, 0.0f, 0.0f, 0.18f, 0.45f, 1.503f, 0.45f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.25f, 0.20f, 0.45f, 0 },
    { 57, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.50f, 3.00f, 1400.0f, 0.0f, 0.22f, 3.80f, 1700.0f, 0.10f, 0.50f, 0.36f, 0 },
    { 58, 1900.0f, 0.0f, 0.0f, 0.90f, 0.10f, 1.31f, 0.10f, 0.25f, 0.70f, 2600.0f, 3.0f, 0.12f, 0.80f, 3000.0f, 0.30f, -0.50f, 0.50f, 0 },
    { 59, 2850.0f, 0.0f, 0.0f, 0.60f, 0.05f, 1.44f, 0.05f, 0.12f, 1.30f, 6500.0f, 0.0f, 0.22f, 2.80f, 5200.0f, 0.25f, 0.50f, 0.42f, 0 },
    { 60, 420.0f, 0.2f, 0.010f, 0.18f, 0.80f, 1.5f, 0.10f, 0.05f, 0.02f, 3000.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.25f, -0.35f, 0.60f, 0 },
    { 61, 285.0f, 0.2f, 0.012f, 0.24f, 0.85f, 1.5f, 0.10f, 0.05f, 0.02f, 2500.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.25f, -0.35f, 0.62f, 0 },
    { 62, 330.0f, 0.1f, 0.008f, 0.09f, 0.80f, 1.5f, 0.15f, 0.12f, 0.03f, 2500.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.35f, 0.30f, 0.60f, 0 },
    { 63, 310.0f, 0.2f, 0.012f, 0.32f, 0.85f, 1.5f, 0.12f, 0.06f, 0.02f, 2200.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.25f, 0.30f, 0.62f, 0 },
    { 64, 215.0f, 0.2f, 0.015f, 0.38f, 0.90f, 1.5f, 0.12f, 0.05f, 0.02f, 1800.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.22f, 0.30f, 0.65f, 0 },
    { 65, 440.0f, 0.3f, 0.015f, 0.40f, 0.70f, 1.62f, 0.25f, 0.12f, 0.12f, 3500.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.30f, -0.25f, 0.55f, 0 },
    { 66, 300.0f, 0.3f, 0.018f, 0.45f, 0.75f, 1.62f, 0.25f, 0.12f, 0.13f, 3000.0f, 0.8f, 0.0f, 0.0f, 0.0f, 0.30f, -0.25f, 0.58f, 0 },
    { 67, 910.0f, 0.0f, 0.0f, 0.35f, 0.45f, 1.49f, 0.40f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.20f, 0.35f, 0.42f, 0 },
    { 68, 670.0f, 0.0f, 0.0f, 0.38f, 0.45f, 1.49f, 0.40f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.20f, 0.35f, 0.42f, 0 },
    { 69, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.70f, 0.09f, 6500.0f, 1.2f, 0.0f, 0.0f, 0.0f, 0.0f, -0.30f, 0.60f, 0 },
    { 70, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.70f, 0.06f, 7500.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -0.35f, 0.55f, 0 },
    { 71, 2350.0f, 0.05f, 0.020f, 0.28f, 0.45f, 1.02f, 0.30f, 0.08f, 0.15f, 4000.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.25f, 0.35f, 2 },
    { 72, 2280.0f, 0.05f, 0.020f, 0.90f, 0.45f, 1.02f, 0.30f, 0.08f, 0.60f, 4000.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.25f, 0.35f, 2 },
    { 73, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.80f, 0.10f, 3200.0f, 3.0f, 0.0f, 0.0f, 0.0f, 0.10f, 0.30f, 0.55f, 3 },
    { 74, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.80f, 0.32f, 2800.0f, 3.0f, 0.0f, 0.0f, 0.0f, 0.10f, 0.30f, 0.55f, 3 },
    { 75, 2480.0f, 0.0f, 0.0f, 0.10f, 0.80f, 1.6f, 0.10f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.30f, 0.15f, 0.50f, 0 },
    { 76, 1050.0f, 0.0f, 0.0f, 0.12f, 0.80f, 2.7f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.30f, 0.20f, 0.52f, 0 },
    { 77, 790.0f, 0.0f, 0.0f, 0.13f, 0.80f, 2.7f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.30f, 0.20f, 0.55f, 0 },
    { 78, 620.0f, 0.4f, 0.050f, 0.12f, 0.70f, 1.0f, 0.0f, 0.10f, 0.08f, 1500.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, -0.20f, 0.45f, 4 },
    { 79, 480.0f, -0.5f, 0.090f, 0.30f, 0.70f, 1.0f, 0.0f, 0.10f, 0.15f, 1200.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, -0.20f, 0.45f, 4 },
    { 80, 4100.0f, 0.0f, 0.0f, 0.12f, 0.35f, 2.24f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.03f, 0.10f, 8000.0f, 0.20f, -0.35f, 0.40f, 5 },
    { 81, 4100.0f, 0.0f, 0.0f, 1.80f, 0.35f, 2.24f, 0.25f, 0.0f, 0.0f, 0.0f, 0.0f, 0.03f, 1.20f, 8000.0f, 0.20f, -0.35f, 0.40f, 5 },
};
} // namespace

const DrumPatch& drumPatchFor(int key)
{
    static_assert(std::size(kKit) == 81 - 35 + 1);
    return kKit[std::clamp(key, 35, 81) - 35];
}

void DrumVoice::prepare(double sampleRate, std::uint32_t seed)
{
    sampleRate_ = sampleRate;
    seed_ = seed;
    active_ = false;
}

void DrumVoice::start(const DrumPatch& patch, float velocity)
{
    patch_ = &patch;
    active_ = true;
    choked_ = false;
    phase_ = secondPhase_ = 0.0f;
    bend_ = patch.bendOctaves * (0.8f + 0.3f * velocity);
    tone_ = patch.toneLevel + patch.secondLevel > 0.0f ? 1.0f : 0.0f;
    noise_ = patch.noiseLevel > 0.0f ? 1.0f : 0.0f;
    metal_ = patch.metalLevel > 0.0f ? 1.0f : 0.0f;
    click_ = patch.click * velocity;
    gain_ = patch.level * std::pow(velocity, 1.3f);
    for (auto& phase : metalPhases_)
        phase = 0.5f + 0.5f * white();
    noiseFilter_.reset();
    metalFilter_.reset();
    noiseFilter_.set(patch.noiseQ > 0.0f ? Biquad::bandPass(sampleRate_, patch.noiseHz, patch.noiseQ)
                                         : Biquad::highPass(sampleRate_, std::max(patch.noiseHz, 40.0f), 0.8));
    metalFilter_.set(Biquad::highPass(sampleRate_, std::max(patch.metalHz, 40.0f), 1.0));
}

void DrumVoice::render(float* left, float* right, int numSamples)
{
    if (!active_)
        return;

    const auto rate = static_cast<float>(sampleRate_);
    const auto fade = [rate](float seconds) { return seconds > 0.0f ? std::exp(-6.9078f / (seconds * rate)) : 0.0f; };
    const auto limit = [this](float seconds) { return choked_ ? std::min(seconds, 0.03f) : seconds; };
    const auto& p = *patch_;
    const auto toneFade = fade(limit(p.toneSec));
    const auto noiseFade = fade(limit(p.noiseSec));
    const auto metalFade = fade(limit(p.metalSec));
    const auto bendFade = fade(p.bendSec * 3.0f);
    const auto clickFade = fade(0.006f);
    const auto panLeft = std::min(1.0f, 1.0f - p.pan);
    const auto panRight = std::min(1.0f, 1.0f + p.pan);

    auto pitch = std::exp2(bend_) * p.hz / rate;
    for (int i = 0; i < numSamples; ++i)
    {
        if ((i & 7) == 0)
            pitch = std::exp2(bend_) * p.hz / rate;
        bend_ *= bendFade;

        auto out = 0.0f;
        if (tone_ > 1.0e-5f)
        {
            phase_ += pitch;
            phase_ -= std::floor(phase_);
            secondPhase_ += pitch * p.secondRatio;
            secondPhase_ -= std::floor(secondPhase_);
            out += tone_ * (p.toneLevel * std::sin(kTwoPi * phase_) + p.secondLevel * tone_ * std::sin(kTwoPi * secondPhase_));
            tone_ *= toneFade;
        }
        const auto w = white();
        if (noise_ > 1.0e-5f)
        {
            out += p.noiseLevel * noise_ * noiseFilter_.process(w);
            noise_ *= noiseFade;
        }
        if (metal_ > 1.0e-5f)
        {
            auto squares = 0.0f;
            for (std::size_t m = 0; m < kMetalHz.size(); ++m)
            {
                auto& phase = metalPhases_[m];
                phase += kMetalHz[m] * 1.9f / rate;
                if (phase >= 1.0f)
                    phase -= 1.0f;
                squares += phase < 0.5f ? 1.0f : -1.0f;
            }
            out += p.metalLevel * metal_ * metalFilter_.process(squares) * 0.5f;
            metal_ *= metalFade;
        }
        out += click_ * w;
        click_ *= clickFade;

        out *= gain_;
        left[i] += out * panLeft;
        right[i] += out * panRight;
    }
    if (tone_ + noise_ + metal_ < 4.0e-5f)
        active_ = false;
}

} // namespace toanjam
