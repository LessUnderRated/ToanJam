#pragma once

#include "formats/ImportSupport.h"
#include "score/Score.h"

// Musical clean-up shared by the readers and writers.
namespace toanjam::formats
{

// Dynamics run from 1 (ppp) to 8 (fff), as Guitar Pro counts them.
int velocityOf(int dynamic);
int dynamicOf(int velocity);

// Sets the technique bits implied by the typed fields (bend, slide, harmonic, ...).
void flagDetails(ScoreNote& note);

float curveLevel(const std::vector<CurvePoint>& curve, float position); // the curve must not be empty

// The part of a bend or tremolo bar curve between two positions, for notes split by a tie.
std::vector<CurvePoint> sliceCurve(const std::vector<CurvePoint>& curve, float from, float to);

// Tab programs flag the note a hammer-on or pull-off starts from, a Score the note it lands
// on. Readers mark the first with Technique::hammerOn and convert once a track is complete.
void moveHammersToTargets(ScoreTrack& track);
void moveHammersToOrigins(ScoreTrack& track);

// Gives tied notes the fret of the note they continue.
void resolveTiedFrets(ScoreTrack& track);

// Files mark only the first measure of an alternate ending; a Score marks every measure in it.
void extendAlternateEndings(std::vector<MeasureHeader>& measures);
bool startsAlternateEnding(const std::vector<MeasureHeader>& measures, std::size_t index);

// Clamps to values a measure can have, so that its length is always defined.
void setTimeSignature(MeasureHeader& header, int numerator, int denominator);

// Records a tempo only where it differs from the one in force.
void setTempo(Score& score, int measureIndex, double bpm);

TrackRole guessRole(const ScoreTrack& track);

// Percussion notes hold the drum key itself, so open strings of zero keep "tuning + fret" true.
void makePercussion(ScoreTrack& track);

// Forces every value into the range the app relies on and drops what cannot be saved.
// A valid score passes through unchanged.
void tidyScore(Score& score, Warnings& warnings);

void reportUnevenMeasures(const Score& score, Warnings& warnings);

} // namespace toanjam::formats
