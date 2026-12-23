#pragma once

#include <vector>

#include "highway/HighwayScene.h"
#include "highway/SceneLayout.h"
#include "highway/StringColours.h"

// The parts HighwayScene is made of, one source file each.
namespace toanjam::highway
{

constexpr double kGlideSec = 0.22; // for the lit frets to move over to a new hand position
constexpr double kPassSec = 0.10;  // for a note to fade once it has stopped

// Size and place of a note's block or frame.
struct NoteBox
{
    Vec3 centre;
    float halfWidth = 0.0f;
    float halfHeight = 0.0f;
    float halfDepth = 0.0f;
};

struct SceneContext
{
    const PreparedSong& song;
    const PreparedTrack& track;
    const HighwaySettings& settings;
    const LookStyle& style;
    const FrameState& frame;
    const SceneLayout& layout;
    const Camera& camera;

    double now() const { return frame.playheadSec; }
    double horizonSec() const { return now() + layout.secondsAhead(SceneLayout::kLength); }
    float zAt(double timeSec) const { return layout.timeZ(timeSec - now()); }

    const Onset& onsetOf(const PreparedNote& note) const { return track.onsets[static_cast<std::size_t>(note.onset)]; }
    const PreparedNote& noteOf(const Onset& onset, int index) const
    {
        return track.notes[static_cast<std::size_t>(onset.firstNote + index)];
    }
    Ink noteInk(const PreparedNote& note) const { return stringInk(note.slot, settings.colourBlindPalette); }
    float noteY(const PreparedNote& note) const { return layout.stringY(note.stringIndex); }

    // Outer edges of a hand position, left to right.
    std::pair<float, float> laneEdges(int fret, int width) const;
    // The same for wherever the hand is at this time; it glides over to a new position just
    // in time for the first note there.
    std::pair<float, float> laneAt(double timeSec) const;
    // Height a string gains when it is bent by one semitone: thin strings are pushed towards
    // the thick ones, thick ones pulled the other way.
    float pushPerSemitone(int stringIndex) const;
    // Where a note is while it sounds, or waits to: middle of the hand for an open string.
    Vec3 soundingPoint(const PreparedNote& note, double timeSec) const;
    // Coming notes sit at their time, sounding ones stay on the string.
    NoteBox boxOf(const PreparedNote& note) const;
    // Chords stop glowing early, so that they do not hide what comes next.
    double glowEndSec(const PreparedNote& note) const;
    // Opacity of a note: quieter while far off, gone soon after it was played.
    float presence(const PreparedNote& note) const;
};

// Chords that only repeat a shape or are struck dead are drawn as a low bar without notes.
inline bool isBar(const Onset& onset) { return onset.chord && (onset.repeat || onset.muted); }

// Outer edges of a chord's frame: the hand, and any note that reaches past it.
std::pair<float, float> chordEdges(const SceneContext& context, const Onset& onset);

// How things fade with the time until they are played.
inline float nearness(double secondsAhead)
{
    return 1.0f - 0.7f * smoothstep(0.7f, 2.9f, static_cast<float>(secondsAhead));
}

void drawFloor(const SceneContext& context, FlatPainter& floor);
void drawRails(const SceneContext& context, FlatPainter& world); // measure numbers, section names
void drawGhostNotes(const SceneContext& context, const PreparedTrack& ghost, Mesh<SolidVertex>& solids);
void drawNotes(const SceneContext& context, Mesh<SolidVertex>& solids, FlatPainter& world);
void drawFretboard(const SceneContext& context, Mesh<SolidVertex>& solids, FlatPainter& world);
void drawHits(const SceneContext& context, FlatPainter& world);
void drawOverlay(const SceneContext& context, FlatPainter& overlay);

// Rectangle in the picture. 1 is half the height of the picture in both directions.
struct ScreenBox
{
    float left, bottom, right, top;

    // Distance between two boxes, 0 when they touch.
    float gapTo(const ScreenBox& other) const;
};

// Text that belongs to a note. Nearest first, whatever would touch something nearer is hidden.
struct Label
{
    enum class Kind { fret, mark, name };

    Kind kind = Kind::mark;
    double timeSec = 0.0;
    juce::String text;
    Vec3 origin; // on the baseline
    Vec3 up;
    float height = 0.0f;
    Align align = Align::centre;
    Ink ink;
    float alpha = 1.0f;
    ScreenBox box {};
};

std::vector<Label> placeLabels(const SceneContext& context, TextAtlas& atlas);
ScreenBox screenBoxOf(const SceneContext& context, const NoteBox& note);
void drawLabels(const std::vector<Label>& labels, FlatPainter& painter);

// The fixed row of fret numbers under the strings. The frets of the next event light up.
void drawFretRow(const SceneContext& context, FlatPainter& painter);
float fretRowTop(const SceneContext& context); // in the picture; nothing else may reach below it

} // namespace toanjam::highway
