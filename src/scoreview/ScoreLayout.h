#pragma once

#include <optional>
#include <variant>
#include <vector>

#include <JuceHeader.h>

#include "score/Score.h"

// The engraved page. Every length is in staff spaces (the gap between two notation lines),
// y pointing down, so one layout serves any zoom, the screen and the printer.
namespace toanjam
{

enum class Ink : std::uint8_t
{
    note, dimmed, staffLine, tabLine, barLine, fret, measureNumber, annotation, chord, label, error
};

// What an item means. Painting ignores it; layout checks and hit-testing rely on it.
enum class Role : std::uint8_t
{
    staffLine, tabLine, barLine, clef, keySignature, timeSignature, head, accidental, dot, stem, flag, beam,
    ledger, rest, tie, slur, tuplet, articulation, fret, slide, bend, technique, dynamics, stroke,
    measureNumber, tempo, label, chordName, text, ending, repeat
};

struct TextStyle
{
    float size = 1.5f; // em, in staff spaces
    bool bold = false;
    bool italic = false;
};

struct DrawItem
{
    struct Box {};
    struct Glyph
    {
        char32_t code = 0;
        float scale = 1.0f;
    };
    struct Text
    {
        juce::String text;
        TextStyle style;
    };

    std::variant<Box, Glyph, Text, juce::Path> shape; // Box fills the bounds
    juce::Point<float> at;                            // glyph origin or left end of the text baseline
    juce::Rectangle<float> bounds;
    Ink ink = Ink::note;
    Role role = Role::head;
};

struct LayoutOptions
{
    bool notation = true;
    bool tablature = true;
    bool rhythm = true;         // stems under the tab while notation is hidden
    bool drumTab = false;       // drum tracks show only the staff unless this is set
    bool markIrregular = false; // measures whose beats do not add up turn red
    bool numbersAndLabels = true; // measure numbers and section labels
    int firstMeasure = 0;         // of the piece, when the score is only an excerpt of it
    int activeVoice = -1;       // the other voice is dimmed; -1 = neither
    float width = 0.0f;         // of a system; 0 = everything on one endless system
};

struct BeatSlot
{
    struct Head
    {
        int stringIndex = 0;
        float y = 0.0f; // in the system
    };

    int tick = 0;
    float x = 0.0f;                 // centre of the note or fret number
    float left = 0.0f, right = 0.0f; // the cell that belongs to the beat
    std::vector<Head> heads;
};

struct ColumnSlot
{
    int tick = 0;
    float left = 0.0f, right = 0.0f;
};

struct MeasureSlot
{
    int index = 0;
    float x = 0.0f, width = 0.0f;
    int ticks = 0;          // of the longest voice, or the time signature if that is longer
    bool irregular = false; // too short or too long; only with LayoutOptions::markIrregular
    // The last slot of each voice is the empty place where typing appends a beat.
    std::vector<BeatSlot> voices[2];
    std::vector<ColumnSlot> columns; // every onset of both voices, in time order
};

struct SystemLayout
{
    float y = 0.0f;      // top of the system on the page
    float height = 0.0f;
    float width = 0.0f;
    float staffY = 0.0f; // top notation line, from the top of the system
    float tabY = 0.0f;   // top tab line
    std::vector<MeasureSlot> measures;
    std::vector<DrawItem> items; // positions are relative to the system
};

struct ScoreHit
{
    int measure = 0;
    int voice = 0;
    int beat = 0;                   // may be one past the last beat
    std::optional<int> stringIndex; // set when the point is on the tab or close to a note head
};

struct ScoreLayout
{
    static constexpr float kTabSpacing = 1.5f; // staff spaces between two strings

    LayoutOptions options;
    std::vector<SystemLayout> systems;
    float width = 0.0f;
    float height = 0.0f;
    int strings = 6;
    bool hasStaff = true;
    bool hasTab = true;

    int systemOfMeasure(int measure) const; // -1 if there is none
    const MeasureSlot* measureSlot(int measure) const;
    std::optional<ScoreHit> hitTest(juce::Point<float> point, int voice) const;

    // Page areas: the full height of the system and as wide as the beat or onset.
    juce::Rectangle<float> beatArea(int measure, int voice, int beat) const;
    juce::Rectangle<float> columnArea(ScorePosition position) const;
    juce::Rectangle<float> measureArea(int measure) const;
    juce::Rectangle<float> tickArea(int measure, int fromTick, int toTick) const;
    float tickX(ScorePosition position) const; // between onsets, in proportion to time
    // Where the fret number of a string sits, or would sit, in a beat.
    juce::Rectangle<float> stringArea(int measure, int voice, int beat, int stringIndex) const;
};

ScoreLayout layoutScore(const Score& score, std::size_t trackIndex, const LayoutOptions& options);

} // namespace toanjam
