#pragma once

#include <optional>
#include <vector>

#include <JuceHeader.h>

#include "plugins/PluginChain.h"

namespace toanjam
{

// Colours of the two kinds of signal, readable on the dark and the light canvas.
juce::Colour signalColour(const juce::Component& component, bool midi);

// A component with pins that wires are drawn between: a plugin, or one end of the chain.
// It paints the pins; the canvas handles the mouse on them.
class PinBoard : public juce::Component
{
public:
    static constexpr float kPinRadius = 4.5f;

    struct Spot
    {
        int channel = 0;
        bool output = false; // wires start here
        juce::Point<float> centre;
    };

    explicit PinBoard(int nodeId) : nodeId_(nodeId) {}

    int nodeId() const { return nodeId_; }
    const std::vector<Spot>& spots() const { return spots_; }
    std::optional<Spot> spotAt(juce::Point<float> position) const;
    std::optional<Spot> spotFor(int channel, bool output) const;

    // The pin under the mouse or a wire that is being drawn; null for none.
    void highlight(std::optional<Spot> spot);

protected:
    void paintSpots(juce::Graphics& g);

    const int nodeId_;
    std::vector<Spot> spots_;

private:
    std::optional<Spot> highlighted_;
};

// Left or right edge of the canvas: where the guitar and the MIDI device come in, or where the
// sound goes out.
class ChainEndPins final : public PinBoard
{
public:
    static constexpr int kWidth = 46;

    explicit ChainEndPins(bool isOutput);
    void setMidiActive(bool active);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    const bool isOutput_;
    bool midiActive_ = false;
};

} // namespace toanjam
