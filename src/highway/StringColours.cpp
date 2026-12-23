#include "highway/StringColours.h"

#include <array>

namespace toanjam::highway
{

namespace
{
constexpr std::array<unsigned int, 8> kStringColours {
    0xffff3b38, 0xffffd21f, 0xff2e9bff, 0xffff8a1c, 0xff43d94f, 0xffb45cff, 0xff1fd6c6, 0xffc3ccda
};

// Okabe and Ito's set, lightened where it would sink into a dark background.
constexpr std::array<unsigned int, 8> kColourBlindColours {
    0xffe05a10, 0xfff4e84a, 0xff2389d8, 0xfff0a30a, 0xff10b080, 0xffd689b8, 0xff7cc8f2, 0xffd5dae2
};

float linear(unsigned int channel)
{
    const auto c = static_cast<float>(channel & 0xffu) / 255.0f;
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
} // namespace

Ink inkFromArgb(unsigned int argb, float alpha)
{
    return { linear(argb >> 16), linear(argb >> 8), linear(argb), alpha };
}

Ink stringInk(int slot, bool colourBlind)
{
    const auto& colours = colourBlind ? kColourBlindColours : kStringColours;
    return inkFromArgb(colours[static_cast<std::size_t>(std::clamp(slot, 0, 7))]);
}

int stringSlot(int stringIndex, int stringCount, bool bass)
{
    const auto extraLow = bass ? (stringCount >= 5 ? 1 : 0) : std::max(0, stringCount - 6);
    if (stringIndex >= extraLow)
        return std::min(5, stringIndex - extraLow);
    return 6 + (extraLow - 1 - stringIndex) % 2;
}

} // namespace toanjam::highway
