#pragma once

#include "score/Score.h"
#include "scoreview/StaffCanvas.h"

namespace toanjam
{

juce::String bendAmount(float semitones); // "full", quarter tones as fractions

// The bend arrows of one note, from its fret number up over the staff and back.
struct BendDrawing
{
    float left = 0.0f;  // just right of the number
    float right = 0.0f; // where the sound ends
    float noteY = 0.0f;
    float peakY = 0.0f; // height of the lowest arrow tip above the staff
    bool labels = true; // off for the lower notes of a double stop bent together
    bool held = false;  // carries on a bend from the note it is tied to
};
void drawBend(const std::vector<CurvePoint>& curve, const BendDrawing& drawing, Ink ink, StaffCanvas& out);

// Whammy bar movement as a line graph; returns its height. Null canvas only measures.
float drawTremoloBar(const std::vector<CurvePoint>& curve, float left, float right, float bottom, Ink ink,
                     StaffCanvas* out);

} // namespace toanjam
