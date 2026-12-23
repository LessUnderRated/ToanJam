#pragma once

#include <memory>

#include <JuceHeader.h>

#include "plugins/PluginChain.h"
#include "plugins/PluginLibrary.h"

namespace toanjam
{

// The plugin host without its looks: the chain for the audio engine, the plugins to choose
// from, and the MIDI device that plays them. Outlives the panels that show it.
class PluginHost final : private PluginLibrary::Listener,
                         private juce::MidiInputCallback
{
public:
    explicit PluginHost(std::unique_ptr<PluginLibrary> library = std::make_unique<PluginLibrary>());
    ~PluginHost() override;

    const std::shared_ptr<PluginChain>& chain() const { return chain_; } // for TransportEngine::setInsert
    PluginLibrary& library() { return *library_; }

    // Opens a plugin and adds it to the chain. Returns its id, or 0 and says what went wrong.
    int addPlugin(const juce::PluginDescription& plugin, std::optional<PluginChain::Wire> into, juce::String& problem);

    // An identifier from juce::MidiInput; empty for none. A device that is not plugged in is
    // remembered and opened when it appears.
    void setMidiInput(const juce::String& identifier, const juce::String& name);
    const juce::String& midiInput() const { return midiInput_; }
    const juce::String& midiInputName() const { return midiInputName_; }
    bool isMidiInputOpen() const { return device_ != nullptr; }

    // Settings: the known plugins, the chain and the MIDI device.
    std::unique_ptr<juce::XmlElement> saveState() const;
    void restoreState(const juce::XmlElement& state);

    // A chain in a file of its own. Both return an error, or nothing.
    juce::String saveChain(const juce::File& file) const;
    juce::String loadChain(const juce::File& file);

private:
    void scanFinished() override;
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override { chain_->pushMidi(message); }
    void openMidiInput();
    PluginChain::Loader loader() const;

    const std::unique_ptr<PluginLibrary> library_;
    const std::shared_ptr<PluginChain> chain_;
    juce::String midiInput_;
    juce::String midiInputName_;
    std::unique_ptr<juce::MidiInput> device_;
    juce::MidiDeviceListConnection deviceList_;
};

} // namespace toanjam
