#include "editor/PaletteButton.h"

#include "scoreview/MusicFont.h"

namespace toanjam
{

PaletteButton::PaletteButton(const juce::String& text)
    : juce::TextButton(text)
{
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
}

void PaletteButton::setGlyph(char32_t code, float pixelsPerSpace)
{
    draw_ = [code, pixelsPerSpace](juce::Graphics& g, juce::Rectangle<float> area, juce::Colour)
    {
        drawGlyphCentred(g, code, area, pixelsPerSpace);
    };
}

void PaletteButton::refresh()
{
    if (isOn)
        setToggleState(isOn(), juce::dontSendNotification);
    if (isUsable)
        setEnabled(isUsable());
    if (currentText)
        setButtonText(currentText());
}

void PaletteButton::paintButton(juce::Graphics& g, bool highlighted, bool down)
{
    const auto& palette = Theme::of(*this);
    getLookAndFeel().drawButtonBackground(g, *this, findColour(buttonColourId), highlighted && isEnabled(), down);
    const auto colour = (getToggleState() ? palette.onAccent : palette.text).withMultipliedAlpha(isEnabled() ? 1.0f : 0.35f);
    g.setColour(colour);

    auto area = getLocalBounds().toFloat().reduced(4.0f, 2.0f);
    if (dropDown_)
    {
        const auto arrow = area.removeFromRight(12.0f).withSizeKeepingCentre(8.0f, 4.0f);
        juce::Path chevron;
        chevron.startNewSubPath(arrow.getTopLeft());
        chevron.lineTo(arrow.getCentreX(), arrow.getBottom());
        chevron.lineTo(arrow.getTopRight());
        g.strokePath(chevron, juce::PathStrokeType(1.4f));
    }
    if (draw_)
    {
        draw_(g, area, colour);
        return;
    }
    g.setFont(Theme::uiFont(12.5f));
    g.drawFittedText(getButtonText(), area.withTrimmedLeft(leftAligned_ ? 6.0f : 0.0f).toNearestInt(),
                     leftAligned_ ? juce::Justification::centredLeft : juce::Justification::centred, 1, 0.8f);
}

void drawGlyphCentred(juce::Graphics& g, char32_t code, juce::Rectangle<float> area, float pixelsPerSpace)
{
    const auto& glyph = musicGlyph(code);
    g.fillPath(glyph.path, juce::AffineTransform::translation(-glyph.bounds.getCentreX(), -glyph.bounds.getCentreY())
                               .scaled(pixelsPerSpace)
                               .translated(area.getCentre()));
}

} // namespace toanjam
