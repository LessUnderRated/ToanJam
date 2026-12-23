#include "editor/SelectionState.h"

#include "scoreview/Dynamics.h"

namespace toanjam
{

namespace
{
// Keeps the value while every item agrees on it.
template <typename Value>
void agree(std::optional<Value>& common, Value value, bool first)
{
    if (first)
        common = value;
    else if (common != value)
        common.reset();
}
} // namespace

SelectionState describeSelection(const Score& score, const edits::NoteTarget& target)
{
    SelectionState state;
    edits::eachBeat(score, target.beats, [&](const Beat& beat, edits::BeatAddress)
    {
        const auto firstBeat = state.beats++ == 0;
        agree(state.denominator, beat.duration.denominator, firstBeat);
        agree(state.dots, beat.duration.dots, firstBeat);
        agree(state.tupletNotes, beat.duration.tupletSpace == beat.duration.tupletNotes ? 1 : beat.duration.tupletNotes, firstBeat);
        agree(state.dynamic, dynamicLevel(beat.velocity), firstBeat);
        agree(state.stroke, beat.stroke, firstBeat);
        if (firstBeat)
        {
            state.text = beat.text;
            state.chord = beat.chord ? beat.chord->name : std::string();
        }

        for (const auto& note : beat.notes)
        {
            if (target.stringIndex != edits::NoteTarget::kAllStrings && note.stringIndex != target.stringIndex)
                continue;
            const auto first = state.notes++ == 0;
            const auto every = [first](bool& all, bool value) { all = (first || all) && value; };
            state.techniques = first ? note.techniques : state.techniques & note.techniques;
            every(state.tied, note.tied);
            every(state.bend, !note.bend.empty());
            every(state.tremoloBar, !note.tremoloBar.empty());
            every(state.grace, note.grace.has_value());
            every(state.trill, note.trillFret >= 0);
            agree(state.harmonic, note.harmonic, first);
            agree(state.slide, note.slide, first);
            agree(state.tremoloPicking, note.tremoloPickingDenominator, first);
        }
    });
    return state;
}

} // namespace toanjam
