#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "song/SongTypes.h"

// Notation model: measures, beats and rhythmic values. This is what the viewer and
// editor draw and what file importers produce. Playback and the highway use the
// flat, timed Song that compileScore() derives from it.
namespace toanjam
{

constexpr int kTicksPerQuarter = 960;

struct Duration
{
    int denominator = 4; // 1, 2, 4, 8, 16, 32, 64
    int dots = 0;        // 0-2
    int tupletNotes = 1; // tupletNotes in the time of tupletSpace, e.g. 3 : 2
    int tupletSpace = 1;

    int ticks() const;
    bool operator==(const Duration&) const = default;
};

enum class Clef { treble, bass, alto, tenor, percussion };
enum class TripletFeel { none, eighth, sixteenth };
enum class Stroke { none, down, up, pickDown, pickUp }; // down/up = brushed arpeggio
enum class HarmonicType { none, natural, artificial, tapped, pinch, semi };
enum class SlideType { none, shift, legato, intoFromBelow, intoFromAbove, outDown, outUp };

struct CurvePoint
{
    float position = 0.0f; // 0-1 along the note
    float semitones = 0.0f;

    bool operator==(const CurvePoint&) const = default;
};

struct GraceNote
{
    int fret = 0;
    int denominator = 32;
    bool onBeat = false;
    bool dead = false;
    SlideType slide = SlideType::none;
    bool hammer = false;

    bool operator==(const GraceNote&) const = default;
};

struct ScoreNote
{
    int stringIndex = 0; // 0 = lowest pitched string
    int fret = 0;        // GM drum key on percussion tracks
    bool tied = false;   // continues the previous note on this string
    std::uint32_t techniques = 0; // Technique mask; the typed fields below hold the detail
    std::vector<CurvePoint> bend;
    std::vector<CurvePoint> tremoloBar;
    HarmonicType harmonic = HarmonicType::none;
    SlideType slide = SlideType::none;
    int slideOutFret = -1; // where outDown and outUp end; -1 = a few frets away
    std::optional<GraceNote> grace;
    int trillFret = -1;
    int trillDenominator = 32;
    int tremoloPickingDenominator = 0; // 0 = off, else 8, 16 or 32
    int leftHandFinger = -1;

    bool operator==(const ScoreNote&) const = default;
};

struct ScoreChord
{
    std::string name;
    std::vector<int> frets; // per string, low to high; -1 = not played
    std::vector<int> fingers;
    int baseFret = 1;

    bool operator==(const ScoreChord&) const = default;
};

struct Beat
{
    Duration duration;
    std::vector<ScoreNote> notes; // empty = rest
    int velocity = 95;            // MIDI velocity; dynamics map to it
    Stroke stroke = Stroke::none;
    std::string text;
    std::optional<ScoreChord> chord;

    bool isRest() const { return notes.empty(); }
    bool operator==(const Beat&) const = default;
};

struct Voice
{
    std::vector<Beat> beats;

    bool operator==(const Voice&) const = default;
};

struct TrackMeasure
{
    Clef clef = Clef::treble;
    std::array<Voice, 2> voices;

    bool operator==(const TrackMeasure&) const = default;
};

// Properties every track shares for one measure.
struct MeasureHeader
{
    int numerator = 4;
    int denominator = 4;
    std::optional<double> tempoBpm; // quarter notes per minute, set where it changes
    int keySignature = 0;           // sharps positive, flats negative
    bool minorKey = false;
    TripletFeel tripletFeel = TripletFeel::none;
    bool repeatOpen = false;
    int repeatCloseCount = 0;            // 0 = none, else total passes
    std::uint32_t alternateEndings = 0;  // bit n = played on pass n + 1
    std::string label;                   // section marker

    int ticks() const { return kTicksPerQuarter * 4 * numerator / denominator; }
    bool operator==(const MeasureHeader&) const = default;
};

struct ScoreTrack
{
    std::string name;
    TrackRole role = TrackRole::other;
    std::vector<int> tuningMidi { 40, 45, 50, 55, 59, 64 }; // low to high
    int capo = 0;
    int midiProgram = 27;
    bool percussion = false;
    std::uint32_t colourArgb = 0xfffdd31b;
    float volume = 1.0f;
    float pan = 0.0f;
    bool muted = false;
    std::vector<TrackMeasure> measures; // same count as Score::measures

    bool operator==(const ScoreTrack&) const = default;
};

// Pins a place in the score to a moment in the backing audio. With repeats, points for
// the same measure belong to its passes in order.
struct SyncPoint
{
    int measureIndex = 0;
    double audioSec = 0.0;
    int tick = 0; // from the start of the measure

    bool operator==(const SyncPoint&) const = default;
};

struct Score
{
    std::string title;
    std::string artist;
    std::string album;
    std::string author;
    std::string comments;
    double initialTempoBpm = 120.0;
    std::vector<MeasureHeader> measures;
    std::vector<ScoreTrack> tracks;
    std::optional<std::string> backingAudioPath;
    std::vector<SyncPoint> syncPoints; // empty = follow the tempo map

    double tempoAt(int measureIndex) const;
    bool operator==(const Score&) const = default;
};

Score makeEmptyScore(int measureCount = 4);

// One pass through a measure. Repeats make a measure appear several times.
struct PlayedMeasure
{
    int measureIndex = 0;
    double startSec = 0.0;
    double endSec = 0.0;
};

struct CompiledScore
{
    Song song;
    std::vector<PlayedMeasure> timeline; // in playing order, contiguous
};

struct ScorePosition
{
    int measureIndex = 0;
    int tick = 0; // from the start of the measure
};

CompiledScore compileScore(const Score& score);

// Derives notation from a timed song such as a Rocksmith arrangement. The result
// carries one timeline entry per authored measure so it stays locked to the audio.
struct NotatedSong
{
    Score score;
    std::vector<PlayedMeasure> timeline;
};
NotatedSong notateSong(const Song& song);

ScorePosition scorePositionAt(const Score& score, const std::vector<PlayedMeasure>& timeline, double timeSec);
// First time the position is played at or after notBeforeSec, else its first pass.
double timeAtScorePosition(const Score& score, const std::vector<PlayedMeasure>& timeline,
                           ScorePosition position, double notBeforeSec = 0.0);

} // namespace toanjam
