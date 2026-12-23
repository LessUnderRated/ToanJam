#include "highway/HighwaySettings.h"

namespace toanjam
{

namespace
{
// One list of the fields, shared by reading and writing.
template <typename Settings, typename Visit>
void visitFields(Settings& s, Visit&& visit)
{
    visit("visibleSeconds", s.visibleSeconds, HighwaySettings::kMinSeconds, HighwaySettings::kMaxSeconds);
    visit("leftHanded", s.leftHanded, 0, 1);
    visit("lowStringAtBottom", s.lowStringAtBottom, 0, 1);
    visit("colourBlindPalette", s.colourBlindPalette, 0, 1);
    visit("ghostNotes", s.ghostNotes, 0, 1);
    visit("gridBrightness", s.gridBrightness, 0.0f, 2.0f);
    visit("stringBrightness", s.stringBrightness, 0.0f, 2.0f);
    visit("numberOpacity", s.numberOpacity, 0.0f, 1.0f);
    visit("glow", s.glow, 0.0f, 2.0f);
}
} // namespace

juce::ValueTree HighwaySettings::toValueTree() const
{
    juce::ValueTree tree("Highway");
    visitFields(*this, [&tree](const char* name, auto value, auto, auto) { tree.setProperty(name, value, nullptr); });
    return tree;
}

HighwaySettings HighwaySettings::fromValueTree(const juce::ValueTree& tree)
{
    HighwaySettings settings;
    visitFields(settings, [&tree](const char* name, auto& field, auto low, auto high)
    {
        using Field = std::remove_reference_t<decltype(field)>;
        const auto& value = tree[name];
        if constexpr (std::is_same_v<Field, bool>)
            field = value.isVoid() ? field : static_cast<bool>(value);
        else if (const auto number = static_cast<float>(value); !value.isVoid() && std::isfinite(number))
            field = juce::jlimit(low, high, number);
    });
    return settings;
}

} // namespace toanjam
