#pragma once

#include <vector>

#include <JuceHeader.h>

#include "theory/Voicings.h"

namespace toanjam
{

// The upright grid chord books use: strings run down, the lowest on the left.
struct FretDiagram
{
    struct Dot
    {
        int stringIndex = 0;
        int fret = 1;
        juce::String text;
        bool strong = false; // the root
    };

    int strings = 6;
    int firstFret = 1;
    int frets = 4;
    std::vector<Dot> dots;
    std::vector<theory::Barre> barres;
    std::vector<bool> open;  // per string, marked o
    std::vector<bool> muted; // per string, marked x
    bool leftHanded = false;
};

struct DiagramColours
{
    juce::Colour ink;
    juce::Colour grid;
    juce::Colour dot;
    juce::Colour dotInk;
    juce::Colour strong;
    juce::Colour strongInk;

    static DiagramColours forPaper();
};

FretDiagram makeDiagram(const theory::Voicing& voicing, const theory::Chord& chord, const std::vector<int>& openPitches);
void drawFretDiagram(juce::Graphics& g, juce::Rectangle<float> area, const FretDiagram& diagram, const DiagramColours& colours);

} // namespace toanjam
