#include "plugins/ChainPins.h"

#include "app/Theme.h"

namespace toanjam
{

juce::Colour signalColour(const juce::Component& component, bool midi)
{
    const auto dark = Theme::of(component).background.getBrightness() < 0.5f;
    if (midi)
        return dark ? Theme::of(component).mute : Theme::of(component).mute.darker(0.4f);
    return juce::Colour(dark ? 0xff45bfae : 0xff0d8a7b);
}

std::optional<PinBoard::Spot> PinBoard::spotAt(juce::Point<float> position) const
{
    constexpr auto reach = 10.0f;
    std::optional<Spot> nearest;
    for (const auto& spot : spots_)
    {
        const auto distance = spot.centre.getDistanceFrom(position);
        if (distance <= reach && (!nearest.has_value() || distance < nearest->centre.getDistanceFrom(position)))
            nearest = spot;
    }
    return nearest;
}

std::optional<PinBoard::Spot> PinBoard::spotFor(int channel, bool output) const
{
    for (const auto& spot : spots_)
        if (spot.channel == channel && spot.output == output)
            return spot;
    return std::nullopt;
}

void PinBoard::highlight(std::optional<Spot> spot)
{
    const auto same = spot.has_value() == highlighted_.has_value()
                      && (!spot.has_value() || (spot->channel == highlighted_->channel && spot->output == highlighted_->output));
    highlighted_ = spot;
    if (!same)
        repaint();
}

void PinBoard::paintSpots(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    for (const auto& spot : spots_)
    {
        const auto colour = signalColour(*this, spot.channel == kMidiChannel);
        const auto lit = highlighted_.has_value() && highlighted_->channel == spot.channel && highlighted_->output == spot.output;
        const auto dot = juce::Rectangle<float>(2.0f * kPinRadius, 2.0f * kPinRadius).withCentre(spot.centre);
        if (lit)
        {
            g.setColour(colour.withAlpha(0.35f));
            g.fillEllipse(dot.expanded(3.5f));
        }
        g.setColour(palette.background);
        g.fillEllipse(dot);
        g.setColour(colour);
        g.fillEllipse(dot.reduced(1.2f));
    }
}

ChainEndPins::ChainEndPins(bool isOutput)
    : PinBoard(isOutput ? PluginChain::kOutput : PluginChain::kInput), isOutput_(isOutput)
{
    setTitle(isOutput ? "Output pins" : "Input pins");
}

void ChainEndPins::setMidiActive(bool active)
{
    if (std::exchange(midiActive_, active) != active)
        repaint();
}

void ChainEndPins::resized()
{
    // Left and right sit level with those of the other end, so a straight wire looks straight.
    constexpr auto gap = 20.0f; // as on a plugin
    const auto middle = static_cast<float>(getHeight()) * 0.5f;
    const auto x = isOutput_ ? kPinRadius + 3.0f : static_cast<float>(getWidth()) - kPinRadius - 3.0f;
    spots_ = { { 0, !isOutput_, { x, middle - gap * 0.5f } }, { 1, !isOutput_, { x, middle + gap * 0.5f } } };
    if (!isOutput_)
        spots_.push_back({ kMidiChannel, true, { x, middle + gap * 1.5f } });
}

void ChainEndPins::paint(juce::Graphics& g)
{
    const auto& palette = Theme::of(*this);
    g.fillAll(palette.background);
    g.setFont(Theme::uiFont(11.0f));
    for (const auto& spot : spots_)
    {
        const auto midi = spot.channel == kMidiChannel;
        const auto text = midi ? "MIDI" : spot.channel == 0 ? "L" : "R";
        const auto area = getLocalBounds().toFloat().withSizeKeepingCentre(static_cast<float>(getWidth()), 16.0f).withCentre(
            { static_cast<float>(getWidth()) * 0.5f, spot.centre.y });
        g.setColour(midi && midiActive_ ? signalColour(*this, true) : palette.muted);
        g.drawText(text, isOutput_ ? area.withTrimmedLeft(16.0f) : area.withTrimmedRight(16.0f),
                   isOutput_ ? juce::Justification::centredLeft : juce::Justification::centredRight, false);
    }
    paintSpots(g);
}

} // namespace toanjam
