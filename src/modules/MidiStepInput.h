#pragma once

#include <functional>
#include <set>
#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

// Turns a MIDI keyboard into step entry: keys held together form one beat, and letting go of
// the last one moves on. Callbacks arrive on the message thread.
class MidiStepInput final : private juce::MidiInputCallback,
                            private juce::AsyncUpdater
{
public:
    ~MidiStepInput() override;

    bool open(const juce::String& deviceIdentifier); // empty closes
    void close();
    bool isOpen() const { return input_ != nullptr; }

    std::function<void(int key)> onKeyDown;
    std::function<void()> onAllKeysUp;

    void handleMessages(const std::vector<juce::MidiMessage>& messages); // message thread

private:
    void handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message) override;
    void handleAsyncUpdate() override;

    std::unique_ptr<juce::MidiInput> input_;
    juce::CriticalSection lock_;
    std::vector<juce::MidiMessage> pending_;
    std::set<int> held_;
};

} // namespace toanjam
