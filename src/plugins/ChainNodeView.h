#pragma once

#include <functional>

#include <JuceHeader.h>

#include "app/Icons.h"
#include "plugins/ChainPins.h"

namespace toanjam
{

// One plugin on the canvas: its name, a switch that bypasses it, and buttons for its controls
// and its menu.
class ChainNodeView final : public PinBoard,
                            public juce::SettableTooltipClient
{
public:
    static constexpr int kWidth = 156;
    static constexpr int kHeight = 52;

    explicit ChainNodeView(const PluginChain::NodeInfo& info);

    std::function<void()> onOpen;
    std::function<void(bool bypassed)> onBypass;
    std::function<void()> onMenu;

    void show(const PluginChain::NodeInfo& info);
    const PluginChain::NodeInfo& info() const { return info_; }
    void setSelected(bool selected);

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void placePins();

    PluginChain::NodeInfo info_;
    bool selected_ = false;
    juce::ToggleButton power_;
    IconButton open_ { Icon::recordSettings, "Open the plugin's controls" };
    std::unique_ptr<juce::Button> menu_;
};

} // namespace toanjam
