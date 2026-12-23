#pragma once

#include <JuceHeader.h>

#include "app/Icons.h"
#include "app/PlaybackDisplay.h"

namespace toanjam
{

// Top toolbar: files, song title, track choice, position readout, level, display mode.
class HeaderBar final : public juce::Component
{
public:
    HeaderBar(SongDocument& document, TransportEngine& transport, juce::ApplicationCommandManager& commands);
    ~HeaderBar() override;

    void refreshSong();   // title and track list
    void update();        // meter and readout; call from the UI timer
    juce::Rectangle<int> optionsButtonOnScreen() const { return optionsButton_.getScreenBounds(); }

    void paint(juce::Graphics& g) override;
    void resized() override;

private:
    class LevelControl;

    SongDocument& document_;
    std::vector<std::unique_ptr<IconButton>> fileButtons_;
    std::vector<std::unique_ptr<IconButton>> modeButtons_;
    IconButton optionsButton_ { Icon::settings, "3D options" };
    juce::Label title_;
    juce::Label artist_;
    juce::ComboBox trackBox_;
    PlaybackDisplay display_;
    std::unique_ptr<LevelControl> level_;
};

} // namespace toanjam
