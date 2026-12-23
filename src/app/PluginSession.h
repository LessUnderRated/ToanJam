#pragma once

#include <JuceHeader.h>

#include "plugins/PluginHost.h"

namespace toanjam
{

// Keeps the plugin host's state in a file from one start of the app to the next. Plugins run
// inside the app, so a chain that took it down while starting is left out the next time.
class PluginSession final : private PluginLibrary::Listener,
                            private PluginChain::Listener,
                            private juce::Timer
{
public:
    explicit PluginSession(juce::File file);
    ~PluginSession() override;

    PluginHost& host() { return host_; }

    // Where the chain went if it was left out this time, or no file.
    const juce::File& skippedChain() const { return skippedChain_; }

private:
    void scanFinished() override { save(); }
    void chainChanged() override { startTimer(kSettleMs); }
    void timerCallback() override;
    void restore();
    void save() const;

    static constexpr int kSettleMs = 3000; // without a crash, and the chain counts as safe

    const juce::File file_;
    const juce::File startingMark_; // exists while it is not known whether the chain is safe
    juce::File skippedChain_;
    PluginHost host_;
};

} // namespace toanjam
