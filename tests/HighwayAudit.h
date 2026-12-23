#pragma once

#include <vector>

#include <JuceHeader.h>

#include "highway/HighwaySettings.h"
#include "highway/PreparedSong.h"

namespace toanjam
{

// Goes through a stretch of a song moment by moment and checks that the numbers on the
// notes can be read.
struct HighwayAudit
{
    int moments = 0;
    int numbers = 0;         // drawn, over all moments
    int touched = 0;         // of those, reached by another tile or the fixed row of fret numbers
    int nextHidden = 0;      // moments where a note due within a second does not show its number
    int notesSoon = 0;       // notes with a number due within two seconds, over all moments
    int notesSoonShown = 0;  // of those, showing it
    float smallestNextPx = 1.0e9f; // height of the smallest number among the next notes

    int percentShown() const { return notesSoon > 0 ? static_cast<int>(100LL * notesSoonShown / notesSoon) : 100; }
    void add(const HighwayAudit& other);
};

HighwayAudit auditHighway(const highway::PreparedSong& song, const HighwaySettings& settings, int width, int height,
                          double fromSec, double toSec, double stepSec);

// Where the picture shows a number that is fully visible, in pixels.
std::vector<juce::Rectangle<int>> numberAreas(const highway::PreparedSong& song, const HighwaySettings& settings, int width,
                                              int height, double timeSec);

// How far up the picture a string goes when it is bent by a semitone, in scene units.
float bendPush(const highway::PreparedSong& song, const HighwaySettings& settings, int stringIndex);

// Start of the busiest stretch of this length.
double densestMoment(const highway::PreparedTrack& track, double lengthSec);

} // namespace toanjam
