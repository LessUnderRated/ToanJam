#include "plugins/ChainPlan.h"

#include <algorithm>

namespace toanjam
{

namespace
{
constexpr std::size_t kMidiBytes = 4096; // room for some 450 events per block
}

ChainPlan::ChainPlan(const std::vector<Member>& members, const std::vector<ChainWire>& wires, int input, int output,
                     int maximumFrames)
{
    // A plugin is due once everything that feeds it has its place.
    std::vector<Member> waiting = members;
    const auto place = [&](int id, std::shared_ptr<PluginNode> node)
    {
        Station station;
        station.id = id;
        station.node = std::move(node);
        stations_.push_back(std::move(station));
    };
    place(input, nullptr);
    while (!waiting.empty())
    {
        const auto due = std::find_if(waiting.begin(), waiting.end(), [&](const auto& member)
        {
            return std::none_of(wires.begin(), wires.end(), [&](const auto& wire)
            {
                return wire.to.node == member.id
                       && std::any_of(waiting.begin(), waiting.end(), [&](const auto& other) { return other.id == wire.from.node; });
            });
        });
        jassert(due != waiting.end());
        const auto next = due != waiting.end() ? due : waiting.begin();
        place(next->id, next->node);
        waiting.erase(next);
    }
    place(output, nullptr);

    const auto indexOf = [&](int id)
    {
        const auto found = std::find_if(stations_.begin(), stations_.end(), [id](const auto& station) { return station.id == id; });
        return static_cast<std::size_t>(found - stations_.begin());
    };
    for (auto& station : stations_)
    {
        station.audio.setSize(2, maximumFrames);
        station.midi.ensureSize(kMidiBytes);
        for (const auto& wire : wires)
            if (wire.to.node == station.id && !wire.isMidi())
                station.arrival = juce::jmax(station.arrival, stations_[indexOf(wire.from.node)].departure);
        station.departure = station.arrival + (station.node != nullptr ? station.node->latency() : 0);

        for (const auto& wire : wires)
        {
            if (wire.to.node != station.id)
                continue;
            const auto source = indexOf(wire.from.node);
            if (wire.isMidi())
            {
                station.midiFeeds.push_back(source);
                continue;
            }
            Feed feed;
            feed.station = source;
            feed.channel = wire.from.channel;
            feed.delay.resize(static_cast<std::size_t>(station.arrival - stations_[source].departure));
            station.audioFeeds[static_cast<std::size_t>(wire.to.channel)].push_back(std::move(feed));
        }
    }
}

void ChainPlan::add(Feed& feed, const float* source, float* destination, int frames)
{
    if (feed.delay.empty())
    {
        juce::FloatVectorOperations::add(destination, source, frames);
        return;
    }
    for (int i = 0; i < frames; ++i)
    {
        destination[i] += std::exchange(feed.delay[feed.position], source[i]);
        if (++feed.position == feed.delay.size())
            feed.position = 0;
    }
}

void ChainPlan::process(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi, juce::AudioPlayHead* playHead)
{
    const auto frames = audio.getNumSamples();
    auto& input = stations_.front();
    for (int side = 0; side < 2; ++side)
        input.audio.copyFrom(side, 0, audio, side, 0, frames);
    input.midi.clear();
    input.midi.addEvents(midi, 0, frames, 0);

    for (std::size_t i = 1; i < stations_.size(); ++i)
    {
        auto& station = stations_[i];
        for (int side = 0; side < 2; ++side)
        {
            auto* destination = station.audio.getWritePointer(side);
            juce::FloatVectorOperations::clear(destination, frames);
            for (auto& feed : station.audioFeeds[static_cast<std::size_t>(side)])
                add(feed, stations_[feed.station].audio.getReadPointer(feed.channel), destination, frames);
        }
        station.midi.clear();
        for (const auto source : station.midiFeeds)
            station.midi.addEvents(stations_[source].midi, 0, frames, 0);

        if (station.node != nullptr)
        {
            juce::AudioBuffer<float> block(station.audio.getArrayOfWritePointers(), 2, frames);
            station.node->process(block, station.midi, playHead);
        }
    }
    for (int side = 0; side < 2; ++side)
        audio.copyFrom(side, 0, stations_.back().audio, side, 0, frames);
}

} // namespace toanjam
