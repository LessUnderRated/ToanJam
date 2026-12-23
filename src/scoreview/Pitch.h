#pragma once

#include <JuceHeader.h>

#include "score/Score.h"

namespace toanjam
{

// A written pitch: diatonic step (7 per octave, C-1 = 0) plus sharps or flats.
struct SpelledPitch
{
    int step = 0;
    int alter = 0;

    int letter() const { return step % 7; } // 0 = C
};

// Fretted instruments are written an octave above where they sound.
int writtenPitch(const ScoreTrack& track, const ScoreNote& note);
// `lean` tips the choice towards sharps (positive) or flats, see chordLean().
SpelledPitch spellPitch(int midi, int keySignature, int lean = 0);
// The lean that spells a chord in thirds: F sharp with A sharp rather than with B flat.
int chordLean(const std::vector<int>& midi, int keySignature);
int keyAlteration(int letter, int keySignature);
juce::String pitchName(int midi); // sharps, middle C = C4
juce::String tuningText(const ScoreTrack& track); // "E A D G B E, capo 2"

int bottomLineStep(Clef clef);

// How a General MIDI drum key is written on the percussion staff.
struct DrumSymbol
{
    enum class Head { normal, cross, circledCross, triangle, diamond };
    int staffStep = 0; // steps above the bottom line
    Head head = Head::normal;
    bool open = false; // small circle above, for an open hi-hat
};
DrumSymbol drumSymbol(int drumKey);
juce::String drumName(int drumKey);

} // namespace toanjam
