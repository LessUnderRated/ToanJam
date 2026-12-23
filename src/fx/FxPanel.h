#pragma once

#include "fx/FxChainStrip.h"
#include "fx/FxModuleEditor.h"
#include "fx/FxPresetBar.h"
#include "fx/FxSongParts.h"
#include "modules/LevelMeter.h"
#include "modules/ModulePanel.h"

namespace toanjam
{

// Bottom panel for the guitar's effects: presets on top, the chain below with its meters at
// either end, and the controls of the selected module. Page Up and Page Down step through
// the presets, Ctrl+F searches them. Preset files and impulse responses can be dropped on it.
class FxPanel final : public ModulePanel, public juce::FileDragAndDropTarget
{
public:
    FxPanel(FxSession& session, PresetSwitcher& switcher, SongDocument& document, TransportEngine& transport);
    ~FxPanel() override;

    void select(FxModule module) { strip_.select(module); }

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;
    bool isInterestedInFileDrag(const juce::StringArray& files) override;
    void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
    // ModulePanel is a listener of its own already.
    struct SessionListener final : juce::ChangeListener
    {
        explicit SessionListener(FxPanel& owner) : panel(owner) {}
        void changeListenerCallback(juce::ChangeBroadcaster*) override { panel.refresh(); }
        FxPanel& panel;
    };

    void playbackMoved(double, bool) override {}
    void frame() override;
    void refresh();
    void loadImpulse(const juce::File& file);

    FxSession& session_;
    PresetSwitcher& switcher_;
    SessionListener sessionListener_ { *this };
    FxPresetBar bar_;
    FxChainStrip strip_;
    FxModuleEditor editor_;
    LevelMeter inputMeter_;
    std::array<LevelMeter, 2> outputMeters_;
    std::unique_ptr<juce::FileChooser> chooser_;
    std::size_t shownParts_ = 0;
    double lastFrameSec_ = 0.0;
    double clippedSec_ = -100.0; // when the input last clipped
    // As the pictures show them: they fall more gently than the meters.
    float inputPeak_ = 0.0f;
    std::array<float, 2> outputPeak_ {};
};

} // namespace toanjam
