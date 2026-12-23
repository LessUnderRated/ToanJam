#pragma once

#include <array>
#include <vector>

#include "audio/SongPlan.h"
#include "audio/synth/GmProgram.h"
#include "audio/synth/PitchCurve.h"

namespace toanjam
{

// One string as an extended Karplus-Strong loop: a delay line one period long, a decay
// filter, a dispersion allpass for stiffness, and the pulse a pluck leaves on the string.
// Loosely after Jaffe and Smith, "Extensions of the Karplus-Strong Plucked-String
// Algorithm" (1983).
class StringVoice
{
public:
    void prepare(double sampleRate, std::uint32_t seed);

    void start(const NoteEvent& note, const PitchPoint* curve, const StringPatch& patch);
    void release(); // the hand lifts or damps the string
    void silence();
    bool isActive() const { return active_; }

    // Adds to the output. songSecPerSample is the playback rate over the sample rate.
    void render(float* output, int numSamples, double songSecPerSample);

private:
    static constexpr int kControlInterval = 32;
    static constexpr int kDispersionStages = 4;

    float random() { return static_cast<float>((seed_ = seed_ * 196314165u + 907633515u)) * 2.3283064e-10f; }
    void setPitch(float pitch);
    void updateLoop(float pitch);
    void pluck(float velocity, bool upstroke);
    void updateControls();
    float readDelay(float delay) const;

    double sampleRate_ = 48000.0;
    std::vector<float> line_;
    int mask_ = 0;
    int writeIndex_ = 0;
    std::vector<float> excitation_;
    int excitationLength_ = 0;
    int excitationIndex_ = 0;

    StringPatch patch_ {};
    PitchCurve pitch_;
    std::uint32_t techniques_ = 0;
    int harmonic_ = 1;
    float velocity_ = 0.0f;
    float lengthSec_ = 0.0f;
    float repickSec_ = 0.0f;
    float nextRepickSec_ = 0.0f;
    bool upstroke_ = false;

    bool active_ = false;
    bool released_ = false;
    float frequency_ = 0.0f;
    float delay_ = 100.0f;
    float targetDelay_ = 100.0f;
    float period_ = 100.0f;
    float loopGain_ = 0.0f;
    float loopPole_ = 0.0f;
    float loopState_ = 0.0f;
    float dispersion_ = 0.0f;
    std::array<float, kDispersionStages> dispersionIn_ {};
    std::array<float, kDispersionStages> dispersionOut_ {};
    float damping_ = 1.0f; // extra loss while a new pluck lands on a ringing string
    float dampingStep_ = 0.0f;
    float level_ = 0.0f;
    float levelTarget_ = 0.0f;
    float peak_ = 0.0f;
    std::uint32_t seed_ = 1;
};

} // namespace toanjam
