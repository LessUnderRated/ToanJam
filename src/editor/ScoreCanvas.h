#pragma once

#include "editor/EditorController.h"
#include "scoreview/PlaybackMap.h"
#include "scoreview/ScorePainter.h"

namespace toanjam
{

// The scrolling middle of the editor: a measure ruler, the section labels, the active track
// in full and every other track as a strip of its notes. All rows share one time axis.
class ScoreCanvas final : public juce::Component
{
public:
    static constexpr int kRulerHeight = 24;
    static constexpr int kLabelHeight = 22;
    static constexpr int kHeaderHeight = kRulerHeight + kLabelHeight;
    static constexpr int kStripHeight = 34;

    explicit ScoreCanvas(EditorController& controller);

    std::function<void()> onScrolled; // position, range or row heights changed
    std::function<void(juce::Point<int>)> onContextMenu;
    std::function<void(int measure)> onEditLabel;
    std::function<void(float zoom)> onZoom;

    void scoreChanged();     // the score, the active track or the view options changed
    void selectionChanged(); // keeps the cursor in sight
    void updateFrame(double nowSec);

    void setZoom(float zoom);
    float zoom() const { return zoom_; }
    void setNotationVisible(bool visible);
    void setTablatureVisible(bool visible);
    const LayoutOptions& options() const { return options_; }

    juce::Range<double> visibleRange() const;
    std::optional<MusicSpan> visibleMusic() const;
    double contentWidth() const;
    void scrollTo(double left);
    int verticalScroll() const { return verticalScroll_; }
    int contentHeight() const; // of all rows under the header
    void scrollVerticallyTo(int top);
    // Where a track's row is, in this component, scrolled.
    juce::Range<int> rowOf(std::size_t track) const;
    juce::Rectangle<int> cursorArea() const;
    const ScoreLayout& layout() const { return layout_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;

private:
    enum class Zone { none, ruler, labels, score, strip };
    struct Place
    {
        Zone zone = Zone::none;
        std::size_t track = 0;
        int measure = 0;
    };

    Place placeAt(juce::Point<int> point) const;
    float scale() const;
    float toX(float layoutX) const;
    float toLayoutX(float x) const;
    juce::Rectangle<float> activeArea(juce::Rectangle<float> area) const; // layout area to screen
    int measureAt(float x) const;
    juce::Range<int> visibleMeasures() const;
    SongDocument::Cursor cursorAt(const juce::MouseEvent& e) const;
    double maximumScroll() const;
    void reveal(float left, float right, bool centre);

    void paintRuler(juce::Graphics& g);
    void paintLabels(juce::Graphics& g);
    void paintActiveTrack(juce::Graphics& g);
    void paintStrip(juce::Graphics& g, std::size_t track, juce::Rectangle<int> row);
    void paintPlayhead(juce::Graphics& g);
    const juce::Image& tile(int index, float deviceScale);

    EditorController& controller_;
    LayoutOptions options_;
    ScoreLayout layout_;
    float zoom_ = 1.0f;
    double scroll_ = 0.0, scrollTarget_ = 0.0;
    int verticalScroll_ = 0;
    double lastFrameSec_ = 0.0;
    float playheadX_ = -1.0f; // layout units
    int playingMeasure_ = -1;
    bool wasPlaying_ = false;
    std::vector<TickRange> loop_;

    std::map<int, juce::Image> tiles_;
    float tileScale_ = 0.0f;
    Zone dragZone_ = Zone::none;
    int dragMeasure_ = 0;
};

} // namespace toanjam
