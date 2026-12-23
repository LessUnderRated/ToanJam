#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <JuceHeader.h>

#include "plugins/ChainPlan.h"
#include "plugins/MidiInbox.h"
#include "plugins/PluginNode.h"

namespace toanjam
{

// A stereo processor made of plugins and the wires between them.
//
// Everything but processBlock, pushMidi and the peak readers belongs to the message thread.
// prepareToPlay and releaseResources may also come from a device thread. Plugins must be prepared
// on the message thread, so the chain is silent until that has caught up.
// Changes to the wiring show in nodes() and wires() at once. The sound follows a few
// milliseconds later: the output fades out, the new wiring takes over, and it fades in again.
class PluginChain final : public juce::AudioProcessor,
                          private juce::Timer,
                          private juce::AsyncUpdater
{
public:
    // The two ends of the chain, next to the ids of the plugins.
    static constexpr int kInput = 1;
    static constexpr int kOutput = 2;

    static constexpr int kMidi = kMidiChannel;
    using Pin = ChainPin;
    using Wire = ChainWire;

    // Positions are in pixels at full size; y runs from the middle of the view.
    static constexpr int kColumnWidth = 196;
    static constexpr int kRowHeight = 66;

    struct NodeInfo
    {
        int id = 0;
        juce::String name;
        juce::String maker;
        juce::String problem; // why a missing plugin did not load
        NodePorts ports;
        bool missing = false;
        bool bypassed = false;
        juce::Point<float> position;
    };

    class Listener
    {
    public:
        virtual ~Listener() = default;
        virtual void chainChanged() {}
        virtual void pluginAboutToGo(int /*id*/) {} // close its windows now
    };

    // Makes the plugin for a description, or returns null and says why.
    using Loader = std::function<std::unique_ptr<juce::AudioPluginInstance>(
        const juce::PluginDescription& description, double sampleRate, int blockSize, juce::String& problem)>;

    PluginChain();
    ~PluginChain() override;

    void addListener(Listener* listener) { listeners_.add(listener); }
    void removeListener(Listener* listener) { listeners_.remove(listener); }

    // ---- Plugins

    // Puts a plugin at the end of the chain, or between two connected nodes. Returns its id.
    int add(std::unique_ptr<juce::AudioPluginInstance> plugin, std::optional<Wire> into = std::nullopt);
    void remove(int id); // what it was fed goes on to where it led
    void clear();
    void move(int id, juce::Point<float> position);
    void arrange(); // tidy columns in the order of the signal
    void setBypassed(int id, bool bypassed);

    std::vector<NodeInfo> nodes() const;
    juce::AudioPluginInstance* plugin(int id) const;

    // ---- Wires
    bool canConnect(const Wire& wire) const; // false for loops and for wires already there
    bool connect(const Wire& wire);
    bool connect(int from, int to, bool midi); // both audio sides, or MIDI
    bool disconnect(const Wire& wire);
    const std::vector<Wire>& wires() const { return wires_; }

    // ---- Levels: linear gains, and the highest peak since the last call
    void setInputGain(float gain) { inputGain_ = gain; }
    float getInputGain() const { return inputGain_; }
    void setOutputGain(float gain) { outputGain_ = gain; }
    float getOutputGain() const { return outputGain_; }
    void setMuted(bool muted) { muted_ = muted; }
    bool isMuted() const { return muted_; }
    float consumeInputPeak(int side) { return inputPeaks_[static_cast<std::size_t>(side)].exchange(0.0f); }
    float consumeOutputPeak(int side) { return outputPeaks_[static_cast<std::size_t>(side)].exchange(0.0f); }

    // ---- MIDI from a device or a keyboard on screen; any thread but the audio thread
    void pushMidi(const juce::MidiMessage& message) { inbox_.push(message); }
    bool consumeMidiActivity() { return inbox_.consumeActivity(); }
    void releaseNotes(); // ends every held note; message thread

    // ---- Saving
    juce::ValueTree save() const;
    // Replaces the chain. Plugins the loader cannot make stay as placeholders with their settings.
    void restore(const juce::ValueTree& tree, const Loader& loader);
    int restoreMissing(const Loader& loader); // returns how many came back
    bool hasMissing() const;
    static bool isChain(const juce::ValueTree& tree);

    // What new plugins should be opened for.
    double preparedRate() const { return sampleRate_; }
    int preparedFrames() const { return maximumFrames_; }

    // ---- AudioProcessor
    const juce::String getName() const override { return "Plugin host"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    void prepareToPlay(double sampleRate, int maximumFrames) override;
    void releaseResources() override;
    void setNonRealtime(bool offline) noexcept override;
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {} // see save() and restore()
    void setStateInformation(const void*, int) override {}

private:
    struct Node
    {
        int id = 0;
        std::shared_ptr<PluginNode> plugin;
        juce::Point<float> position;
        juce::String problem;
    };
    enum class Gate { open, closing, closed };

    Node* find(int id);
    const Node* find(int id) const;
    int insert(std::shared_ptr<PluginNode> plugin, juce::Point<float> position);
    void discardAll();
    void connectEnds(); // input straight to output
    std::shared_ptr<PluginNode> makeNode(const juce::PluginDescription& description, NodePorts ports,
                                         const juce::MemoryBlock& state, const Loader& loader, juce::String& problem) const;

    // These leave the sound for commit().
    bool link(const Wire& wire);
    bool unlink(const Wire& wire);
    void wireToEnd(int id, NodePorts ports);
    void wireBetween(int id, NodePorts ports, int from, int to);

    NodePorts portsOf(int id) const;
    bool feeds(int from, int to) const; // directly or through others
    std::vector<int> sourcesOf(const Pin& pin) const;
    bool isTaken(juce::Point<float> place) const;
    juce::Point<float> placeAfter(const std::vector<int>& sources) const;
    void makeRoom(juce::Point<float> place);

    void commit(); // brings the sound in line with the wiring
    void finishCommit();
    void installPlan();
    void timerCallback() override;
    void handleAsyncUpdate() override { followHost(); }
    void followHost(); // prepares or releases the plugins, as the host last asked
    bool isAudioRunning() const;
    void processChunk(juce::AudioBuffer<float>& audio, const juce::MidiBuffer& midi, int start);

    std::vector<Node> nodes_;
    std::vector<Wire> wires_;
    juce::ListenerList<Listener> listeners_;
    int lastId_ = 9;
    bool prepared_ = false;
    double sampleRate_ = 44100.0; // what the plugins are prepared for
    int maximumFrames_ = 512;
    juce::uint32 commitTimeMs_ = 0;

    // What the host asked for; no frames after releaseResources.
    std::atomic<double> hostRate_ { 0.0 };
    std::atomic<int> hostFrames_ { 0 };
    std::atomic<bool> ready_ { false }; // the plan fits what the host asked for

    std::atomic<Gate> gate_ { Gate::open };
    std::atomic<int> settleFrames_ { 0 }; // how long new wiring needs until all delays are filled
    std::atomic<juce::uint32> lastBlockMs_ { 0 };
    std::atomic<float> inputGain_ { 1.0f };
    std::atomic<float> outputGain_ { 1.0f };
    std::atomic<bool> muted_ { false };
    std::array<std::atomic<float>, 2> inputPeaks_ {};
    std::array<std::atomic<float>, 2> outputPeaks_ {};
    MidiInbox inbox_;

    // What the audio thread runs. It only ever tries the lock, and is silent if it fails.
    juce::SpinLock planLock_;
    std::unique_ptr<ChainPlan> plan_;

    // Audio thread.
    juce::LinearSmoothedValue<float> inputRamp_ { 1.0f };
    juce::LinearSmoothedValue<float> outputRamp_ { 1.0f };
    juce::LinearSmoothedValue<float> gateRamp_ { 1.0f };
    juce::MidiBuffer midi_;
    int settleLeft_ = 0;
};

} // namespace toanjam
