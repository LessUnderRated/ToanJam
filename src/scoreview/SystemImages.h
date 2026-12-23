#pragma once

#include <map>

#include "scoreview/ScorePainter.h"

namespace toanjam
{

// Keeps systems drawn as opaque images at device resolution, so scrolling only copies pixels.
class SystemImages
{
public:
    void clear() { images_.clear(); }
    void setLook(float pixelsPerSpace, float deviceScale, const ScoreColours& colours);

    // Room around a system that its image also covers, in staff spaces.
    static constexpr float kMargin = 1.0f;

    // Draws a system with its top left corner at `position`.
    void draw(juce::Graphics& g, const ScoreLayout& layout, int system, juce::Point<float> position);
    // Renders one missing system out of a range; false when there was nothing left to do.
    bool prepareOne(const ScoreLayout& layout, int first, int last);
    void keepOnly(int first, int last);

private:
    const juce::Image& image(const ScoreLayout& layout, int system);

    std::map<int, juce::Image> images_;
    float pixelsPerSpace_ = 8.0f;
    float deviceScale_ = 1.0f;
    ScoreColours colours_;
};

} // namespace toanjam
