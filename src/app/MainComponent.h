#pragma once

#include <JuceHeader.h>

#include "app/AppSettings.h"
#include "app/BottomDock.h"
#include "app/Commands.h"
#include "app/HeaderBar.h"
#include "app/Theme.h"
#include "app/TransportBar.h"
#include "highway/HighwayComponent.h"
#include "library/LibraryComponent.h"
#include "modules/OverviewBar.h"
#include "modules/PanelSettings.h"

namespace toanjam
{

enum class ViewMode { edit, read, highway };

// The window content: owns the document, the audio engine and every view of them.
class MainComponent final : public juce::Component,
                            public juce::MenuBarModel,
                            public juce::ApplicationCommandTarget,
                            public juce::FileDragAndDropTarget,
                            private juce::Timer,
                            private SongDocument::Listener
{
public:
    explicit MainComponent(AppSettings& settings);
    ~MainComponent() override;

    void openFile(const juce::File& file);
    // Runs the action now, or after the user has dealt with unsaved changes.
    void whenSafeToClose(std::function<void()> action);

    std::function<void(const juce::String&)> onTitleChanged;
    std::function<void(bool)> onThemeChanged;

    void paint(juce::Graphics& g) override;
    void resized() override;

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int index, const juce::String& name) override;
    void menuItemSelected(int, int) override {}

    juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands(juce::Array<juce::CommandID>& commands) override;
    void getCommandInfo(juce::CommandID command, juce::ApplicationCommandInfo& info) override;
    bool perform(const InvocationInfo& info) override;

    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    void songReplaced() override;
    void songEdited() override;
    void activeTrackChanged() override;
    void timerCallback() override;

    void setViewMode(ViewMode mode);
    void showLibrary(bool show);
    void updateTitle();
    void chooseFileToOpen();
    void loadArchive(const juce::File& file, const std::string& songKey);
    void setBackingTrack(const juce::File& file);
    void loadBackingTrack(); // after the song may have changed which file it plays
    void finishOpening(std::function<void()> apply, const juce::String& error);
    void showError(const juce::String& title, const juce::String& message);
    void seekByMeasures(int count);
    void setLoopEdge(bool start);
    void stepTrack(int delta);
    void loadPanelSettings();
    void savePanelSettings();
    // Opens the window for a tool, building it the first time; closes it if it is showing.
    void toggleTool(juce::CommandID command);
    std::unique_ptr<juce::Component> makeTool(juce::CommandID command);
    std::unique_ptr<juce::Component> makePreferences();
    void setDarkTheme(bool dark);
    bool isToolShowing(juce::CommandID command) const;
    void insertChord(const ScoreChord& chord);

    AppSettings& settings_;
    Theme theme_;
    SongDocument document_;
    TransportEngine transport_;
    juce::ApplicationCommandManager commands_;
    juce::TooltipWindow tooltips_ { this, 600 };

    HeaderBar header_;
    TransportBar transportBar_;
    juce::SharedResourcePointer<PanelSettings> panelSettings_;
    OverviewBar overview_;
    BottomDock dock_;
    HighwayComponent highway_;
    SongLibrary library_;
    LibraryComponent libraryView_;

    ViewMode viewMode_ = ViewMode::highway;
    juce::ThreadPool loader_ { juce::ThreadPoolOptions {}.withThreadName("Song loader").withNumberOfThreads(1) };
    int openRequest_ = 0; // only the newest request may replace the song
    bool loading_ = false;
    std::string backingPath_; // what the transport has loaded
    std::unique_ptr<juce::FileChooser> chooser_;
    std::map<juce::CommandID, std::unique_ptr<juce::DocumentWindow>> tools_;
};

} // namespace toanjam
