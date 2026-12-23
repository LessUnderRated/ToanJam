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
inline const Ink structure { 0.055f, 0.20f, 0.27f };  // grid, wires, measure posts
inline const Ink white { 0.86f, 0.90f, 0.96f };
inline const Ink silver { 0.42f, 0.47f, 0.55f };
inline const Ink gold { 1.0f, 0.62f, 0.17f };         // chord names, sections
inline const Ink loop { 0.10f, 0.62f, 0.42f };
inline const Ink board { 0.0055f, 0.0095f, 0.017f };
inline const Ink dead { 0.23f, 0.25f, 0.29f };
} // namespace ink

} // namespace toanjam::highway
