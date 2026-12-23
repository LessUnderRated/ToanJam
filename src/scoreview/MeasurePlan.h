#pragma once

#include "scoreview/Rhythm.h"
#include "scoreview/ScoreLayout.h"

// First stage of the layout: everything about a measure that does not depend on how wide it
// will be. Offsets are relative to a beat's column, where an undisplaced note head starts.
namespace toanjam
{

constexpr float kBendStagger = 1.3f; // between the arrows of strings bent by different amounts

struct HeadPlan
{
    int note = 0;      // index into Beat::notes
    int staffStep = 0; // above the bottom line
    char32_t glyph = 0;
    float dx = 0.0f;   // heads a second apart sit on either side of the stem
    char32_t accidental = 0;
    float accidentalDx = 0.0f;
    char32_t graceAccidental = 0;
    float graceAccidentalDx = 0.0f; // from BeatPlan::graceDx
    int graceStep = 0;
    bool openMark = false;

    float y() const { return 4.0f - static_cast<float>(staffStep) * 0.5f; }
};

struct FretLabel
{
    juce::String text;
    float width = 0.0f;
    juce::String trill = {}; // the other fret, written smaller behind the first
    float trillWidth = 0.0f;
};

struct BeatPlan
{
    const Beat* beat = nullptr;
    int voice = 0;
    int index = 0;
    BeatSpan span;
    int lean = 0;                   // towards sharps or flats, see chordLean()
    std::vector<HeadPlan> heads;   // low to high
    std::vector<FretLabel> frets;   // one per Beat::notes entry
    float headWidth = 1.18f;
    float dx = 0.0f;                // whole beat moved clear of the other voice
    float dotsDx = 0.0f;
    float graceDx = 0.0f;           // left edge of the grace notes, accidentals included
    float graceHeadDx = 0.0f;       // their heads
    bool stemUp = true;
    int beam = -1;                  // index into MeasurePlan::beams
    bool hidden = false;            // a rest the other voice already shows
    std::size_t column = 0;

    float centre() const { return dx + headWidth * 0.5f; }
    bool hasGrace() const;
};

struct Column
{
    int tick = 0;
    float left = 0.0f;   // ink on either side of the column
    float right = 0.0f;
    float minimum = 0.0f; // distance to the next column (or the bar line) below which ink collides
    float ideal = 0.0f;
    float x = 0.0f;      // in the system, once spaced
};

struct MeasurePlan
{
    const MeasureHeader* header = nullptr;
    const TrackMeasure* content = nullptr;
    int index = 0;
    std::vector<BeatPlan> beats; // first voice, then second
    int voiceStart[2] {};
    std::vector<Column> columns; // never empty
    std::vector<BeatGroup> beams; // indices into beats
    std::vector<TupletGroup> tuplets;
    bool polyphonic = false;
    bool irregular = false; // some voice is too short or too long
    int endTick = 0;

    // Set by the spacing stage.
    float x = 0.0f, contentX = 0.0f, endX = 0.0f;

    float xOf(const BeatPlan& beat) const { return columns[beat.column].x + beat.dx; }
    const BeatPlan* find(int voice, int beat) const;
    int beatCount(int voice) const;
    int fifths() const { return header->keySignature; }
};

MeasurePlan planMeasure(const Score& score, const ScoreTrack& track, int index, const LayoutOptions& options,
                        bool staff, bool tab);

} // namespace toanjam
