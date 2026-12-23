#pragma once

#include "audio/TransportEngine.h"
#include "scoreview/PlaybackMap.h"
#include "scoreview/SystemImages.h"
#include "song/SongDocument.h"

namespace toanjam
{

// Read-only pages of the active track. Follows playback, seeks on a click and loops a
// region that is dragged across the music.
class ViewerComponent final : public juce::Component,
                              private SongDocument::Listener,
                              private juce::ScrollBar::Listener
{
public:
    ViewerComponent(SongDocument& document, TransportEngine& transport);
    ~ViewerComponent() override;

    void setZoom(float zoom); // 1 = 100 %
    float zoom() const { return zoom_; }
    void setNotationVisible(bool visible);
    void setTablatureVisible(bool visible);
    void setRhythmVisible(bool visible); // stems under the tab while notation is hidden
    const LayoutOptions& options() const { return options_; }
    void setFollowing(bool follow);
    bool isFollowing() const { return following_; }

    // Moves the cursor and scrolls; runs on every display refresh.
    void updateFrame(double nowSec);
    std::optional<MusicSpan> visibleMusic() const; // the lines of which most can be seen
    float scrollPosition() const { return static_cast<float>(scroll_); }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void visibilityChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;

private:
    struct ScoreRegion
    {
        ScorePosition start, end;
    };

    void songReplaced() override;
    void songEdited() override;
    void activeTrackChanged() override;
    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;

    void changeOptions(LayoutOptions options);
    void refreshToolbar();
    void invalidateLayout();
    void updateLayout();
    juce::Rectangle<int> pageArea() const;
    float scale() const; // pixels per staff space
    juce::Point<float> pageOrigin() const;
    juce::Rectangle<float> toScreen(juce::Rectangle<float> area) const;
    double maximumScroll() const;
    void setScroll(double position);
    void userScrolled();
    void revealMeasure(int measure, bool immediately);
    std::optional<ScoreRegion> beatAt(juce::Point<float> point) const;
    void paintHeader(juce::Graphics& g);
    void repaintMarks(const std::vector<TickRange>& ranges);

    SongDocument& document_;
    TransportEngine& transport_;
    LayoutOptions options_;
    ScoreLayout layout_;
    SystemImages images_;
    bool layoutValid_ = false;

    juce::ComboBox trackBox_;
    juce::TextButton notationButton_ { "Notation" }, tabButton_ { "Tab" }, rhythmButton_ { "Rhythm" },
        followButton_ { "Follow" };
    juce::TextButton zoomOut_ { "-" }, zoomLabel_ { "100%" }, zoomIn_ { "+" };
    juce::ScrollBar scrollBar_ { true };

    float zoom_ = 1.0f;
    bool following_ = true;
    double scroll_ = 0.0;
    double scrollTarget_ = 0.0;
    double lastFrameSec_ = 0.0;
    double followAgainSec_ = 0.0; // playback leaves the page alone until then
    int followedSystem_ = -1;
    TickRange onset_ { -1 };      // the beat being played
    std::vector<TickRange> loop_;

    std::optional<ScoreRegion> dragAnchor_; // the beat the mouse went down on
    std::optional<ScoreRegion> dragged_;
    juce::VBlankAttachment vblank_;
};

} // namespace toanjam
