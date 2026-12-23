#pragma once

#include <functional>
#include <memory>

#include <JuceHeader.h>

#include "app/Icons.h"
#include "modules/VisibleTimer.h"
#include "plugins/ChainCanvas.h"
#include "plugins/ChainStrip.h"
#include "plugins/PluginHost.h"
#include "plugins/PluginWindows.h"

namespace toanjam
{

// The plugin host's page in the bottom dock: levels at both ends, the wiring between them, and
// a row of tools above it.
class PluginHostPanel final : public juce::Component
{
public:
    // shortcuts gets keys pressed in plugin windows. The host has to outlive the panel.
    explicit PluginHostPanel(PluginHost& host, juce::KeyListener* shortcuts = nullptr);
    ~PluginHostPanel() override;

    // Opens the page with the PluginManager. Until it is set there is no button for it.
    void setManagePluginsAction(std::function<void()> action);

    ChainCanvas& canvas() { return canvas_; }
    void advance(double elapsedSec); // meters and readouts; the panel does this itself on screen

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    void fillMidiBox();
    void addPlugin(juce::Rectangle<int> screenArea, std::optional<ChainWire> into);
    void openChain();
    void saveChain();
    void complain(const juce::String& title, const juce::String& problem);

    PluginHost& host_;
    ChainStrip input_;
    ChainStrip output_;
    ChainCanvas canvas_;
    PluginWindows windows_;

    juce::Label midiLabel_ { {}, "MIDI" };
    juce::ComboBox midiBox_;
    juce::Array<juce::MidiDeviceInfo> midiDevices_;
    juce::String shownMidiInput_;
    juce::MidiDeviceListConnection midiList_;
    juce::TextButton add_ { "Add plugin" };
    IconButton open_ { Icon::open, "Open a chain" };
    IconButton save_ { Icon::save, "Save this chain" };
    juce::TextButton manage_ { "Manage plugins" };
    juce::Label latency_;
    std::unique_ptr<juce::FileChooser> chooser_;

    double lastFrameSec_ = 0.0;
    double midiLitSec_ = 0.0;
    VisibleTimer timer_;
};

} // namespace toanjam
