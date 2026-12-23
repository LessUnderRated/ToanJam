#pragma once

#include "scoreview/ScoreLayout.h"

namespace toanjam
{

juce::Font scoreFont(const TextStyle& style, float pixelsPerSpace);
float textWidth(const juce::String& text, const TextStyle& style); // staff spaces

// The outer edge of everything placed on one side of a staff, so later marks clear it.
class Skyline
{
public:
    enum class Side { above, below };

    Skyline(Side side, float width, float edge);

    void add(juce::Rectangle<float> area);
    float reach(float left, float right) const; // outermost y between the two

    // Smallest distance to push `lower` down so that nothing under this skyline touches it.
    static float separation(const Skyline& below, const Skyline& above);

private:
    int cell(float x) const;

    Side side_;
    std::vector<float> edge_;
};

// Collects the draw items of one staff, in that staff's own coordinates: top line at y = 0.
class StaffCanvas
{
public:
    StaffCanvas(float width, float staffHeight);

    void glyph(char32_t code, float x, float y, Ink ink, Role role, float scale = 1.0f);
    void box(juce::Rectangle<float> area, Ink ink, Role role);
    void path(juce::Path path, Ink ink, Role role);
    void text(const juce::String& text, float x, float baseline, const TextStyle& style, Ink ink, Role role);
    // Beam between two stems: vertical ends, thickness measured vertically.
    void beam(juce::Point<float> from, juce::Point<float> to, float thickness, Ink ink);
    // Straight line of a given thickness, for hairpins, slides and bends.
    void line(juce::Point<float> from, juce::Point<float> to, float thickness, Ink ink, Role role);
    // Tapered curve; positive height bulges down.
    void arc(juce::Point<float> from, juce::Point<float> to, float height, Ink ink, Role role);

    float height() const { return height_; }

    std::vector<DrawItem> items;
    Skyline above, below;

private:
    void add(DrawItem item);
    // Raises the skylines along a curve rather than over its whole bounding box.
    template <typename PointAt>
    void follow(PointAt pointAt, float length, float halfThickness);

    float height_;
};

} // namespace toanjam
