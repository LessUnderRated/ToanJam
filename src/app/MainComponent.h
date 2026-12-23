#pragma once

#include <JuceHeader.h>

#include "app/Theme.h"
#include "app/VolumeKnobComponent.h"
#include "audio/TransportEngine.h"
#include "highway/HighwayComponent.h"
#include "ingest/CdlcLoader.h"
#include "song/SongTypes.h"

namespace toanjam
{

enum class ViewMode
{
    edit,
    view,
    highway3d
};

class MainComponent final : public juce::Component,
                            public juce::MenuBarModel,
                            public juce::FileDragAndDropTarget,
                            public juce::Timer
{
public:
    explicit MainComponent(juce::File initialSong = {});
    ~MainComponent() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int topLevelMenuIndex, const juce::String& menuName) override;
    void menuItemSelected(int menuItemID, int topLevelMenuIndex) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;
    void timerCallback() override;
    bool keyPressed(const juce::KeyPress& key) override;
    void visibilityChanged() override;

    void loadSongFile(const juce::File& file);
    void startHighwayScan();
    void startHighwayLivePlay();

private:
    class StubPanel final : public juce::Component
    {
    public:
        explicit StubPanel(const juce::String& title);
        void paint(juce::Graphics& g) override;

    private:
        juce::String title_;
    };

    class TimeReadout final : public juce::Component
    {
    public:
        void setElapsedSec(double seconds);
        void paint(juce::Graphics& g) override;

    private:
        juce::String text_ { "0:00.0" };
    };

    void loadFixtureSong();
    void applySong(const Song& song, const juce::String& statusMessage = {});
    void refreshTrackBox();
    void setActiveTrack(std::size_t index);
    void updateGhostButton();
    void setViewMode(ViewMode mode);
    void setBottomPage(int pageId);
    void rebuildExtraKnobs();
    void updateTimeDisplay();
    void showStubMessage(const juce::String& feature);
    void initSessionSettings();
    void loadSessionSettings();
    void persistSessionSettings();

    Theme theme_;
    TransportEngine transport_;
    Song song_;
    std::size_t activeTrackIndex_ = 0;

    juce::Label titleLabel_ { {}, "ToanJam" };
    juce::TextButton openButton_ { "Open" };
    juce::ComboBox trackBox_;
    juce::TextButton ghostButton_ { "Ghost" };
    juce::Label timeSigLabel_ { {}, "4/4" };
    juce::Label bpmLabel_ { {}, "122" };
    TimeReadout timeReadout_;
    juce::Slider levelSlider_;
    juce::TextButton editModeButton_ { "Edit" };
    juce::TextButton viewModeButton_ { "View" };
    juce::TextButton highwayModeButton_ { "3D" };

    HighwayComponent highway_;
    StubPanel editStub_ { "Editor" };
    StubPanel viewStub_ { "Viewer" };
    juce::Component centerStack_;

    juce::Slider seekSlider_;
    juce::TextButton startButton_ { "|<" };
    juce::TextButton rewindButton_ { "<<" };
    juce::TextButton playButton_ { "Play" };
    juce::TextButton forwardButton_ { ">>" };
    juce::TextButton endButton_ { ">|" };
    juce::ToggleButton loopButton_ { "Loop" };
    juce::ComboBox rateBox_;
    juce::ToggleButton metronomeButton_ { "Metro" };
    juce::ToggleButton countInButton_ { "Count" };
    juce::TextButton recordButton_ { "Rec" };

    VolumeKnobComponent volumeKnob_;
    VolumeKnobComponent gridOpacityKnob_ { "GRID", false };
    VolumeKnobComponent numberOpacityKnob_ { "NUM", false };
    VolumeKnobComponent stringOpacityKnob_ { "STRING", false };
    juce::Component bottomPanel_;
    juce::ComboBox bottomPanelSelector_;
    StubPanel mixerStub_ { "Mixer" };
    std::vector<std::unique_ptr<VolumeKnobComponent>> extraKnobs_;
    StubPanel scoreStub_ { "Score" };
    StubPanel timelineStub_ { "Timeline" };
    StubPanel pluginStub_ { "Plugins" };

    ViewMode viewMode_ = ViewMode::highway3d;
    bool scrubbing_ = false;
    bool resumeAfterScrub_ = false;
    bool highwayScan_ = false;
    bool highwayLivePlay_ = false;
    double scanPosSec_ = 0.0;
    double livePlayUntilMs_ = 0.0;
    juce::ApplicationProperties appProperties_;
};

} // namespace toanjam
