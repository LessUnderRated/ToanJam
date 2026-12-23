#pragma once

#include <map>

#include <JuceHeader.h>

#include "app/AppSettings.h"
#include "app/BottomDock.h"
#include "app/Commands.h"
#include "app/HeaderBar.h"
#include "app/PluginSession.h"
#include "app/RecordingSession.h"
#include "app/SongFiles.h"
#include "app/SongPlayHead.h"
#include "app/Theme.h"
#include "app/TransportBar.h"
#include "editor/EditorComponent.h"
#include "fx/FxSession.h"
#include "fx/PresetMap.h"
#include "highway/HighwayComponent.h"
#include "library/LibraryComponent.h"
#include "modules/MatrixPanel.h"
#include "modules/OverviewBar.h"
#include "modules/PanelSettings.h"
#include "scoreview/ViewerComponent.h"
#include "sheet/SheetComponent.h"

namespace toanjam
{

enum class ViewMode { edit, read, highway, sheet, measure }; // stored by number

// The window content: owns the document, the audio engine and every view of them.
// Split over three files: the window itself, its tool windows, and its commands and menus.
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

    void openFile(const juce::File& file) { files_.open(file); }
    void openLastSong() { files_.openLast(); }
    void whenSafeToClose(std::function<void()> action) { files_.whenSafeToClose(std::move(action)); }

    // The floating window of a tool command, built when first asked for and not yet shown.
    juce::DocumentWindow& toolWindow(juce::CommandID command);

    std::function<void(const juce::String&)> onTitleChanged;
    std::function<void(bool)> onThemeChanged;

    void paint(juce::Graphics& g) override;
    void resized() override;

    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int index, const juce::String& name) override;
    void menuItemSelected(int, int) override {}

    juce::ApplicationCommandTarget* getNextCommandTarget() override { return &editor_.commands(); }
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

    void loadBackingTrack(); // after the song may have changed which file it plays
    void updateTitle();
    void showError(const juce::String& title, const juce::String& message);

    void setViewMode(ViewMode mode);
    void showLibrary(bool show);
    void showHighwayOptions();
    void seekByMeasures(int count);
    void setLoopEdge(bool start);
    void stepTrack(int delta);

    void loadPanelSettings();
    void savePanelSettings();
    void toggleTool(juce::CommandID command);
    std::unique_ptr<juce::Component> makeTool(juce::CommandID command);
    std::unique_ptr<juce::Component> makePreferences();
    void showPluginPreferences();
    bool isToolShowing(juce::CommandID command) const;
    void setDarkTheme(bool dark);
    using juce::Component::setColour;
    void setColour(void (Theme::*set)(juce::Colour), const juce::String& key, juce::Colour colour);
    void applyTheme();
    void insertChord(const ScoreChord& chord);

    AppSettings& settings_;
    Theme theme_;
    SongDocument document_;
    FxSession effects_;
    PresetSwitcher presetSwitcher_ { effects_ };
    SongPlayHead playHead_;
    PluginSession plugins_; // outlives the engine that runs its chain
    TransportEngine transport_;
    juce::ApplicationCommandManager commands_;
    juce::TooltipWindow tooltips_ { this, 600 };
    SongFiles files_;
    RecordingSession recording_;

    HeaderBar header_;
    TransportBar transportBar_;
    juce::SharedResourcePointer<PanelSettings> panelSettings_;
    OverviewBar overview_;
    BottomDock dock_;
    HighwayComponent highway_;
    ViewerComponent viewer_;
    SheetComponent sheet_;
    MatrixPanel measureView_;
    EditorComponent editor_;
    SongLibrary library_;
    LibraryComponent libraryView_;

    ViewMode viewMode_ = ViewMode::highway;
    std::string backingPath_; // what the transport has loaded
    bool wasRecording_ = false;
    std::map<juce::CommandID, std::unique_ptr<juce::DocumentWindow>> tools_;
};

} // namespace toanjam
