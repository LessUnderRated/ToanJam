#pragma once

#include <string>
#include <vector>

#include "score/Score.h"

// A track the way songbooks print it: riffs and solos as tablature, strummed parts as chord
// names with the strokes under them.
namespace toanjam
{

enum class SheetMode { automatic, tab, chords };

struct SheetChord
{
    std::string name;
    std::vector<int> frets; // per string, low to high; -1 = not played
    std::vector<int> fingers;
};

struct SheetStrum
{
    int tick = 0; // from the start of the measure
    int chord = -1; // index into PlaySheet::chords
    bool up = false;
    bool dead = false;
    bool palmMuted = false;
    bool accented = false;
};

struct SheetBar
{
    int measure = 0;
    std::vector<SheetStrum> strums; // none = rest, or a chord that rings on
    bool ringsOn = false;           // starts with the chord of the bar before still held

    bool samePattern(const SheetBar& other) const;
};

struct SheetPart
{
    bool strummed = false; // else tablature
    int first = 0;         // measures, inclusive
    int last = 0;
    std::string label;     // of a strummed part; tablature carries its own
    std::vector<SheetBar> bars;   // only when strummed
    std::vector<int> chords;      // the shapes to know, in the order they come up
};

struct PlaySheet
{
    std::vector<SheetChord> chords;
    std::vector<SheetPart> parts; // every measure is in exactly one
};

PlaySheet makePlaySheet(const Score& score, std::size_t track, SheetMode mode = SheetMode::automatic);

} // namespace toanjam
