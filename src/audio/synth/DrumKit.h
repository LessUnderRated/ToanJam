#pragma once

#include <array>
#include <cstdint>

#include "audio/Biquad.h"

namespace toanjam
{

// How one piece of the General MIDI kit is made: up to two falling sine modes for the
// skin or bar, filtered noise for wires and shells, and clashing squares for metal.
struct DrumPatch
{
    int key;
    float hz;          // where the pitch settles
    float bendOctaves; // how far above it starts
    float bendSec;
    float toneSec;     // times to fall 60 dB
    float toneLevel;
    float secondRatio;
    float secondLevel;
    float noiseLevel;
    float noiseSec;
    float noiseHz;
    float noiseQ;      // 0 = high-pass
    float metalLevel;
    float metalSec;
    float metalHz;
    float click;
    float pan;
    float level;
    int chokeGroup; // a hit silences ringing pieces of the same group
};

const DrumPatch& drumPatchFor(int key);

class DrumVoice
{
public:
    void prepare(double sampleRate, std::uint32_t seed);
    void start(const DrumPatch& patch, float velocity);
    void choke() { choked_ = true; }
    void silence() { active_ = false; }
    bool isActive() const { return active_; }
    int chokeGroup() const { return patch_ != nullptr ? patch_->chokeGroup : 0; }
    float level() const { return tone_ + noise_ + metal_; }

    void render(float* left, float* right, int numSamples);

private:
    float white() { return static_cast<float>(static_cast<std::int32_t>(seed_ = seed_ * 196314165u + 907633515u)) * 4.6566129e-10f; }

    double sampleRate_ = 48000.0;
    const DrumPatch* patch_ = nullptr;
    bool active_ = false;
    bool choked_ = false;
    float phase_ = 0.0f;
    float secondPhase_ = 0.0f;
    float bend_ = 0.0f;
    float tone_ = 0.0f;
    float noise_ = 0.0f;
    float metal_ = 0.0f;
    float click_ = 0.0f;
    float gain_ = 0.0f;
    std::array<float, 6> metalPhases_ {};
    Biquad noiseFilter_;
    Biquad metalFilter_;
    std::uint32_t seed_ = 1;
};

} // namespace toanjam
