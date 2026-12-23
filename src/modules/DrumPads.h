#pragma once

#include <functional>
#include <set>
#include <vector>

#include <JuceHeader.h>

namespace toanjam
{

// The General MIDI kit as named pads: easier to read than drums spread over piano keys.
// Where space is short the rarer percussion is left out unless the track plays it.
class DrumPads final : public juce::Component
{
public:
    DrumPads();

    void setNotes(std::set<int> keys, juce::Colour colour);
    void setKeysInUse(const std::set<int>& keys);
    std::function<void(int key)> onClick;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void mouseMove(const juce::MouseEvent& event) override;
    void mouseExit(const juce::MouseEvent& event) override;
    void mouseDown(const juce::MouseEvent& event) override;

private:
    juce::Rectangle<int> padArea(int index) const;
    int padAt(juce::Point<int> point) const; // -1 = none
    void repaintKey(int key);

    std::vector<int> pads_; // keys, most likely wanted first
    int shown_ = 0;         // how many of them there is room for
    std::set<int> notes_;
    juce::Colour colour_;
    int columns_ = 12;
    int rows_ = 4;
    int hover_ = -1;
};

} // namespace toanjam
