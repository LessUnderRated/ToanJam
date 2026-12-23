#pragma once

#include "modules/ModulePanel.h"
#include "modules/PanelToolbar.h"
#include "scoreview/PlaybackMap.h"

namespace toanjam
{

// The track as a piano roll: one measure at a time, the cursor's or the one playing, or all of
// them side by side, gliding past the playhead. Click to add a note, drag it to move, drag its
// right edge to resize, double click or press Delete to remove. Ctrl and the wheel zoom, or the
// view fits itself to the notes that are playing.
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

    void setContinuous(bool continuous);
    bool isContinuous() const { return continuous_; }
    void setAutoFit(bool fit); // while playing, zoom and scroll so that every note in sight fits
    bool isAutoFit() const { return autoFit_; }
    void setZoom(float zoom);
    float zoom() const { return zoom_; }
    MusicSpan visibleMusic() const;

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
    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;

    const TrackMeasure* shownMeasure() const;
    const MeasureHeader& header() const { return headerOf(measure_); }
    const MeasureHeader& headerOf(int measure) const;
    void showMeasure(int measure);
    void loadMeasure(int measure); // without moving the view

    // Side by side: places along the whole score, in ticks from its start.
    double pixelsPerTick() const;
    double ticksInView() const;
    double viewStart() const;
    void setViewStart(double tick);
    void reveal(int measure);
    void glide(double now, double elapsedSec);
    bool fitRows(double elapsedSec); // true if the view changed
    void fitTime(double now, double elapsedSec);
    void placeRows(float height); // at this height, and tells the scroll bar
    void easeRows(double elapsedSec);
    float xOf(int measure, int tick) const;
    int measureAt(float x) const;
    juce::Range<int> measuresInView() const; // the end is included
    const std::vector<VoiceNote>& notesOf(int measure, bool otherVoice) const;
    void updateRows();
    void scrollToNotes();
    juce::Rectangle<int> gridArea() const;
    juce::Rectangle<float> noteArea(const VoiceNote& note) const { return noteArea(note, measure_); }
    juce::Rectangle<float> noteArea(const VoiceNote& note, int measure) const;
    int snapTicks() const;
    float fontSize() const; // writing grows with the rows
    std::optional<std::size_t> noteAt(juce::Point<float> point, int measure) const;
    bool onRightEdge(juce::Rectangle<float> area, float x) const;
    void beginDrag(Grip grip, const VoiceNote& note, std::vector<VoiceNote> others, int grabTick);
    bool putNote(VoiceNote note, const juce::String& name); // at its new place, on a string that can play it
    void deleteNote(const VoiceNote& note);
    void selectBeatAt(int tick);

    void drawGrid(juce::Graphics& g, juce::Rectangle<int> grid, int measure) const;
    void drawRows(juce::Graphics& g, juce::Rectangle<int> grid) const;
    void drawNotes(juce::Graphics& g, int measure) const;
    void drawRuler(juce::Graphics& g, juce::Rectangle<int> grid) const;

    PanelToolbar toolbar_;
    juce::ToggleButton continuousButton_ { "Continuous" };
    juce::ToggleButton fitButton_ { "Auto fit" };
    juce::ScrollBar scrollBar_ { true };
    juce::ScrollBar timeBar_ { false };
    int measure_ = 0;
    int voice_ = 0;
    float rowHeight_ = 15.0f;
    std::vector<int> rows_; // pitches or drum keys, top to bottom
    std::vector<VoiceNote> notes_;
    std::vector<VoiceNote> otherVoice_;
    std::optional<VoiceNote> selected_;

    struct BarNotes
    {
        std::vector<VoiceNote> notes, otherVoice;
    };
    bool continuous_ = false;
    float zoom_ = 1.0f;

    // The view that fits, which takes the place of zoom_ once playback has set it.
    struct Fit
    {
        double rowHeight = 0.0; // pixels
        double centre = 0.0;    // in rows
        double quarter = 0.0;   // pixels
    };
    bool autoFit_ = false;
    Fit fit_;       // as shown; no quarter = not in use yet
    Fit fitTarget_; // where it is heading
    std::vector<int> starts_;    // of every measure, and the end of the last
    std::vector<BarNotes> bars_; // of the active track
    double viewStart_ = 0.0;
    double rowsTarget_ = 0.0;
    double lastFrameMs_ = 0.0;
    // After the user scrolls one way, playback leaves that direction alone until then.
    double followAgainMs_ = 0.0;
    double followRowsAgainMs_ = 0.0;
    bool pressed_ = false; // the view stays put under the mouse
    std::optional<std::size_t> scrolledTrack_;
    Drag drag_;
    int dragCount_ = 0;
    float playheadX_ = -1.0f;
    std::optional<double> restingSec_ { 0.0 }; // where the playhead was last seen standing still
    juce::VBlankAttachment vblank_;
};

} // namespace toanjam
