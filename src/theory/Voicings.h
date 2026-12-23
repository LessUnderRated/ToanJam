#pragma once

#include <optional>
#include <vector>

#include "theory/Chords.h"

namespace toanjam::theory
{

struct Barre
{
    int finger = 1;
    int fret = 1;
    int fromString = 0; // lowest pitched string covered
    int toString = 0;
};

struct Fingering
{
    std::vector<int> fingers; // per string: 1-4, 0 = open, -1 = not played
    std::vector<Barre> barres;
    double effort = 0.0; // comparable between shapes on the same neck
};

// How one hand holds a shape, or empty when no hand comfortably can.
std::optional<Fingering> fingerShape(const std::vector<int>& frets);

struct Voicing
{
    std::vector<int> frets; // per string, low to high; -1 = not played
    std::vector<int> fingers;
    std::vector<Barre> barres;
    double cost = 0.0; // lower ranks first

    int lowestFret() const; // of the fretted notes; 0 when all are open
    int highestFret() const;
    int firstDiagramFret() const; // 1 for shapes at the nut
};

struct VoicingOptions
{
    int lastFret = 15;
    int maxCount = 24;
};

// Playable shapes for a chord, best first. openPitches are the sounding open strings, so
// a capo is already added and the frets count from it. A chord with a bass note only gets
// shapes that have it lowest; otherwise inversions follow the root positions.
std::vector<Voicing> findVoicings(const Chord& chord, const std::vector<int>& openPitches,
                                  const VoicingOptions& options = {});

} // namespace toanjam::theory
