#pragma once

#include <map>
#include <memory>

#include <JuceHeader.h>

#include "plugins/PluginChain.h"

namespace toanjam
{

// The windows plugins show their controls in, one for each plugin. A window goes before its
// plugin does, and comes back where it was.
class PluginWindows final : private PluginChain::Listener
{
public:
    // The windows belong to the one that holds owner, and stay above it. shortcuts gets the keys
    // plugins have no use for, so that playback keys go on working.
    PluginWindows(PluginChain& chain, juce::Component& owner, juce::KeyListener* shortcuts);
    ~PluginWindows() override;

    // Opens a plugin's own editor, or plain sliders if that is wanted or all there is.
    void open(int id, bool plain = false);
    void close(int id);
    bool isOpen(int id) const { return windows_.find(id) != windows_.end(); }

private:
    class Window;

    void pluginAboutToGo(int id) override;

    PluginChain& chain_;
    juce::Component& owner_;
    juce::KeyListener* const shortcuts_;
    std::map<int, std::unique_ptr<Window>> windows_;
    std::map<int, juce::Point<int>> places_;
};

} // namespace toanjam
