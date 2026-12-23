#include "audio/synth/ToneVoice.h"

#include <algorithm>
#include <cmath>

namespace toanjam
{

namespace
{
constexpr float kTwoPi = 6.2831853f;

// Remaining share after a time, for an envelope that falls 60 dB in decaySec.
float decayFactor(float seconds, float decaySec)
{
    return decaySec > 0.0f ? std::exp(-6.9078f * seconds / decaySec) : 1.0f;
}

// Smooths the step of a naive saw or pulse over one sample on each side (polyBLEP).
float blep(float phase, float step)
{
    if (phase < step)
    {
        const auto t = phase / step;
        return t + t - t * t - 1.0f;
    }
    if (phase > 1.0f - step)
    {
        const auto t = (phase - 1.0f) / step;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
} // namespace

void ToneVoice::prepare(double sampleRate, std::uint32_t seed)
{
    sampleRate_ = sampleRate;
    seed_ = seed;
    active_ = false;
}

void ToneVoice::start(const NoteEvent& note, const PitchPoint* curve, const TonePatch& patch)
{
    const auto connected = active_ && !released_ && note.attack != Attack::pick;
    patch_ = patch;
    pitch_.start(note, curve, patch.vibratoCents);
    velocity_ = note.velocity;
    lengthSec_ = note.lengthSec;
    repickSec_ = nextRepickSec_ = note.repickSec;
    released_ = false;
    active_ = true;
    if (connected)
        return;

    attacking_ = true;
    envelope_ = 0.0f;
    filterEnvelope_ = 1.0f;
    low_ = band_ = 0.0f;
    for (std::size_t i = 0; i < partials_.size(); ++i)
        partials_[i] = { 0.0f, 1.0f, patch_.partials[i].level, 1.0f };
    for (auto& phase : phases_)
        phase = 0.5f + 0.4f * noise();
    phases_[0] = 0.5f;
}

float ToneVoice::oscillator(int index, float step)
{
    auto& phase = phases_[static_cast<std::size_t>(index)];
    phase += step;
    if (phase >= 1.0f)
        phase -= 1.0f;
    if (patch_.wave == TonePatch::Wave::saw)
        return 2.0f * phase - 1.0f - blep(phase, step);

    auto falling = phase - patch_.pulseWidth;
    if (falling < 0.0f)
        falling += 1.0f;
    return (phase < patch_.pulseWidth ? 1.0f : -1.0f) + blep(phase, step) - blep(falling, step)
         + 1.0f - 2.0f * patch_.pulseWidth;
}

void ToneVoice::updateEnvelope(float seconds)
{
    if (released_)
        envelope_ *= decayFactor(seconds, patch_.releaseSec);
    else if (attacking_)
    {
        envelope_ += seconds / std::max(patch_.attackSec, 0.0005f);
        if (envelope_ >= 1.0f)
        {
            envelope_ = 1.0f;
            attacking_ = false;
        }
    }
    else
        envelope_ = patch_.sustain + (envelope_ - patch_.sustain) * decayFactor(seconds, patch_.decaySec);
}

void ToneVoice::render(float* output, int numSamples, double songSecPerSample)
{
    const auto rate = static_cast<float>(sampleRate_);
    while (active_ && numSamples > 0)
    {
        const auto count = std::min(numSamples, kControlInterval);
        const auto seconds = static_cast<float>(count) / rate;

        const auto age = static_cast<float>(pitch_.songAge());
        if (age >= lengthSec_)
            released_ = true;
        if (repickSec_ > 0.0f && !released_ && age >= nextRepickSec_)
        {
            nextRepickSec_ += repickSec_;
            attacking_ = true;
            envelope_ *= 0.5f;
        }

        const auto pitch = pitch_.pitch();
        const auto step = std::min(midiToHz(pitch) / rate, 0.45f);
        const auto keyScale = std::exp2((57.0f - pitch) / 24.0f); // halves every two octaves up

        const auto before = envelope_;
        updateEnvelope(seconds);
        const auto envelopeStep = (envelope_ - before) / static_cast<float>(count);
        filterEnvelope_ *= decayFactor(seconds, std::max(patch_.decaySec, 0.1f) * 0.6f);

        struct Spin { float re, im, fade; };
        std::array<Spin, TonePatch::maxPartials> spins {};
        auto partialCount = 0;
        for (std::size_t i = 0; i < partials_.size(); ++i)
        {
            const auto& partial = patch_.partials[i];
            const auto w = kTwoPi * step * partial.ratio;
            if (partial.level == 0.0f)
                break;
            ++partialCount;
            const auto audible = w < 2.8f;
            spins[i] = { audible ? std::cos(w) : 0.0f, audible ? std::sin(w) : 0.0f,
                         decayFactor(1.0f / rate, partial.decaySec * keyScale) };
        }

        std::array<float, kMaxUnison> steps {};
        for (int i = 0; i < patch_.unison; ++i)
            steps[static_cast<std::size_t>(i)] = step * std::exp2(patch_.detuneCents / 1200.0f * static_cast<float>(i == 2 ? -1 : i));

        // Trapezoidal state variable low-pass; louder notes open it further.
        const auto open = patch_.cutoffEnvelope * filterEnvelope_ + (velocity_ - 0.75f) * 1.6f;
        const auto cutoff = std::clamp(patch_.cutoffHz * std::exp2(open) / keyScale, 60.0f, rate * 0.45f);
        const auto g = std::tan(kTwoPi * 0.5f * cutoff / rate);
        const auto h = 1.0f / (1.0f + 1.2f * g + g * g);
        const auto filtered = patch_.cutoffHz > 0.0f;

        auto gain = before;
        for (int i = 0; i < count; ++i)
        {
            auto raw = patch_.noiseLevel > 0.0f ? patch_.noiseLevel * noise() : 0.0f;
            if (patch_.waveLevel > 0.0f)
                for (int u = 0; u < patch_.unison; ++u)
                    raw += patch_.waveLevel * oscillator(u, steps[static_cast<std::size_t>(u)]);
            if (filtered)
            {
                const auto high = (raw - low_ - (1.2f + g) * band_) * h;
                const auto bandNext = band_ + g * high;
                band_ = bandNext + g * high;
                const auto lowNext = low_ + g * bandNext;
                low_ = lowNext + g * bandNext;
                raw = lowNext;
            }
            for (int p = 0; p < partialCount; ++p)
            {
                auto& rotor = partials_[static_cast<std::size_t>(p)];
                const auto& spin = spins[static_cast<std::size_t>(p)];
                const auto re = rotor.re * spin.re - rotor.im * spin.im;
                rotor.im = rotor.re * spin.im + rotor.im * spin.re;
                rotor.re = re;
                rotor.level *= spin.fade;
                raw += rotor.re * rotor.level;
            }
            output[i] += raw * gain * velocity_ * patch_.level;
            gain += envelopeStep;
        }

        for (int p = 0; p < partialCount; ++p)
        {
            auto& rotor = partials_[static_cast<std::size_t>(p)];
            const auto length = std::sqrt(rotor.re * rotor.re + rotor.im * rotor.im);
            if (length > 1.0e-6f)
            {
                rotor.re /= length;
                rotor.im /= length;
            }
        }

        auto loudest = patch_.waveLevel + patch_.noiseLevel;
        for (int p = 0; p < partialCount; ++p)
            loudest += partials_[static_cast<std::size_t>(p)].level;
        if (!attacking_ && envelope_ * loudest < 3.0e-5f)
            active_ = false;

        pitch_.advance(songSecPerSample * count, count / sampleRate_);
        output += count;
        numSamples -= count;
    }
}

} // namespace toanjam
