#pragma once

#include <array>
#include <cmath>

#include "audio/SongPlan.h"

namespace toanjam
{

// What the left hand does to one note over its life: bends and slides, vibrato.
// Holds a copy of the note's data so a sounding voice outlives the plan it came from.
class PitchCurve
{
public:
    void start(const NoteEvent& note, const PitchPoint* curve, float vibratoCents);
    void advance(double songSec, double realSec);

    double songAge() const { return songAge_; }
    float pitch() const; // MIDI key, fractional

private:
    std::array<PitchPoint, NoteEvent::maxCurvePoints> points_ {};
    int count_ = 0;
    int segment_ = 0;
    float base_ = 60.0f;
    float vibratoSemitones_ = 0.0f;
    float vibratoDelaySec_ = 0.0f;
    double songAge_ = 0.0;
    double realAge_ = 0.0;
};

inline float midiToHz(float key) { return 440.0f * std::exp2((key - 69.0f) / 12.0f); }

} // namespace toanjam
