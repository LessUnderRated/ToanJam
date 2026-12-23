#include "highway/HighwaySettings.h"

namespace toanjam
{

namespace
{
// One list of the fields, shared by reading and writing.
template <typename Settings, typename Visit>
void visitFields(Settings& s, Visit&& visit)
{
    visit("look", s.look, HighwayLook::stage, HighwayLook::lane);
    visit("cameraHeight", s.cameraHeight, HighwayCameraHeight::low, HighwayCameraHeight::high);
    visit("revealSeconds", s.revealSeconds, HighwaySettings::kMinReveal, HighwaySettings::kMaxReveal);
    visit("noteTransparency", s.noteTransparency, 0.0f, HighwaySettings::kMaxTransparency);
    visit("stringTransparency", s.stringTransparency, 0.0f, HighwaySettings::kMaxTransparency);
    visit("camera", s.camera, HighwayCamera::still, HighwayCamera::followHand);
    visit("backdrop", s.backdrop, HighwayBackdrop::stars, HighwayBackdrop::none);
    visit("glow", s.glow, HighwayGlow::none, HighwayGlow::soft);
    visit("visibleSeconds", s.visibleSeconds, HighwaySettings::kMinSeconds, HighwaySettings::kMaxSeconds);
    visit("leftHanded", s.leftHanded, false, true);
    visit("lowStringAtBottom", s.lowStringAtBottom, false, true);
    visit("colourBlindPalette", s.colourBlindPalette, false, true);
    visit("ghostNotes", s.ghostNotes, false, true);
    visit("gridBrightness", s.gridBrightness, 0.0f, 2.0f);
    visit("stringBrightness", s.stringBrightness, 0.0f, 2.0f);
}
} // namespace

juce::ValueTree HighwaySettings::toValueTree() const
{
    juce::ValueTree tree("Highway");
    visitFields(*this, [&tree](const char* name, auto value, auto, auto)
    {
        if constexpr (std::is_enum_v<decltype(value)>)
            tree.setProperty(name, static_cast<int>(value), nullptr);
        else
            tree.setProperty(name, value, nullptr);
    });
    return tree;
}

HighwaySettings HighwaySettings::fromValueTree(const juce::ValueTree& tree)
{
    HighwaySettings settings;
    visitFields(settings, [&tree](const char* name, auto& field, auto low, auto high)
    {
        using Field = std::remove_reference_t<decltype(field)>;
        const auto& value = tree[name];
        if (value.isVoid())
            return;
        if constexpr (std::is_same_v<Field, bool>)
            field = static_cast<bool>(value);
        else if constexpr (std::is_enum_v<Field>)
            field = juce::jlimit(low, high, static_cast<Field>(static_cast<int>(value)));
        else if (const auto number = static_cast<float>(value); std::isfinite(number))
            field = juce::jlimit(low, high, number);
    });
    return settings;
}

} // namespace toanjam
