#include "modules/MidiStepInput.h"

namespace toanjam
{

MidiStepInput::~MidiStepInput()
{
    close();
}

bool MidiStepInput::open(const juce::String& deviceIdentifier)
{
    close();
    if (deviceIdentifier.isEmpty())
        return true;
    input_ = juce::MidiInput::openDevice(deviceIdentifier, this);
    if (input_ != nullptr)
        input_->start();
    return input_ != nullptr;
}

void MidiStepInput::close()
{
    input_.reset();
    cancelPendingUpdate();
    pending_.clear();
    held_.clear();
}

void MidiStepInput::handleIncomingMidiMessage(juce::MidiInput*, const juce::MidiMessage& message)
{
    if (!message.isNoteOnOrOff())
        return;
    {
        const juce::ScopedLock lock(lock_);
        pending_.push_back(message);
    }
    triggerAsyncUpdate();
}

void MidiStepInput::handleAsyncUpdate()
{
    std::vector<juce::MidiMessage> messages;
    {
        const juce::ScopedLock lock(lock_);
        messages.swap(pending_);
    }
    handleMessages(messages);
}

void MidiStepInput::handleMessages(const std::vector<juce::MidiMessage>& messages)
{
    for (const auto& message : messages)
    {
        const auto key = message.getNoteNumber();
        if (message.isNoteOn())
        {
            if (held_.insert(key).second && onKeyDown)
                onKeyDown(key);
        }
        else if (message.isNoteOff() && held_.erase(key) > 0 && held_.empty() && onAllKeysUp)
        {
            onAllKeysUp();
        }
    }
}

} // namespace toanjam
