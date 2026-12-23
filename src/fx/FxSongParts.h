#pragma once

#include <JuceHeader.h>

#include "fx/FxSession.h"
#include "fx/PresetMap.h"

namespace toanjam
{

// The menu that ties the loaded preset to the part of the song at the playhead, and lists
// what is tied already.
juce::PopupMenu songPartsMenu(PresetSwitcher& switcher, FxSession& session, const Score& score,
                              const std::vector<PlayedMeasure>& timeline, double positionSec);

// "Chorus", "Chorus (2)" or "Measure 12".
juce::String nameOf(const PresetMap::Entry& entry);

} // namespace toanjam
