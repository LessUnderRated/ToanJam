#pragma once

#include "modules/AudioSync.h"
#include "modules/ModulePanel.h"
#include "modules/PanelToolbar.h"
#include "modules/TimeAxis.h"

namespace toanjam
{

// The song against time: backing waveform, bars, beats, sections, the active track's notes
// and the loop. Click to seek, drag to loop, wheel to zoom. In align mode the barlines can
// be dragged onto the recording.
class TimelinePanel final : public ModulePanel,
                            private juce::ScrollBar::Listener
{
public:
    TimelinePanel(SongDocument& document, TransportEngine& transport);
    ~TimelinePanel() override;

    void setAligning(bool aligning);
    TimeAxis& axis() { return axis_; } // horizontal positions start at the panel's left edge

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& event, float scaleFactor) override;

private:
    enum class Grip { none, press, loopStart, loopEnd, loopNew, barline };
    struct NoteBar
    {
        float startSec;
        float endSec;
        float height; // 0 = lowest pitch of the track, 1 = highest
    };
    struct Lanes
    {
        juce::Rectangle<int> sections, bars, wave, seconds;
    };
    class Waveform;

    void contentChanged() override;
    void playbackMoved(double positionSec, bool playing) override;
    void scrollBarMoved(juce::ScrollBar*, double start) override;
    void axisChanged();
    void loadWaveform();
    void collectNotes();
    void stepBeat(int direction);
    void tap();
    void useTaps();
    void updateTapReadout();
    void setLoop(double from, double to);
    void repaintAround(float x);

    double snapped(double timeSec, const juce::ModifierKeys& mods) const;
    int barlineNear(float x) const; // index into the played timeline, -1 = none
    Grip loopEdgeNear(float x) const;

    void drawGrid(juce::Graphics& g) const;
    void drawNotes(juce::Graphics& g) const;
    void drawLoop(juce::Graphics& g) const;
    void drawSections(juce::Graphics& g) const;
    void drawBarNumbers(juce::Graphics& g) const;
    void drawSeconds(juce::Graphics& g) const;
    void drawPlayhead(juce::Graphics& g) const;

    PanelToolbar toolbar_;
    juce::ToggleButton showWave_ { "Waveform" };
    juce::ToggleButton showNotes_ { "Notes" };
    juce::ToggleButton showBeats_ { "Beats" };
    juce::ToggleButton align_ { "Align" };
    juce::Label zoomLabel_ { {}, "Zoom" };
    juce::Slider zoom_;

    juce::Component alignRow_;
    juce::Label alignHint_;
    juce::TextButton tapButton_ { "Tap" };
    juce::Label tapReadout_;
    juce::TextButton useTapsButton_ { "Use tempo" };
    juce::TextButton clearPinsButton_ { "Clear pins" };
    TapTempo taps_;
    int tapMeasure_ = 0;

    juce::ScrollBar scrollBar_ { false };
    std::unique_ptr<Waveform> waveform_;
    TimeAxis axis_;
    Lanes lanes_;
    bool fitted_ = false;
    std::vector<NoteBar> noteBars_;

    Grip grip_ = Grip::none;
    double anchorSec_ = 0.0;
    int draggedBar_ = -1;
    double draggedBarSec_ = 0.0;
    int hoverBar_ = -1;
    juce::String mergeId_;
    int dragCount_ = 0;
    float playheadX_ = 0.0f;
    LoopRegion shownLoop_;
};

} // namespace toanjam
