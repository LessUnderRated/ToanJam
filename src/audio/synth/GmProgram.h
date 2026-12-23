#pragma once

#include <cstdint>

namespace toanjam
{

constexpr int kMaxStrings = 16; // MIDI imports can spread chords over more than 8

// How a plucked string is built and struck.
struct StringPatch
{
    float pluckPosition;   // fraction of the string, from the bridge
    float pluckSoftnessMs; // how rounded the plectrum or finger leaves the corner
    float scrape;          // plectrum noise
    float pickupPosition;  // fraction from the bridge, 0 = no magnetic pickup
    float sustainSec;      // time for the fundamental to fall 60 dB at A2
    float brightSustainSec; // the same at 4 kHz
    float stiffness;       // inharmonicity of the lowest string
};

// Everything after the strings: body, amplifier and cabinet.
struct AmpPatch
{
    enum class Cabinet { none, body, guitar, bass };
    Cabinet cabinet;
    float drive;     // gain into the clipping stage, 0 = linear
    float highCutHz;
    float level;
};

// Oscillators, noise and one filter for everything that is not a string.
struct TonePatch
{
    enum class Wave { saw, pulse };
    static constexpr int maxPartials = 6;
    struct Partial { float ratio, level, decaySec; }; // decay 0 = sustains

    float attackSec, decaySec, sustain, releaseSec;
    Wave wave;
    float waveLevel;
    float pulseWidth;
    int unison;          // detuned copies, 1-3
    float detuneCents;
    float cutoffHz;      // at A3, tracks the key by half; 0 = no filter
    float cutoffEnvelope; // octaves the envelope opens it
    float noiseLevel;
    float vibratoCents;
    float level;
    Partial partials[maxPartials];
};

struct Instrument
{
    enum class Kind { string, tone };
    Kind kind;
    StringPatch string;
    AmpPatch amp;
    TonePatch tone;
    float reverb;
};

const Instrument& instrumentFor(int midiProgram);

// Plucked instruments ring on after the finger moves; the others stop when told to.
bool isPluckedProgram(int midiProgram);

} // namespace toanjam
