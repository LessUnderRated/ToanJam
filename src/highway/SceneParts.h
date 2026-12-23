#pragma once

#include <vector>

#include "highway/HighwayScene.h"
#include "highway/SceneLayout.h"
#include "highway/StringColours.h"

// The parts HighwayScene is made of, one source file each.
namespace toanjam::highway
{

constexpr double kGlideSec = 0.22; // for the lit frets to move over to a new hand position
constexpr Vec3 kRight { 1.0f, 0.0f, 0.0f };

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
    // Time left for the player, which is longer than song time when playing slowly.
    float secondsUntil(double timeSec) const
    {
        return static_cast<float>((timeSec - now()) / std::max(0.1, frame.playbackRate));
    }
    bool softGlow() const { return settings.glow == HighwayGlow::soft; }

    const Onset& onsetOf(const PreparedNote& note) const { return track.onsets[static_cast<std::size_t>(note.onset)]; }
    const PreparedNote& noteOf(const Onset& onset, int index) const
    {
        return track.notes[static_cast<std::size_t>(onset.firstNote + index)];
    }
    std::vector<Onset>::const_iterator nextOnset() const; // the first one still to come
    Ink noteInk(const PreparedNote& note) const { return stringInk(note.slot, settings.colourBlindPalette); }
    float noteY(const PreparedNote& note) const { return layout.stringY(note.stringIndex); }

    // Outer edges of a hand position, left to right.
    std::pair<float, float> laneEdges(int fret, int width) const;
    // The same for wherever the hand is at this time; it glides over to a new position just
    // in time for the first note there.
    std::pair<float, float> laneAt(double timeSec) const;
    // Outer edges of a chord: the hand, and any note that reaches past it.
    std::pair<float, float> chordEdges(const Onset& onset) const;
    // Height a string gains when it is bent by one semitone: thin strings are pushed towards
    // the thick ones, thick ones pulled the other way.
    float pushPerSemitone(int stringIndex) const;
    // Where a note is while it sounds, or waits to: middle of the hand for an open string.
    Vec3 soundingPoint(const PreparedNote& note, double timeSec) const;
    // The same on its way there, as far off as it still is.
    Vec3 comingPoint(const PreparedNote& note, double timeSec) const;
    float topAt(float z) const { return layout.topY() * layout.climbAt(z); }
};

// A chord that only repeats a shape, or is struck dead, comes as a low bar without tiles.
inline bool isBar(const Onset& onset) { return onset.chord && (onset.repeat || onset.muted); }

// Far things are a little quieter.
inline float nearness(double secondsAhead)
{
    return 1.0f - 0.15f * smoothstep(1.5f, 4.0f, static_cast<float>(secondsAhead));
}

// Rectangle in the picture. 1 is half the height of the picture in both directions.
struct ScreenBox
{
    float left, bottom, right, top;

    // Distance between two boxes, 0 when they touch.
    float gapTo(const ScreenBox& other) const;
};

ScreenBox screenBoxOf(const SceneContext& context, std::initializer_list<Vec3> points);
// A line of text from its origin, as FlatPainter::text places it.
ScreenBox screenBoxOf(const SceneContext& context, Vec3 origin, Vec3 up, float width, float height, Align align);

// A coming note: a solid block whose front meets the string as it is played. From afar it is a
// thin dash. It opens a set time before it is played and keeps growing until it is close.
struct Tile
{
    static constexpr float kLean = 0.10f;
    static constexpr float kOpeningSec = 0.6f;

    const PreparedNote* note = nullptr;
    Vec3 centre;
    float halfWidth = 0.0f;
    float halfHeight = 0.0f;
    float halfDepth = 0.0f;
    float open = 1.0f; // 0 = dash, 1 = full tile
    bool bar = false;  // an open string: a thin bar across the hand, without a number
    ScreenBox screen {};

    static Vec3 up() { return { 0.0f, std::cos(kLean), std::sin(kLean) }; }
    static Vec3 front() { return { 0.0f, std::sin(kLean), -std::cos(kLean) }; }
};

// Everything to come within sight, the next one first.
std::vector<Tile> collectTiles(const SceneContext& context);

// Symbols for how a string is sounded, left of the number, and how the note is shaped, right of it.
juce::String attackText(const PreparedNote& note);
juce::String shapeText(const PreparedNote& note);

// What is written on a tile. A tile that a nearer one reaches into keeps its number to
// itself until it is clear.
struct TileText
{
    const Tile* tile = nullptr;
    juce::String text;
    bool symbol = false; // a technique next to the number
    Vec3 origin;
    float height = 0.0f;
    ScreenBox screen {};
    float alpha = 1.0f;
};

std::vector<TileText> placeNumbers(const SceneContext& context, const std::vector<Tile>& tiles, TextAtlas& atlas);

void drawFloor(const SceneContext& context, FlatPainter& board);
void drawRails(const SceneContext& context, FlatPainter& board); // measure numbers, section names
void drawGhostNotes(const SceneContext& context, const PreparedTrack& ghost, FlatPainter& board);
void drawChords(const SceneContext& context, FlatPainter& board); // frames, bars, and strips to hold
void drawFootprints(const SceneContext& context, const std::vector<Tile>& tiles, FlatPainter& board); // where tiles stand
void drawTrails(const SceneContext& context, FlatPainter& board);
void drawFretboard(const SceneContext& context, FlatPainter& board); // and what glows around its strings
void drawStrings(const SceneContext& context, FlatPainter& strings);
void drawHits(const SceneContext& context, FlatPainter& board);
// Chord names, bends and the like. They give way to tiles.
void drawSigns(const SceneContext& context, const std::vector<Tile>& tiles, TextAtlas& atlas, FlatPainter& board);

void drawTiles(const SceneContext& context, const std::vector<Tile>& tiles, Mesh<SolidVertex>& solids);
void drawNumbers(const SceneContext& context, const std::vector<TileText>& texts, FlatPainter& numbers);

// The fixed row of fret numbers under the strings. The frets of the next event light up.
void drawFretRow(const SceneContext& context, FlatPainter& numbers);
float fretRowTop(const SceneContext& context); // in the picture

void drawOverlay(const SceneContext& context, FlatPainter& overlay);

} // namespace toanjam::highway
