#pragma once

#include <map>
#include <vector>

#include "score/Score.h"

namespace toanjam
{

// Collects the chord shapes of a track and the time each one is held. Feed it the beats
// of one voice in playing order, then call nextVoice().
class ChordTracker
{
public:
    explicit ChordTracker(std::size_t strings) : strings_(strings) {}

    // Returns the index of the shape this beat strums, or -1 for single notes.
    int addBeat(const Beat& beat, double startSec, double endSec);
    void nextVoice() { open_ = false; }

    int fingerOn(int chordId, int stringIndex) const;
    void moveInto(Track& track);

private:
    int shapeId(const ScoreChord& chord);
    bool matches(const Beat& beat, const std::vector<int>& frets) const;
    void hold(int chordId, double startSec, double endSec, bool arpeggio);

    std::size_t strings_;
    std::vector<ChordTemplate> shapes_;
    std::map<std::vector<int>, int> latest_; // by frets
    std::vector<ChordSpan> spans_;
    bool open_ = false;     // the last span may still grow
    bool openNamed_ = false; // it came from a chord symbol, so picking its notes keeps it going
};

} // namespace toanjam
