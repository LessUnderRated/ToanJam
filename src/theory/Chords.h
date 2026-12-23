#pragma once

#include <optional>
#include <string>
#include <vector>

#include "theory/Notes.h"

namespace toanjam::theory
{

struct ChordType
{
    std::string symbol; // written after the root: "", "m7", "sus4"
    std::string name;   // "Minor seventh"
    std::vector<Interval> intervals;

    // Players drop the perfect fifth from four-note chords, and the inner extensions
    // from elevenths and thirteenths, without the chord losing its name.
    bool canOmit(Interval interval) const;
};

const std::vector<ChordType>& chordLibrary(); // simplest first
int chordIndex(const std::string& symbol);    // -1 when unknown

struct Chord
{
    Chord(int rootPitchClass, const ChordType& type, std::optional<int> bassPitchClass = {});
    Chord(NoteName root, const ChordType& type, std::optional<int> bassPitchClass = {});

    std::string name() const; // "C#m7", "D/F#"
    std::optional<Interval> intervalOf(int pitchClass) const;
    NoteName spell(int pitchClass) const; // chord tones by formula, others by key

    NoteName root;
    const ChordType* type = nullptr;
    std::optional<int> bass; // only when it is not the root
};

// Names for the sounding pitches, most likely first. Empty for a single note or a cluster
// no chord in the library explains. Roots are spelled for the key signature.
std::vector<Chord> detectChords(const std::vector<int>& midiPitches, int keySignature = 0);

} // namespace toanjam::theory
