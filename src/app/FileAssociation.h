#pragma once

#include <JuceHeader.h>

namespace toanjam
{

// Makes ToanJam the program that opens .psarc files for the current user.
void associatePsarcFiles();

// Matches the native title bar to the app theme.
void applyTitleBarTheme(juce::Component& window, bool dark);

} // namespace toanjam
