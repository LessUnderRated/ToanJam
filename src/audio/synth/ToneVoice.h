#pragma once

#include <array>

#include "audio/synth/GmProgram.h"
#include "audio/synth/PitchCurve.h"

namespace toanjam
{

// Keyboard, wind, bowed and electronic sounds: a few sine partials, a stack of detuned
// band-limited oscillators and noise through one envelope and a low-pass filter.
class ToneVoice
{
public:
    void prepare(double sampleRate, std::uint32_t seed);

    void start(const NoteEvent& note, const PitchPoint* curve, const TonePatch& patch);
    void skipAhead(double songSec) { pitch_.advance(songSec, 0.0); } // joins a note already held
    void release() { released_ = true; }
    void silence() { active_ = false; }
    bool isActive() const { return active_; }
    bool isReleased() const { return released_; }

    void render(float* output, int numSamples, double songSecPerSample);

private:
    static constexpr int kControlInterval = 32;
    static constexpr int kMaxUnison = 3;

    struct Rotor { float re = 1.0f, im = 0.0f, level = 0.0f, fade = 1.0f; };

    float noise() { return static_cast<float>(static_cast<std::int32_t>(seed_ = seed_ * 196314165u + 907633515u)) * 4.6566129e-10f; }
    float oscillator(int index, float step);
    void updateEnvelope(float seconds);

    double sampleRate_ = 48000.0;
    TonePatch patch_ {};
    PitchCurve pitch_;
    std::array<Rotor, TonePatch::maxPartials> partials_ {};
    std::array<float, kMaxUnison> phases_ {};
    float velocity_ = 0.0f;
    float lengthSec_ = 0.0f;
    float repickSec_ = 0.0f;
    float nextRepickSec_ = 0.0f;
    bool active_ = false;
    bool released_ = false;
    bool attacking_ = false;
    float envelope_ = 0.0f;
    float filterEnvelope_ = 0.0f;
    float low_ = 0.0f;
    float band_ = 0.0f;
    std::uint32_t seed_ = 1;
};

} // namespace toanjam
