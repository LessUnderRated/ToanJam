#pragma once

#include <optional>
#include <vector>

#include "score/Score.h"

// Turns spans of ticks into notated durations.
namespace toanjam::formats
{

// Accepts the 128th and 256th notes some files use, which become 64ths of the same length.
Duration makeDuration(int denominator, int dots = 0, int tupletNotes = 1, int tupletSpace = 1);

int voiceTicks(const Voice& voice);

// The duration worth exactly this many ticks, preferring plain over dotted over tuplet.
std::optional<Duration> exactDuration(int ticks);

// Durations to tie together to cover [start, start + length) of a measure, split where a
// reader expects to see the beat.
std::vector<Duration> durationsFor(int start, int length);

// Appends rests covering [start, start + length) of the measure.
void appendRests(Voice& voice, int start, int length);

// A beat whose position in the measure is known, for formats that store times.
struct PlacedBeat
{
    int start = 0;
    Beat beat;
};

// Joins placed beats, in order, into a voice. Gaps become rests; measureTicks pads the end.
Voice joinBeats(std::vector<PlacedBeat> beats, int measureTicks);

} // namespace toanjam::formats
