#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include <JuceHeader.h>

namespace toanjam
{

// Which plugs a node has. Audio is always a stereo pair.
struct NodePorts
{
    bool audioIn = true;
    bool audioOut = true;
    bool midiIn = false;
    bool midiOut = false;

    bool operator==(const NodePorts&) const = default;
};

// One plugin as the chain sees it: stereo whatever the plugin's own layout is, with a bypass
// that fades and keeps the plugin's delay. Without a plugin it holds the place of a missing one
// and passes audio on.
class PluginNode final : private juce::AudioProcessorListener,
                         private juce::AsyncUpdater
{
public:
    static constexpr double kFadeSec = 0.01;

    explicit PluginNode(std::unique_ptr<juce::AudioPluginInstance> plugin);
    PluginNode(const juce::PluginDescription& missing, NodePorts ports, juce::MemoryBlock state);
    ~PluginNode() override;

    const juce::PluginDescription& description() const { return description_; }
    NodePorts ports() const { return ports_; }
    juce::AudioPluginInstance* plugin() const { return plugin_.get(); }
    bool isMissing() const { return plugin_ == nullptr; }

    void setBypassed(bool bypassed) { bypassed_.store(bypassed, std::memory_order_relaxed); }
    bool isBypassed() const { return bypassed_.load(std::memory_order_relaxed); }

    // Ends notes whose own endings cannot arrive any more.
    void releaseNotes() { releaseNotes_.store(true, std::memory_order_relaxed); }

    // The plugin's settings, or what was saved of them while it is missing.
    juce::MemoryBlock state() const;

    void prepare(double sampleRate, int maximumFrames, bool offline);
    void release();
    void setOffline(bool offline);

    // Called on the message thread when the plugin reports another delay. It counts from the
    // next adoptLatency on, which must not meet process.
    std::function<void()> onLatencyChanged;
    void adoptLatency();
    int latency() const { return delay_.getNumSamples(); }

    // Audio thread. Two channels, in place.
    void process(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, juce::AudioPlayHead* playHead);

private:
    void delayDry(const juce::AudioBuffer<float>& audio);
    bool runPlugin(const juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi, juce::AudioPlayHead* playHead);

    void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override;
    void handleAsyncUpdate() override;

    const std::unique_ptr<juce::AudioPluginInstance> plugin_;
    const juce::PluginDescription description_;
    const NodePorts ports_;
    const juce::MemoryBlock missingState_;

    std::atomic<bool> bypassed_ { false };
    std::atomic<bool> releaseNotes_ { false };
    double sampleRate_ = 0.0;

    // Audio thread.
    juce::LinearSmoothedValue<float> wet_ { 1.0f };
    juce::AudioBuffer<float> work_;  // the plugin's own channels
    juce::AudioBuffer<float> dry_;   // input, as late as the plugin's output
    juce::AudioBuffer<float> delay_; // ring of the last input samples
    int delayPosition_ = 0;
    juce::MidiBuffer notesOff_;
    juce::MidiBuffer ownMidi_;
    int runOutFrames_ = 0; // left to run on silence after a bypass, so no old tail returns later
};

} // namespace toanjam
