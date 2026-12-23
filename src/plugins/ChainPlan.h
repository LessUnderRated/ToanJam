#pragma once

#include <array>
#include <memory>
#include <vector>

#include <JuceHeader.h>

#include "plugins/PluginNode.h"

namespace toanjam
{

// Channels of a pin: 0 left, 1 right, or MIDI.
constexpr int kMidiChannel = 2;

struct ChainPin
{
    int node = 0;
    int channel = 0;
    bool operator==(const ChainPin&) const = default;
};

struct ChainWire
{
    ChainPin from;
    ChainPin to;
    bool isMidi() const { return from.channel == kMidiChannel; }
    bool operator==(const ChainWire&) const = default;
};

// The wiring in the form the audio thread runs: plugins in signal order, every one with its own
// buffers, and delays that line up branches of different latency. It is built whole on the
// message thread. juce::AudioProcessorGraph is not used here because it allocates while
// processing, whenever the wiring or the length of a block changes.
class ChainPlan
{
public:
    struct Member
    {
        int id = 0;
        std::shared_ptr<PluginNode> node;
    };

    // Wires must not form loops.
    ChainPlan(const std::vector<Member>& members, const std::vector<ChainWire>& wires, int input, int output, int maximumFrames);

    int latency() const { return stations_.back().arrival; }

    // Two channels in place, no more frames than announced.
    void process(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi, juce::AudioPlayHead* playHead);

private:
    struct Feed
    {
        std::size_t station = 0;
        int channel = 0;
        std::vector<float> delay; // ring, empty for none
        std::size_t position = 0;
    };

    struct Station // the input, then the plugins in order, then the output
    {
        int id = 0;
        std::shared_ptr<PluginNode> node; // null for both ends
        juce::AudioBuffer<float> audio;
        juce::MidiBuffer midi;
        std::array<std::vector<Feed>, 2> audioFeeds;
        std::vector<std::size_t> midiFeeds;
        int arrival = 0;   // samples a signal is late by when it gets here
        int departure = 0; // and when it leaves
    };

    static void add(Feed& feed, const float* source, float* destination, int frames);

    std::vector<Station> stations_;
};

} // namespace toanjam
