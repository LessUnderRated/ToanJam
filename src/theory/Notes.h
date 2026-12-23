#pragma once

#include <string>
#include <string_view>
#include <vector>

// Pitch naming. Pitches are MIDI numbers, pitch classes run 0 (C) to 11 (B).
namespace toanjam::theory
{

int pitchClassOf(int midi);

// A distance above a root. The degree picks the letter, so b3 and #2 stay apart.
struct Interval
{
    int degree = 1; // 1 = unison, 9 = ninth, up to 13
    int semitones = 0;

    std::string name() const; // "1", "b3", "#11"
    bool operator==(const Interval&) const = default;
};

std::vector<Interval> parseFormula(std::string_view formula); // "1 b3 5 b7"

struct NoteName
{
    int letter = 0;     // 0 = C, 6 = B
    int accidental = 0; // sharps positive

    int pitchClass() const;
    std::string text() const; // "F#", "Bb"
    bool operator==(const NoteName&) const = default;
};

NoteName operator+(NoteName root, Interval interval);

// Spelling in a key signature (sharps positive, flats negative). Notes outside the
// key get the accidental a player would expect there: G# in A minor, Eb in F.
NoteName spellInKey(int pitchClass, int keySignature);

// The root spelling that keeps a formula free of awkward accidentals: Eb major, not D#.
NoteName spellRoot(int pitchClass, const std::vector<Interval>& formula);

// "E2" for MIDI 40 when middle C is C4. Follows the letter, so B#3 is middle C.
std::string pitchName(int midi, NoteName spelling, int middleCOctave = 4);
std::string pitchName(int midi, int keySignature = 0, int middleCOctave = 4);

// Short names for General MIDI percussion keys; empty when the key has none.
constexpr int kFirstDrumKey = 35;
constexpr int kLastDrumKey = 81;
std::string drumName(int key);

} // namespace toanjam::theory
