#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "score/Score.h"
#include "song/SongDocument.h"
#include "theory/Neck.h"

// The few score edits the fretboard, piano and measure matrix need. Every edit leaves the
// voice filling its measure exactly, or changes nothing and says so.
namespace toanjam
{

struct StringFret
{
    int stringIndex = 0;
    int fret = 0; // GM drum key on percussion tracks

    bool operator==(const StringFret&) const = default;
};

// A note as the ear hears it: ties inside the measure are joined into one length.
struct VoiceNote
{
    int startTick = 0;
    int endTick = 0;
    ScoreNote note;
    int velocity = 95;

    int length() const { return endTick - startTick; }
    bool sameAs(const VoiceNote& other) const; // place and pitch, not ornaments
};

theory::Neck neckOf(const ScoreTrack& track);
int soundingPitch(const ScoreTrack& track, StringFret position); // the drum key on percussion

int beatTicks(const MeasureHeader& header); // what a foot taps: a dotted quarter in 6/8
int startTickOf(const Voice& voice, int beat);
std::vector<VoiceNote> readVoice(const Voice& voice);

// Replaces the notes of a voice, keeping the notation of the beats that did not change.
// False, with the voice untouched, when a gap between notes has no note value.
bool writeVoice(Voice& voice, std::vector<VoiceNote> notes, const MeasureHeader& header);

// Adds a note and cuts whatever else would sound on its string at the same time.
void placeNote(std::vector<VoiceNote>& notes, const VoiceNote& added);

// Where to play a pitch: a free string, close to nearFret. On percussion any free string.
std::optional<StringFret> findPosition(const ScoreTrack& track, int pitch, const std::vector<int>& busyStrings,
                                       int nearFret);
int handPosition(const Voice& voice); // typical fret in use, for nearFret

// Adds or removes a note at the cursor. A rest or an empty place takes the given duration;
// a beat that already has notes keeps its own.
bool toggleNote(Score& score, const SongDocument::Cursor& cursor, StringFret position, Duration duration);
bool togglePitch(Score& score, const SongDocument::Cursor& cursor, int pitch, Duration duration);

// Unties notes in this measure and the next whose beginning is gone.
void dropBrokenTies(ScoreTrack& track, int measure, int voice);

// SongDocument::edit for changes that may turn out impossible: those leave no undo step.
bool editNotes(SongDocument& document, const juce::String& name, const std::function<bool(Score&)>& change,
               const juce::String& mergeId = {});

SongDocument::Cursor steppedCursor(const Score& score, SongDocument::Cursor cursor, int direction);
SongDocument::Cursor cursorAt(const SongDocument& document, double timeSec); // the beat sounding then

} // namespace toanjam
