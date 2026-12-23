#pragma once

#include <memory>
#include <vector>

#include "song/SongTypes.h"

// The song as the audio thread plays it: flat, sorted, and never changed once built.
namespace toanjam
{

struct PitchPoint
{
    float offsetSec = 0.0f; // from the start of the note, song time
    float semitones = 0.0f;
};

enum class Attack
{
    pick,
    hammer, // the ringing string is stopped at a new fret, no pick
    carry   // the previous note simply goes on
};

struct NoteEvent
{
    static constexpr int maxCurvePoints = 24;

    double startSec = 0.0;
    float lengthSec = 0.0f; // how long it sounds, song time
    float pitch = 60.0f;    // MIDI key with tuning and capo; the drum key on percussion
    float velocity = 0.8f;
    int stringIndex = 0;
    Attack attack = Attack::pick;
    int harmonic = 1;       // only every n-th partial sounds
    std::uint32_t techniques = 0;
    float repickSec = 0.0f; // tremolo picking, 0 = off
    int firstCurvePoint = 0;
    int curvePointCount = 0;
};

struct TrackEvents
{
    int midiProgram = 27;
    bool percussion = false;
    int stringCount = 6;
    std::vector<NoteEvent> notes; // sorted by start
    std::vector<PitchPoint> curves;
};

struct SongPlan
{
    std::vector<TrackEvents> tracks;
    std::vector<BeatMarker> beats;
    double durationSec = 0.0; // notes and bars, whichever ends later

    // Beats per measure and their length around a moment, extrapolated outside the grid.
    struct BeatGridPoint
    {
        double beatSec = 0.5;
        int beatsPerMeasure = 4;
        double beatInMeasure = 0.0; // fractional
    };
    BeatGridPoint gridAt(double timeSec) const;
};

SongPlan buildSongPlan(const Song& song);

} // namespace toanjam
