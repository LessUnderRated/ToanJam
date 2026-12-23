#pragma once

#include <functional>

#include "score/Score.h"

// Changes to a Score, free of any user interface. Run them inside SongDocument::edit().
//
// Measures may come out too short or too long. An edit changes only what it was asked to
// change: nothing is refilled with rests or pushed over the bar line behind the user's back.
// measureFill() reports such measures and the editor draws them in red. The one exception is
// pasting beats, which replaces exactly the time they cover.
namespace toanjam::edits
{

constexpr int kMaxFret = 36;

struct BeatAddress
{
    int measure = 0;
    int beat = 0;

    auto operator<=>(const BeatAddress&) const = default;
};

// Beats of one voice in reading order, both ends included.
struct BeatRange
{
    std::size_t track = 0;
    int voice = 0;
    BeatAddress first, last;

    bool operator==(const BeatRange&) const = default;
};

// The notes on one string of those beats, or on every string.
struct NoteTarget
{
    static constexpr int kAllStrings = -1;

    BeatRange beats;
    int stringIndex = kAllStrings;
};

const Voice* voiceAt(const Score& score, std::size_t track, int measure, int voice);
Voice* voiceAt(Score& score, std::size_t track, int measure, int voice);
const Beat* beatAt(const Score& score, std::size_t track, int voice, BeatAddress address);
Beat* beatAt(Score& score, std::size_t track, int voice, BeatAddress address);
const ScoreNote* noteAt(const Beat& beat, int stringIndex);
ScoreNote* noteAt(Beat& beat, int stringIndex);
// The beat before this one in the same voice, over the bar line if need be.
const Beat* previousBeat(const Score& score, std::size_t track, int voice, BeatAddress address);

void eachBeat(Score& score, const BeatRange& range, const std::function<void(Beat&, BeatAddress)>& visit);
void eachBeat(const Score& score, const BeatRange& range, const std::function<void(const Beat&, BeatAddress)>& visit);
void eachNote(Score& score, const NoteTarget& target, const std::function<void(ScoreNote&, Beat&, BeatAddress)>& visit);

// Notes and beats. Entering a fret one past the last beat appends a beat like `appended`.
void setFret(Score& score, std::size_t track, int voice, BeatAddress at, int stringIndex, int fret,
             const Beat& appended);
void removeNotes(Score& score, const NoteTarget& target);
void clearBeats(Score& score, const BeatRange& range); // to plain rests
void deleteBeats(Score& score, const BeatRange& range);
void insertBeat(Score& score, std::size_t track, int voice, BeatAddress at, Beat beat);

// Rhythm.
void setDuration(Score& score, const BeatRange& range, int denominator);
void stepDuration(Score& score, const BeatRange& range, bool longer);
void setDots(Score& score, const BeatRange& range, int dots);
void setTuplet(Score& score, const BeatRange& range, int notes, int space); // 1 : 1 removes it
// Ties each note to the same string of the beat before; a rest takes over all its notes.
// Returns false when there was nothing to tie to.
bool tie(Score& score, const NoteTarget& target);
void untie(Score& score, const NoteTarget& target);
int tupletSpaceFor(int notes); // the usual partner: 3 in 2, 5 in 4, 9 in 8 ...

// Techniques. Setters keep the typed fields and the technique mask in step and clear what
// cannot sound at the same time, such as slap and pop.
void setTechnique(Score& score, const NoteTarget& target, Technique technique, bool on);
void setHammer(Score& score, const NoteTarget& target, bool on); // hammer-on or pull-off, by fret
void setBend(Score& score, const NoteTarget& target, const std::vector<CurvePoint>& curve); // empty = off
void setTremoloBar(Score& score, const NoteTarget& target, const std::vector<CurvePoint>& curve);
void setHarmonic(Score& score, const NoteTarget& target, HarmonicType type);
void setSlide(Score& score, const NoteTarget& target, SlideType type);
void setGrace(Score& score, const NoteTarget& target, const std::optional<GraceNote>& grace);
void setTrill(Score& score, const NoteTarget& target, int fretsAbove, int denominator); // 0 = off
void setTremoloPicking(Score& score, const NoteTarget& target, int denominator);        // 0 = off

// Pitch. Both leave the score alone and return false if any note has nowhere to go.
bool transpose(Score& score, const NoteTarget& target, int semitones);
bool moveToString(Score& score, const NoteTarget& target, int step); // same pitch, +1 = next higher string

// Measures, always across every track. Sync points move along.
void insertMeasures(Score& score, int at, int count); // like the measure before
void deleteMeasures(Score& score, int first, int last);
void clearMeasures(Score& score, std::size_t track, int first, int last);
// Last measure from `measure` on that shares its signature (or clef): what a change made
// at one measure applies to.
int endOfTimeSignature(const Score& score, int measure);
int endOfKeySignature(const Score& score, int measure);
int endOfTripletFeel(const Score& score, int measure);
int endOfClef(const Score& score, std::size_t track, int measure);
void setTimeSignature(Score& score, int first, int last, int numerator, int denominator);
void setKeySignature(Score& score, int first, int last, int fifths, bool minor);
void setTripletFeel(Score& score, int first, int last, TripletFeel feel);
void setClef(Score& score, std::size_t track, int first, int last, Clef clef);
void setTempo(Score& score, int measure, std::optional<double> bpm); // nullopt = no change here

// Tracks.
struct TrackProperties
{
    std::string name;
    int midiProgram = 27;
    bool percussion = false;
    std::uint32_t colourArgb = 0xfffdd31b;
    Clef clef = Clef::treble;
    std::vector<int> tuningMidi { 40, 45, 50, 55, 59, 64 };
    int capo = 0;
};
TrackProperties propertiesOf(const ScoreTrack& track);
void applyProperties(ScoreTrack& track, const TrackProperties& properties); // notes stay on their strings
void addTrack(Score& score, std::size_t at, const TrackProperties& properties);
void cloneTrack(Score& score, std::size_t index);
void deleteTrack(Score& score, std::size_t index);
void moveTrack(Score& score, std::size_t from, std::size_t to);

} // namespace toanjam::edits
