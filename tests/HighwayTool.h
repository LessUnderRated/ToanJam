#pragma once

#include <JuceHeader.h>

namespace toanjam
{

// ToanJamTests --highway <song.psarc | demo | dense> <output folder> [options]
//   track=N        times=4,8.5   or from=4 to=6 step=0.1    size=1280x500    sheet=N (N pictures per row in one file)
//   lane high follow seconds=4 reveal=1.8 left invert colourblind ghost glow grid=1 strings=1 loop=4-8 count=3
//   bench          time 300 frames from the first moment on instead of saving pictures
//   audit          count covered numbers in the busiest passages instead; the song may be a folder of them
int runHighwayTool(const juce::StringArray& arguments);

} // namespace toanjam
