#pragma once

#include <JuceHeader.h>

namespace toanjam
{

// Combo box contents shared by the module toolbars and the scale browser.
void fillRootBox(juce::ComboBox& box);                       // item id = pitch class + 1
void fillScaleBox(juce::ComboBox& box, bool withNone = true); // item id = library index + 1; none = kNoScaleId
constexpr int kNoScaleId = 1000;

} // namespace toanjam
