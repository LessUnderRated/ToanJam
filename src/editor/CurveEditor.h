#pragma once

#include "editor/PaletteButton.h"
#include "score/Score.h"

namespace toanjam
{

// Pitch over the length of a note, for bends and the tremolo bar. Drag points, click to add
// one, double-click to take it away; the presets cover the usual shapes and amounts.
class CurveEditor final : public juce::Component
{
public:
    enum class Kind { bend, tremoloBar };

    CurveEditor(Kind kind, std::vector<CurvePoint> curve);

    std::function<void(const std::vector<CurvePoint>&)> onChange; // empty = switched off

    const std::vector<CurvePoint>& curve() const { return curve_; }

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseMove(const juce::MouseEvent& e) override;

private:
    juce::Rectangle<float> graph() const;
    juce::Point<float> toGraph(const CurvePoint& point) const;
    CurvePoint fromGraph(juce::Point<float> position) const; // snapped to the grid
    int pointNear(juce::Point<float> position) const;
    void changed();
    void setAmount(float semitones);
    float amount() const; // the furthest the curve goes

    Kind kind_;
    std::vector<CurvePoint> curve_;
    float lowest_ = 0.0f, highest_ = 6.0f; // semitones shown
    int dragged_ = -1;
    int hovered_ = -1;
    std::vector<std::unique_ptr<PaletteButton>> presets_;
    std::vector<std::unique_ptr<PaletteButton>> amounts_;
    PaletteButton off_ { "Off" };
};

} // namespace toanjam
