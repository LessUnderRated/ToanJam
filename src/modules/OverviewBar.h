#pragma once

#include "modules/ModulePanel.h"

namespace toanjam
{

// The whole song on one slim strip: how busy the active track is, sections, loop and playhead.
// Click or drag to seek; with Shift held, drag to loop.
class OverviewBar final : public ModulePanel
{
public:
    static constexpr int kHeight = 34;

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
    LoopRegion shownLoop_;
    bool looping_ = false;
    double anchorSec_ = 0.0;
};

} // namespace toanjam
