#pragma once

#include "modules/ModulePanel.h"
#include "modules/PanelToolbar.h"
#include "scoreview/PlaybackMap.h"

namespace toanjam
{

// One measure as a piano roll: the cursor's measure, or the one playing. Click to add a note,
// drag it to move, drag its right edge to resize, double click or press Delete to remove.
class MatrixPanel final : public ModulePanel, private juce::ScrollBar::Listener
{
public:
    MatrixPanel(SongDocument& document, TransportEngine& transport);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;
    void mouseDoubleClick(const juce::MouseEvent& event) override;
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed(const juce::KeyPress& key) override;

    MusicSpan visibleMusic() const { return { { measure_, 0 }, { measure_, header().ticks() } }; }

    // Grid positions, for tests and hit testing.
    juce::Point<float> pointFor(int tick, int pitch) const; // left edge, middle of the row
    int tickAt(float x) const;
    std::optional<int> pitchAt(float y) const;

private:
    enum class Grip { none, create, move, resize };
    struct Drag
    {
        Grip grip = Grip::none;
        VoiceNote note;                // as it was when the drag began
        std::vector<VoiceNote> others; // the rest of the voice then
        Voice voice;
        int grabTick = 0;
        juce::String mergeId;
    };

    void contentChanged() override;
    void playbackMoved(double positionSec, bool playing) override;
    void scrollBarMoved(juce::ScrollBar*, double) override { repaint(); }

    const TrackMeasure* shownMeasure() const;
    const MeasureHeader& header() const;
    void showMeasure(int measure);
    void updateRows();
    void scrollToNotes();
    juce::Rectangle<int> gridArea() const;
    juce::Rectangle<float> noteArea(const VoiceNote& note) const;
    int snapTicks() const;
    float fontSize() const; // writing grows with the rows
    std::optional<std::size_t> noteAt(juce::Point<float> point) const;
    bool onRightEdge(const VoiceNote& note, float x) const;
    void beginDrag(Grip grip, const VoiceNote& note, std::vector<VoiceNote> others, int grabTick);
    bool putNote(VoiceNote note, const juce::String& name); // at its new place, on a string that can play it
    void deleteNote(const VoiceNote& note);
    void selectBeatAt(int tick);

    void drawRows(juce::Graphics& g, juce::Rectangle<int> grid) const;
    void drawNotes(juce::Graphics& g) const;
    void drawRuler(juce::Graphics& g, juce::Rectangle<int> grid) const;

    PanelToolbar toolbar_;
    juce::ScrollBar scrollBar_ { true };
    int measure_ = 0;
    int voice_ = 0;
    float rowHeight_ = 15.0f;
    std::vector<int> rows_; // pitches or drum keys, top to bottom
    std::vector<VoiceNote> notes_;
    std::vector<VoiceNote> otherVoice_;
    std::optional<VoiceNote> selected_;
    std::optional<std::size_t> scrolledTrack_;
    Drag drag_;
    int dragCount_ = 0;
    float playheadX_ = -1.0f;
    std::optional<double> restingSec_ { 0.0 }; // where the playhead was last seen standing still
};

} // namespace toanjam
