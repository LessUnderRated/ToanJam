#pragma once

#include "highway/SceneMath.h"

namespace toanjam::highway
{

Ink inkFromArgb(unsigned int argb, float alpha = 1.0f);

// Colour of a string. Slot 0-5 are the six guitar strings E A D G B e, slot 6 and 7
// the extra low strings of longer instruments.
Ink stringInk(int slot, bool colourBlind);

// Palette slot for a string, so that E A D G keep their colours on every instrument.
int stringSlot(int stringIndex, int stringCount, bool bass);

namespace ink
{
inline const Ink white { 0.86f, 0.90f, 0.96f };
inline const Ink silver { 0.42f, 0.47f, 0.55f };
inline const Ink gold { 1.0f, 0.62f, 0.17f }; // sections
inline const Ink loop { 0.10f, 0.62f, 0.42f };
inline const Ink board { 0.0013f, 0.0022f, 0.0034f };
inline const Ink bone { 0.88f, 0.85f, 0.75f };
} // namespace ink

} // namespace toanjam::highway
