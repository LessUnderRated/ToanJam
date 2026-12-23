#pragma once

#include <memory>
#include <optional>
#include <vector>

#include "audio/TransportEngine.h"
#include "modules/PanelSettings.h"
#include "scoreview/PlaybackMap.h"
#include "scoreview/SystemImages.h"
#include "sheet/PlaySheet.h"
#include "song/SongDocument.h"

namespace toanjam
{

// The play-along page: tablature for riffs and solos, chord charts for strummed parts, one
// under the other. Follows playback, seeks on a click and loops the bars that are dragged over.
class SheetComponent final : public juce::Component,
                             private SongDocument::Listener,
                             private juce::ScrollBar::Listener
{
public:
    SheetComponent(SongDocument& document, TransportEngine& transport);
    ~SheetComponent() override;

    void setMode(SheetMode mode);
    SheetMode mode() const { return mode_; }
    std::function<void()> onModeChanged;
    void setZoom(float zoom); // 1 = 100 %
    void setFollowing(bool follow);

    std::optional<MusicSpan> visibleMusic() const;
    void updateFrame(double nowSec); // moves the marks and scrolls; runs on every display refresh

    void paint(juce::Graphics& g) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify(const juce::MouseEvent& e, float scaleFactor) override;

private:
    // A part of the sheet, placed on the page.
    struct Block
    {
        SheetPart part;
        float y = 0.0f; // on the page, in pixels
        float height = 0.0f;

        // Tablature
        std::shared_ptr<const Score> excerpt;
        ScoreLayout layout;
        SystemImages images;
        float scale = 8.0f; // pixels per staff space

        // Chord chart, from the top of the block
        std::vector<juce::Rectangle<float>> diagrams;
        std::vector<juce::Rectangle<float>> bars;
        std::vector<bool> showsName; // for each bar, even if the chord goes on: it starts a line
    };

    void songReplaced() override;
    void songEdited() override { invalidateLayout(); }
    void activeTrackChanged() override { invalidateLayout(); }
    void scrollBarMoved(juce::ScrollBar* bar, double newRangeStart) override;

    void invalidateLayout();
    void updateLayout();
    void placeTab(Block& block, float width) const;
    void placeChart(Block& block, float width) const;
    void refreshToolbar();
    juce::Rectangle<int> pageArea() const;
    juce::Point<float> pageOrigin() const;
    double maximumScroll() const;
    void setScroll(double position);
    void userScrolled();
    juce::Rectangle<float> measureOnPage(int measure) const; // empty when there is none
    std::optional<MusicSpan> beatAt(juce::Point<float> point) const;

    void paintHeader(juce::Graphics& g) const;
    void paintTab(juce::Graphics& g, Block& block);
    void paintChart(juce::Graphics& g, const Block& block) const;
    void paintBar(juce::Graphics& g, const Block& block, std::size_t index) const;
    void paintStrum(juce::Graphics& g, const SheetStrum& strum, juce::Point<float> top, bool playing) const;
    int chordNow(const Block& block) const; // the shape being held, or -1

    SongDocument& document_;
    TransportEngine& transport_;
    juce::SharedResourcePointer<PanelSettings> settings_;
    PlaySheet sheet_;
    std::vector<Block> blocks_;
    bool layoutValid_ = false;
    float pageHeight_ = 0.0f;

    juce::TextButton auto_ { "Auto" }, tab_ { "Tab" }, chords_ { "Chords" }, follow_ { "Follow" };
    juce::TextButton zoomOut_ { "-" }, zoomLabel_ { "100%" }, zoomIn_ { "+" };
    juce::ScrollBar scrollBar_ { true };

    SheetMode mode_ = SheetMode::automatic;
    float zoom_ = 1.0f;
    bool following_ = true;
    double scroll_ = 0.0;
    double scrollTarget_ = 0.0;
    double lastFrameSec_ = 0.0;
    double followAgainSec_ = 0.0; // playback leaves the page alone until then
    float followedY_ = -1.0f;     // the line being played
    ScorePosition now_ { -1, 0 }; // the stroke or note being played
    std::vector<TickRange> loop_;
    std::optional<MusicSpan> dragAnchor_;
    std::optional<MusicSpan> dragged_;
    juce::VBlankAttachment vblank_;
};

} // namespace toanjam
