#pragma once

#include "app/Theme.h"
#include "scoreview/ScoreLayout.h"

namespace toanjam
{

struct ScoreColours
{
    juce::Colour paper, note, dimmed, staffLine, tabLine, barLine, fret, measureNumber, annotation, chord, label, error;

    static ScoreColours forTheme(const Palette& palette);
    static ScoreColours print(); // black on white
    juce::Colour of(Ink ink) const;
};

// Draws the items of a system that touch the clip. `origin` is where the system's top left
// goes and `scale` the pixels per staff space. Horizontal and vertical lines snap to whole
// device pixels, which `deviceScale` relates to the units of the Graphics.
void paintSystem(juce::Graphics& g, const SystemLayout& system, juce::Point<float> origin, float scale,
                 const ScoreColours& colours, float deviceScale = 1.0f);

} // namespace toanjam
