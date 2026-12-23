#pragma once

#include "highway/HighwayScene.h"
#include "highway/SceneLayout.h"
#include "highway/StringColours.h"

// The parts HighwayScene is made of, one source file each.
namespace toanjam::highway
{

struct SceneContext
{
    const PreparedSong& song;
    const PreparedTrack& track;
    const HighwaySettings& settings;
    const FrameState& frame;
    const SceneLayout& layout;
    const Camera& camera;

    double now() const { return frame.playheadSec; }
    double horizonSec() const { return now() + layout.secondsAhead(SceneLayout::kLength); }
    float zAt(double timeSec) const { return layout.timeZ(timeSec - now()); }
    Ink noteInk(const PreparedNote& note) const { return stringInk(note.slot, settings.colourBlindPalette); }
    float noteY(const PreparedNote& note) const { return layout.stringY(note.stringIndex); }
    // Sideways and upwards shift of a string bent by this many semitones.
    Vec3 bendShift(float semitones) const;
    // Outer edges of a hand position, left to right.
    std::pair<float, float> laneEdges(int fret, int width) const;
    // Where a note is while it sounds, or waits to: middle of the hand for an open string.
    Vec3 soundingPoint(const PreparedNote& note, double timeSec) const;
};

constexpr double kPassSec = 0.12; // a block fades out over this time once played

void drawFloor(const SceneContext& context, FlatPainter& floor);
void drawRails(const SceneContext& context, FlatPainter& world); // measure numbers, sections
void drawGhostNotes(const SceneContext& context, const PreparedTrack& ghost, Mesh<SolidVertex>& solids);
void drawNotes(const SceneContext& context, Mesh<SolidVertex>& solids, FlatPainter& world);
void drawFretboard(const SceneContext& context, Mesh<SolidVertex>& solids, FlatPainter& world);
void drawHits(const SceneContext& context, FlatPainter& world);
void drawOverlay(const SceneContext& context, FlatPainter& overlay);

} // namespace toanjam::highway
