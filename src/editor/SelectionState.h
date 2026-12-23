#pragma once

#include "editor/ScoreEdits.h"

namespace toanjam
{

// What the selected beats and notes have in common, for the palette and the menus. Optional
// values are empty when the selection mixes several.
struct SelectionState
{
    int beats = 0;
    int notes = 0;

    std::optional<int> denominator;
    std::optional<int> dots;
    std::optional<int> tupletNotes; // 1 = no tuplet
    std::optional<int> dynamic;     // level, 0 = ppp
    std::optional<Stroke> stroke;
    std::string text;               // of the first beat
    std::string chord;

    std::uint32_t techniques = 0; // on every selected note
    bool tied = false;            // the rest also hold for every note
    bool bend = false;
    bool tremoloBar = false;
    bool grace = false;
    bool trill = false;
    std::optional<HarmonicType> harmonic;
    std::optional<SlideType> slide;
    std::optional<int> tremoloPicking;

    bool has(Technique technique) const { return hasTechnique(techniques, technique); }
};

SelectionState describeSelection(const Score& score, const edits::NoteTarget& target);

} // namespace toanjam
