#pragma once

#include "scoreview/MeasurePlan.h"

namespace toanjam
{

// Address of one note in the track being engraved.
struct NoteAnchor
{
    int measure = 0;
    int voice = 0;
    int beat = 0;
    int note = 0; // index into Beat::notes
};

struct NoteLink
{
    enum class Kind { tie, slide };
    Kind kind = Kind::tie;
    NoteAnchor from, to;
};

// A run of hammer-ons, pull-offs and legato slides under one curve.
struct SlurRun
{
    NoteAnchor from, to;
};

// H or P over the step between two notes.
struct LegatoLetter
{
    NoteAnchor from, to;
    juce::String letter;
};

// The planned measures of a track plus everything that joins notes across beats.
struct TrackPlan
{
    TrackPlan(const Score& score, const ScoreTrack& track, const LayoutOptions& options);

    const BeatPlan& beat(const NoteAnchor& anchor) const;
    const ScoreNote& note(const NoteAnchor& anchor) const;
    const HeadPlan& head(const NoteAnchor& anchor) const;
    // Column position of a beat in its system.
    float x(const NoteAnchor& anchor) const;
    // Where the sound of a beat ends: the next onset in its voice, or the end of the measure.
    float endX(const MeasurePlan& measure, const BeatPlan& beat) const;
    Ink inkFor(const MeasurePlan& measure, int voice, Ink normal = Ink::note) const;
    float tabHeight() const { return static_cast<float>(strings - 1) * ScoreLayout::kTabSpacing; }
    float stringY(int stringIndex) const
    {
        return static_cast<float>(strings - 1 - stringIndex) * ScoreLayout::kTabSpacing;
    }

    const Score& score;
    const ScoreTrack& track;
    LayoutOptions options;
    bool staff = true;
    bool tab = true;
    int strings = 6;
    std::vector<MeasurePlan> measures;
    std::vector<NoteLink> links;
    std::vector<SlurRun> slurs;
    std::vector<LegatoLetter> letters;

private:
    void joinNotes(int voice);
};

// The measures drawn on one line, already spaced.
struct SystemSpan
{
    const TrackPlan& plan;
    int first = 0;
    int last = 0;
    float contentLeft = 0.0f; // after the clef and signatures
    float right = 0.0f;       // last bar line
    float linesRight = 0.0f;  // staff lines run on past it under a courtesy signature
};

} // namespace toanjam
