#pragma once

#include "modules/ModulePanel.h"

namespace toanjam
{

// The whole song on one slim strip: how busy the active track is, sections, loop and playhead.
// A box marks what the page shows. Click or drag to seek; with Shift held, drag to loop.
class OverviewBar final : public ModulePanel
{
public:
    static constexpr int kHeight = 34;

    // The part of the song the page above shows, in seconds; none hides the box.
    void setPageRange(std::optional<juce::Range<double>> seconds);

    OverviewBar(SongDocument& document, TransportEngine& transport);

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& event) override;
    void mouseDrag(const juce::MouseEvent& event) override;
    void mouseUp(const juce::MouseEvent& event) override;

private:
    void contentChanged() override;
    void playbackMoved(double positionSec, bool playing) override;
    void measureDensity();
    double duration() const;
    float xAt(double timeSec) const;
    double timeAt(float x) const;

    struct SectionMark
    {
        double startSec;
        juce::String name;
    };
    std::vector<SectionMark> sections_;
    std::vector<float> density_; // 0-1 per column
    float playheadX_ = 0.0f;
    std::optional<juce::Range<double>> page_;
    LoopRegion shownLoop_;
    bool looping_ = false;
    double anchorSec_ = 0.0;
};

} // namespace toanjam
